#include "../game_module.h"
#include "../../core/bridge.h"
#include "../../core/hook_engine.h"
#include "../../core/il2cpp.h"
#include "../../core/log.h"
#include "../../core/memory.h"
#include "../../core/mod_runtime.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

#include <atomic>
#include <string>
#include <vector>

namespace {

constexpr uintptr_t OFF_CAM_UPDATE_INPUT  = 0x1EBC254;
constexpr uintptr_t OFF_RCC_TELEPORT      = 0x1F4D500;
constexpr uintptr_t OFF_RCC_SET_POS       = 0x1F1CA64;
constexpr uintptr_t OFF_GET_MAIN_CAM      = 0x3CC8B64;
constexpr uintptr_t OFF_W2S               = 0x3CC7FF0;
constexpr uintptr_t OFF_GET_CAM_W         = 0x3CC74EC;
constexpr uintptr_t OFF_GET_CAM_H         = 0x3CC7528;
constexpr uintptr_t OFF_GET_TRANSFORM     = 0x3D140A4;
constexpr uintptr_t OFF_GET_POSITION      = 0x3D23AD8;
constexpr uintptr_t OFF_SET_POSITION      = 0x3D23B70;
constexpr uintptr_t OFF_FIND_OBJECTS      = 0x3D1CD3C;
constexpr uintptr_t OFF_IS_LOCAL_PLAYER   = 0x334048C;
constexpr uintptr_t OFF_PLAYER_IS_ALIVE   = 0x2CD1844;
constexpr uintptr_t OFF_MONSTER_IS_ALIVE  = 0x296A5D8;
constexpr uintptr_t OFF_COLLECT_IS_ALIVE  = 0x2940760;

// Aim Assist & Aim Lock state
std::atomic<bool> g_AimLockEnabled{true};
std::atomic<bool> g_HasAimTarget{false};
std::atomic<float> g_BestAimYaw{0.0f};
std::atomic<float> g_BestAimPitch{0.0f};
std::atomic<long long> g_BestAimTimeMs{0};
void* g_LockedTargetPtr = nullptr;

// Teleport state
std::atomic<bool> g_PendingTpForward{false};
std::atomic<bool> g_PendingTpTarget{false};
std::atomic<float> g_TpDistance{15.0f};
bool g_LastTpForwardState = false;
bool g_LastTpTargetState = false;

using CamUpdateInputFn = void (*)(void*, float);
CamUpdateInputFn g_OrigCamUpdateInput = nullptr;
std::atomic<bool> g_CamUpdateHooked{false};

void ExecuteTeleport(uintptr_t base, void* cc, void* localPlayer, float x, float y, float z, const char* label) {
    typedef void* (*GetTrFn)(void*);
    typedef void (*SetPosFn)(void*, const core::Vec3*);
    typedef void (*RccMoveFn)(void*, float, float, float);

    auto getTr      = (GetTrFn)(base + OFF_GET_TRANSFORM);
    auto setPos     = (SetPosFn)(base + OFF_SET_POSITION);
    auto rccSetPos  = (RccMoveFn)(base + OFF_RCC_SET_POS);
    auto rccTp      = (RccMoveFn)(base + OFF_RCC_TELEPORT);

    if (core::IsValidPtr(localPlayer)) {
        void* tr = getTr(localPlayer);
        if (core::IsValidPtr(tr)) {
            core::Vec3 dst{x, y, z};
            setPos(tr, &dst);
        }
    }
    if (core::IsValidPtr(cc)) {
        void* rcc = nullptr;
        if (core::SafeRead((uintptr_t)cc + 0x308, rcc) && core::IsValidPtr(rcc)) {
            rccSetPos(rcc, x, y, z);
            rccTp(rcc, x, y, z);
        }
    }
    char msg[128];
    snprintf(msg, sizeof(msg), "LOG:[LastIsle TP] %s -> (%.0f, %.0f, %.0f)", label, x, y, z);
    core::BridgeSendLine(msg);
}

void ProcessPendingTeleports(uintptr_t base, void* il2cppHandle, void* cc) {
    bool doFwd = g_PendingTpForward.exchange(false, std::memory_order_relaxed);
    bool doTgt = g_PendingTpTarget.exchange(false, std::memory_order_relaxed);
    if (!doFwd && !doTgt) return;
    if (!base || !core::IsValidPtr(cc)) return;

    void* typePlayer = core::FindCSharpSystemType(base, il2cppHandle, "ClientPlayerCtrl");
    if (!typePlayer) return;

    typedef void* (*FindObjsFn)(void*);
    typedef int (*IsFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosFn)(void*, core::Vec3*);

    auto findObjs       = (FindObjsFn)(base + OFF_FIND_OBJECTS);
    auto isLocalPlayer  = (IsFn)(base + OFF_IS_LOCAL_PLAYER);
    auto playerIsAlive  = (IsFn)(base + OFF_PLAYER_IS_ALIVE);
    auto monsterIsAlive = (IsFn)(base + OFF_MONSTER_IS_ALIVE);
    auto getTr          = (GetTrFn)(base + OFF_GET_TRANSFORM);
    auto getPos         = (GetPosFn)(base + OFF_GET_POSITION);

    void* localPlayer = nullptr;
    core::Vec3 lPos{0, 0, 0};
    bool hasLocalPos = false;

    void* pArr = findObjs(typePlayer);
    std::vector<void*> players;
    if (core::IsValidPtr(pArr)) {
        uint32_t len = 0;
        core::SafeRead((uintptr_t)pArr + 0x18, len);
        if (len > 64) len = 64;
        for (uint32_t i = 0; i < len; ++i) {
            void* p = nullptr;
            if (!core::SafeRead((uintptr_t)pArr + 0x20 + i * sizeof(void*), p) || !core::IsValidPtr(p)) continue;
            if (isLocalPlayer(p)) {
                localPlayer = p;
                void* tr = getTr(p);
                if (core::IsValidPtr(tr)) {
                    getPos(tr, &lPos);
                    hasLocalPos = true;
                }
            } else if (playerIsAlive(p)) {
                players.push_back(p);
            }
        }
    }

    if (!hasLocalPos) {
        core::BridgeSendLine("LOG:[LastIsle TP] Local player belum siap!");
        return;
    }

    if (doFwd) {
        float pitchDeg = 0.0f, yawDeg = 0.0f;
        core::SafeRead((uintptr_t)cc + 0x154, pitchDeg);
        core::SafeRead((uintptr_t)cc + 0x158, yawDeg);
        float pitchRad = pitchDeg * 0.01745329f;
        float yawRad   = yawDeg * 0.01745329f;
        float cp = cosf(pitchRad);
        float fx = sinf(yawRad) * cp;
        float fy = -sinf(pitchRad);
        float fz = cosf(yawRad) * cp;
        float d  = g_TpDistance.load(std::memory_order_relaxed);
        if (d < 1.0f) d = 1.0f;
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "Forward %.0fm", d);
        ExecuteTeleport(base, cc, localPlayer, lPos.x + fx * d, lPos.y + fy * d + 0.8f, lPos.z + fz * d, lbl);
    }

    if (doTgt) {
        float bestD = 999999.0f;
        core::Vec3 bestPos{0, 0, 0};
        const char* bestName = nullptr;

        for (void* p : players) {
            void* tr = getTr(p);
            if (!core::IsValidPtr(tr)) continue;
            core::Vec3 pos{};
            getPos(tr, &pos);
            float dx = pos.x - lPos.x, dy = pos.y - lPos.y, dz = pos.z - lPos.z;
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d < bestD) { bestD = d; bestPos = pos; bestName = "Player"; }
        }

        if (!bestName) {
            void* typeMonster = core::FindCSharpSystemType(base, il2cppHandle, "Monster");
            if (typeMonster) {
                void* mArr = findObjs(typeMonster);
                if (core::IsValidPtr(mArr)) {
                    uint32_t len = 0;
                    core::SafeRead((uintptr_t)mArr + 0x18, len);
                    if (len > 48) len = 48;
                    for (uint32_t i = 0; i < len; ++i) {
                        void* m = nullptr;
                        if (!core::SafeRead((uintptr_t)mArr + 0x20 + i * sizeof(void*), m) ||
                            !core::IsValidPtr(m) || !monsterIsAlive(m)) continue;
                        void* tr = getTr(m);
                        if (!core::IsValidPtr(tr)) continue;
                        core::Vec3 pos{};
                        getPos(tr, &pos);
                        float dx = pos.x - lPos.x, dy = pos.y - lPos.y, dz = pos.z - lPos.z;
                        float d = sqrtf(dx * dx + dy * dy + dz * dz);
                        if (d < bestD) { bestD = d; bestPos = pos; bestName = "Monster"; }
                    }
                }
            }
        }

        if (bestName) {
            char lbl[48];
            snprintf(lbl, sizeof(lbl), "To %s", bestName);
            ExecuteTeleport(base, cc, localPlayer, bestPos.x, bestPos.y + 0.6f, bestPos.z - 1.5f, lbl);
        } else {
            core::BridgeSendLine("LOG:[LastIsle TP] Tidak ada target ditemukan!");
        }
    }
}

void LastIsleEspTick(uintptr_t base, void* il2cppHandle, void* cam) {
    static void* typePlayer = nullptr;
    static void* typeMonster = nullptr;
    static void* typeCollect = nullptr;
    static int tickCount = 0;

    if (!typePlayer)  typePlayer  = core::FindCSharpSystemType(base, il2cppHandle, "ClientPlayerCtrl");
    if (!typeMonster) typeMonster = core::FindCSharpSystemType(base, il2cppHandle, "Monster");
    if (!typeCollect) typeCollect = core::FindCSharpSystemType(base, il2cppHandle, "CollectObject");

    typedef void (*W2SFn)(void*, const core::Vec3*, int, core::Vec3*);
    typedef int (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosFn)(void*, core::Vec3*);
    typedef void* (*FindObjsFn)(void*);
    typedef int (*IsFn)(void*);

    auto w2s            = (W2SFn)(base + OFF_W2S);
    auto getCamW        = (GetIntCamFn)(base + OFF_GET_CAM_W);
    auto getCamH        = (GetIntCamFn)(base + OFF_GET_CAM_H);
    auto getTr          = (GetTrFn)(base + OFF_GET_TRANSFORM);
    auto getPos         = (GetPosFn)(base + OFF_GET_POSITION);
    auto findObjs       = (FindObjsFn)(base + OFF_FIND_OBJECTS);
    auto isLocalPlayer  = (IsFn)(base + OFF_IS_LOCAL_PLAYER);
    auto playerIsAlive  = (IsFn)(base + OFF_PLAYER_IS_ALIVE);
    auto monsterIsAlive = (IsFn)(base + OFF_MONSTER_IS_ALIVE);
    auto collectIsAlive = (IsFn)(base + OFF_COLLECT_IS_ALIVE);

    int cw = cam ? getCamW(cam) : 0;
    int ch = cam ? getCamH(cam) : 0;
    if (!cam || cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    core::Vec3 camPos{0, 0, 0};
    if (camTr) getPos(camTr, &camPos);

    std::string json = "[";
    int pCount = 0, mCount = 0, cCount = 0;
    bool hasLocalPlayer = false;
    bool first = true;

    const auto& esp = core::GetEspSettings();
    bool aimOn = esp.aimAssistEnabled.load(std::memory_order_relaxed);
    bool lockOn = g_AimLockEnabled.load(std::memory_order_relaxed);
    float fovNorm = esp.fovRadius.load(std::memory_order_relaxed);
    float fovPx = (fovNorm > 0.0f ? fovNorm : 0.25f) * (float)ch;

    float bestWorldDist = 999999.0f;
    bool bestIsPlayer = false;
    bool foundAim = false;
    float bestAimYaw = 0.0f, bestAimPitch = 0.0f;
    void* bestTargetPtr = nullptr;

    auto considerAim = [&](void* ptr, const core::Vec3& pos, float aimHeight, const core::Vec3& spFoot, bool isPlayer) {
        if (!aimOn || spFoot.z <= 0.1f) return;
        float scrX = spFoot.x;
        float scrY = (float)ch - spFoot.y;
        float sdx = scrX - (float)cw * 0.5f;
        float sdy = scrY - (float)ch * 0.5f;
        if (sqrtf(sdx * sdx + sdy * sdy) > fovPx) return;

        float dx = pos.x - camPos.x;
        float dy = (pos.y + aimHeight) - camPos.y;
        float dz = pos.z - camPos.z;
        float wDist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (wDist > 200.0f) return;

        // Aim Lock: keep tracking the previously locked target while it remains in FOV
        bool isAlreadyLocked = lockOn && g_LockedTargetPtr != nullptr && ptr == g_LockedTargetPtr;
        if (!isAlreadyLocked) {
            if (lockOn && g_LockedTargetPtr != nullptr && bestTargetPtr == g_LockedTargetPtr) return;
            if (bestIsPlayer && !isPlayer) return;
            if (!((!bestIsPlayer && isPlayer) || wDist < bestWorldDist)) return;
        }

        float hDist = sqrtf(dx * dx + dz * dz);
        if (hDist > 0.01f) {
            bestWorldDist = wDist;
            if (isPlayer) bestIsPlayer = true;
            bestAimYaw = atan2f(dx, dz) * 57.2957795f;
            bestAimPitch = -atan2f(dy, hDist) * 57.2957795f;
            bestTargetPtr = ptr;
            foundAim = true;
        }
    };

    auto appendBox = [&](void* ptr, const core::Vec3& pos, float heightWorld, const char* label, const char* color, bool checkAim, bool isPlayer) {
        core::Vec3 spFoot{}, spHead{};
        core::Vec3 headPos{pos.x, pos.y + heightWorld, pos.z};
        w2s(cam, &pos, 2, &spFoot);
        w2s(cam, &headPos, 2, &spHead);
        if (spFoot.z <= 0.1f || spHead.z <= 0.1f) return;

        if (checkAim) {
            considerAim(ptr, pos, isPlayer ? 1.45f : 1.25f, spFoot, isPlayer);
        }

        float nx = spFoot.x / (float)cw;
        float nyFoot = 1.0f - (spFoot.y / (float)ch);
        float nyHead = 1.0f - (spHead.y / (float)ch);
        float nh = fabsf(nyFoot - nyHead);
        if (nh < 0.015f) nh = 0.015f;
        float nw = nh * 0.55f;
        float nyCenter = (nyHead + nyFoot) * 0.5f;

        float dx = pos.x - camPos.x;
        float dy = pos.y - camPos.y;
        float dz = pos.z - camPos.z;
        int dist = (int)sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > 350) return;

        char item[256];
        snprintf(item, sizeof(item),
                 "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s [%dm]\",\"color\":\"%s\"}",
                 first ? "" : ",", nx, nyCenter, nw, nh, label, dist, color);
        json += item;
        first = false;
    };

    if (typePlayer) {
        void* arr = findObjs(typePlayer);
        if (arr) {
            uint32_t len = *(uint32_t*)((uintptr_t)arr + 0x18);
            if (len > 64) len = 64;
            for (uint32_t i = 0; i < len; ++i) {
                void* p = *(void**)((uintptr_t)arr + 0x20 + i * sizeof(void*));
                if (!p) continue;
                if (isLocalPlayer(p)) {
                    hasLocalPlayer = true;
                    continue;
                }
                if (!playerIsAlive(p)) continue;
                void* tr = getTr(p);
                if (!tr) continue;
                core::Vec3 pos{};
                getPos(tr, &pos);
                appendBox(p, pos, 1.75f, "Player", "#EF4444", true, true);
                pCount++;
            }
        }
    }

    if (hasLocalPlayer && typeMonster) {
        void* arr = findObjs(typeMonster);
        if (arr) {
            uint32_t len = *(uint32_t*)((uintptr_t)arr + 0x18);
            if (len > 48) len = 48;
            for (uint32_t i = 0; i < len; ++i) {
                void* m = *(void**)((uintptr_t)arr + 0x20 + i * sizeof(void*));
                if (!m || !monsterIsAlive(m)) continue;
                void* tr = getTr(m);
                if (!tr) continue;
                core::Vec3 pos{};
                getPos(tr, &pos);
                appendBox(m, pos, 1.7f, "Monster", "#F59E0B", true, false);
                mCount++;
            }
        }
    }

    static std::vector<core::Vec3> cachedCollects;
    if (hasLocalPlayer && typeCollect) {
        if (tickCount % 20 == 0) {
            cachedCollects.clear();
            void* arr = findObjs(typeCollect);
            if (arr) {
                uint32_t len = *(uint32_t*)((uintptr_t)arr + 0x18);
                if (len > 48) len = 48;
                for (uint32_t i = 0; i < len; ++i) {
                    void* c = *(void**)((uintptr_t)arr + 0x20 + i * sizeof(void*));
                    if (!c || !collectIsAlive(c)) continue;
                    void* tr = getTr(c);
                    if (!tr) continue;
                    core::Vec3 pos{};
                    getPos(tr, &pos);
                    cachedCollects.push_back(pos);
                }
            }
        }
        for (const auto& pos : cachedCollects) {
            appendBox(nullptr, pos, 1.0f, "Gather", "#10B981", false, false);
            cCount++;
        }
    } else if (!hasLocalPlayer) {
        cachedCollects.clear();
    }

    if (foundAim) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        g_LockedTargetPtr = lockOn ? bestTargetPtr : nullptr;
        g_BestAimYaw.store(bestAimYaw, std::memory_order_relaxed);
        g_BestAimPitch.store(bestAimPitch, std::memory_order_relaxed);
        g_BestAimTimeMs.store(nowMs, std::memory_order_relaxed);
        g_HasAimTarget.store(true, std::memory_order_relaxed);
    } else {
        g_LockedTargetPtr = nullptr;
        g_HasAimTarget.store(false, std::memory_order_relaxed);
    }

    json += "]";
    tickCount++;

    std::vector<std::string> batch;
    static float lastSentFov = -1.0f;
    float sendFov = aimOn ? fovNorm : 0.0f;
    if (fabsf(sendFov - lastSentFov) > 0.001f || (tickCount % 30 == 0)) {
        lastSentFov = sendFov;
        char fovBuf[64];
        snprintf(fovBuf, sizeof(fovBuf), "FOV:%.3f", sendFov);
        batch.emplace_back(fovBuf);
    }
    char hudBuf[160];
    snprintf(hudBuf, sizeof(hudBuf), "HUD:LastIsle | P:%d M:%d G:%d | Aim:%s%s | TP:%.0fm",
             pCount, mCount, cCount,
             aimOn ? "ON" : "OFF",
             (aimOn && lockOn) ? "(Lock)" : "",
             g_TpDistance.load(std::memory_order_relaxed));
    batch.emplace_back(hudBuf);
    batch.emplace_back(esp.espEnabled.load(std::memory_order_relaxed) ? ("ESP:" + json) : "ESP:[]");
    core::QueueBridgeLines(batch);
}

void TryRunLastIsleEspOnUnityMain() {
    const auto& esp = core::GetEspSettings();
    uintptr_t il2cppBase = core::GetIl2CppBase();
    if ((!esp.espEnabled.load(std::memory_order_relaxed) &&
         !esp.aimAssistEnabled.load(std::memory_order_relaxed)) || !il2cppBase) {
        return;
    }

    static thread_local bool inTick = false;
    static long long lastTickMs = 0;
    if (inTick) return;

    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
    if (nowMs - lastTickMs < 16) return;

    inTick = true;
    lastTickMs = nowMs;
    typedef void* (*GetMainCamFn)();
    auto getMainCam = (GetMainCamFn)(il2cppBase + OFF_GET_MAIN_CAM);
    void* cam = getMainCam();
    if (cam) {
        LastIsleEspTick(il2cppBase, core::GetIl2CppHandle(), cam);
    }
    inTick = false;
}

void HookCamUpdateInput(void* self, float frameTime) {
    ProcessPendingTeleports(core::GetIl2CppBase(), core::GetIl2CppHandle(), self);
    TryRunLastIsleEspOnUnityMain();
    if (g_OrigCamUpdateInput) {
        g_OrigCamUpdateInput(self, frameTime);
    }
    const auto& esp = core::GetEspSettings();
    if (self && esp.aimAssistEnabled.load(std::memory_order_relaxed) &&
        g_HasAimTarget.load(std::memory_order_relaxed)) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - g_BestAimTimeMs.load(std::memory_order_relaxed) <= 150) {
            float curPitch = *(float*)((uintptr_t)self + 0x154);
            float curYaw   = *(float*)((uintptr_t)self + 0x158);
            float targetYaw   = g_BestAimYaw.load(std::memory_order_relaxed);
            float targetPitch = g_BestAimPitch.load(std::memory_order_relaxed);
            float dYaw = targetYaw - curYaw;
            while (dYaw > 180.0f) dYaw -= 360.0f;
            while (dYaw < -180.0f) dYaw += 360.0f;
            float dPitch = targetPitch - curPitch;
            float sm = g_AimLockEnabled.load(std::memory_order_relaxed)
                ? 1.0f
                : esp.aimSmooth.load(std::memory_order_relaxed);
            if (sm < 0.05f) sm = 0.05f;
            if (sm > 1.0f) sm = 1.0f;
            *(float*)((uintptr_t)self + 0x154) = curPitch + dPitch * sm;
            *(float*)((uintptr_t)self + 0x158) = curYaw + dYaw * sm;
        }
    }
}

class LastIsleModule final : public core::GameModule {
public:
    LastIsleModule() {
        core::SetEspTickCallback(TryRunLastIsleEspOnUnityMain);
    }

    const char* Name() const override { return "LastIsle"; }

    bool OnRule(const core::CfgRule& rule,
                uintptr_t libBase,
                uintptr_t libEnd,
                uintptr_t,
                uintptr_t,
                void*) override {
        if (rule.type == "esp_lastisle") {
            if (!g_CamUpdateHooked.load(std::memory_order_relaxed)) {
                uintptr_t camUpdateAddr = libBase + OFF_CAM_UPDATE_INPUT;
                if (!libEnd || camUpdateAddr < libEnd) {
                    if (core::InstallInlineHook((void*)camUpdateAddr, (void*)HookCamUpdateInput, (void**)&g_OrigCamUpdateInput)) {
                        g_CamUpdateHooked.store(true, std::memory_order_relaxed);
                        core::SetEspHookSlot(100);
                        LOGI("A64Hook installed: esp_lastisle CameraController.UpdateInput @ 0x%lx",
                             (unsigned long)OFF_CAM_UPDATE_INPUT);
                    }
                }
            }
            return true;
        }
        if (rule.type == "aim_lock") {
            g_AimLockEnabled.store(rule.enabled, std::memory_order_relaxed);
            if (!rule.enabled) g_LockedTargetPtr = nullptr;
            return true;
        }
        if (rule.type == "tp_forward") {
            if (rule.enabled && !g_LastTpForwardState) {
                g_PendingTpForward.store(true, std::memory_order_relaxed);
            }
            g_LastTpForwardState = rule.enabled;
            return true;
        }
        if (rule.type == "tp_target") {
            if (rule.enabled && !g_LastTpTargetState) {
                g_PendingTpTarget.store(true, std::memory_order_relaxed);
            }
            g_LastTpTargetState = rule.enabled;
            return true;
        }
        if (rule.type == "tp_distance") {
            g_TpDistance.store(rule.enabled ? (float)rule.value : 15.0f, std::memory_order_relaxed);
            return true;
        }
        return false;
    }
};

LastIsleModule g_LastIsleModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_LastIsleModule;
}
