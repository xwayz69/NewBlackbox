#include "../game_module.h"
#include "../../core/bridge.h"
#include "../../core/il2cpp.h"
#include "../../core/log.h"
#include "../../core/memory.h"
#include "../../core/mod_runtime.h"

#include <elf.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <atomic>
#include <string>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr uintptr_t OFF_GET_MAIN_CAM       = 0xDE935D8;
constexpr uintptr_t OFF_W2S_INJECTED       = 0xDE92A64;
constexpr uintptr_t OFF_GET_CAM_W          = 0xDE91F60;
constexpr uintptr_t OFF_GET_CAM_H          = 0xDE91F9C;
constexpr uintptr_t OFF_GET_TRANSFORM      = 0xDED1488;
constexpr uintptr_t OFF_GET_POS_INJECTED   = 0xDEDE254;
constexpr uintptr_t OFF_SET_LROT_INJECTED  = 0xDEDEB34;
constexpr uintptr_t OFF_FIND_OBJECTS       = 0xDED6B5C;

constexpr uintptr_t OFF_IS_LOCAL_ROLE      = 0x83B2A60;
constexpr uintptr_t OFF_GET_TEAM_ID        = 0x83B608C;

std::atomic<uintptr_t> g_RealBase{0};
std::atomic<bool> g_NoRecoil{true};
std::atomic<bool> g_AllSwapped{false};

inline bool IsUnityAlive(void* obj) {
    if (!core::IsValidPtr(obj)) return false;
    void* cached = nullptr;
    return core::SafeRead((uintptr_t)obj + 0x10, cached) && core::IsValidPtr(cached);
}

std::string ReadCsString(void* strPtr) {
    if (!core::IsValidPtr(strPtr)) return "";
    int32_t len = 0;
    if (!core::SafeRead((uintptr_t)strPtr + 0x10, len) || len <= 0 || len > 128) return "";
    std::string out;
    out.reserve((size_t)len);
    for (int32_t i = 0; i < len; ++i) {
        uint16_t ch = 0;
        if (!core::SafeRead((uintptr_t)strPtr + 0x14 + (size_t)i * 2, ch)) break;
        out.push_back((char)(ch & 0xFF));
    }
    return out;
}

inline float LerpAngleDeg(float a, float b, float t) {
    float diff = fmodf(b - a + 180.0f, 360.0f);
    if (diff < 0.0f) diff += 360.0f;
    diff -= 180.0f;
    return a + diff * t;
}

// --- MethodInfo-swapped No Recoil hooks (zero .text modification) ---
typedef uint8_t (*IgnoreRecoilFn)(void*);
IgnoreRecoilFn g_OrigIgnoreRecoil = nullptr;
uint8_t HookIgnoreRecoil(void* self) {
    if (g_NoRecoil.load(std::memory_order_relaxed)) return 1;
    return g_OrigIgnoreRecoil ? g_OrigIgnoreRecoil(self) : 0;
}

typedef void (*SetCamRecoilFn)(void*, uint8_t);
SetCamRecoilFn g_OrigSetCamRecoil = nullptr;
void HookSetCamRecoil(void* self, uint8_t isRecoil) {
    if (g_NoRecoil.load(std::memory_order_relaxed)) isRecoil = 0;
    if (g_OrigSetCamRecoil) g_OrigSetCamRecoil(self, isRecoil);
}

typedef float (*GetRecoilFloatFn)(void*, int);
GetRecoilFloatFn g_OrigPickLR = nullptr;
GetRecoilFloatFn g_OrigPickUpMax = nullptr;
GetRecoilFloatFn g_OrigPickUpMin = nullptr;
GetRecoilFloatFn g_OrigGoldLR = nullptr;
GetRecoilFloatFn g_OrigGoldUpMax = nullptr;
GetRecoilFloatFn g_OrigGoldUpMin = nullptr;

float HookPickLR(void* s, int st)    { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigPickLR ? g_OrigPickLR(s, st) : 0.0f); }
float HookPickUpMax(void* s, int st) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigPickUpMax ? g_OrigPickUpMax(s, st) : 0.0f); }
float HookPickUpMin(void* s, int st) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigPickUpMin ? g_OrigPickUpMin(s, st) : 0.0f); }
float HookGoldLR(void* s, int st)    { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigGoldLR ? g_OrigGoldLR(s, st) : 0.0f); }
float HookGoldUpMax(void* s, int st) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigGoldUpMax ? g_OrigGoldUpMax(s, st) : 0.0f); }
float HookGoldUpMin(void* s, int st) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigGoldUpMin ? g_OrigGoldUpMin(s, st) : 0.0f); }

typedef float (*GetDownRecoilFn)(void*);
GetDownRecoilFn g_OrigPickDown = nullptr;
GetDownRecoilFn g_OrigGoldDown = nullptr;
float HookPickDown(void* s) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigPickDown ? g_OrigPickDown(s) : 0.0f); }
float HookGoldDown(void* s) { return g_NoRecoil.load(std::memory_order_relaxed) ? 0.0f : (g_OrigGoldDown ? g_OrigGoldDown(s) : 0.0f); }

void SausageEspTick(void* camCtrl, uintptr_t realBase, void* il2cppHandle) {
    if (!realBase) return;
    static void* typeBattleRole = nullptr;
    static void* typeBot        = nullptr;
    static long long lastTryMs  = 0;

    if (!typeBattleRole || !typeBot) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - lastTryMs >= 1000) {
            lastTryMs = nowMs;
            if (!typeBattleRole) typeBattleRole = core::FindCSharpSystemType(realBase, il2cppHandle, "BattleRole");
            if (!typeBot)        typeBot        = core::FindCSharpSystemType(realBase, il2cppHandle, "ClientRoleAIIdentity");
        }
    }

    typedef void* (*GetMainCamFn)();
    typedef void  (*W2SInjFn)(void*, const core::Vec3*, int, core::Vec3*);
    typedef int   (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void  (*GetPosInjFn)(void*, core::Vec3*);
    typedef void  (*SetLRotInjFn)(void*, const core::Quat*);
    typedef void* (*FindObjsFn)(void*);
    typedef uint8_t (*IsLocalRoleFn)(void*);
    typedef void* (*GetTeamIdFn)(void*);

    auto getMainCam   = (GetMainCamFn)(realBase + OFF_GET_MAIN_CAM);
    auto w2s          = (W2SInjFn)(realBase + OFF_W2S_INJECTED);
    auto getCamW      = (GetIntCamFn)(realBase + OFF_GET_CAM_W);
    auto getCamH      = (GetIntCamFn)(realBase + OFF_GET_CAM_H);
    auto getTr        = (GetTrFn)(realBase + OFF_GET_TRANSFORM);
    auto getPos       = (GetPosInjFn)(realBase + OFF_GET_POS_INJECTED);
    auto setLRot      = (SetLRotInjFn)(realBase + OFF_SET_LROT_INJECTED);
    auto findObjs     = (FindObjsFn)(realBase + OFF_FIND_OBJECTS);
    auto isLocalRole  = (IsLocalRoleFn)(realBase + OFF_IS_LOCAL_ROLE);
    auto getTeamId    = (GetTeamIdFn)(realBase + OFF_GET_TEAM_ID);

    void* cam = nullptr;
    if (IsUnityAlive(camCtrl)) {
        core::SafeRead((uintptr_t)camCtrl + 0x30, cam);
    }
    if (!IsUnityAlive(cam)) cam = getMainCam();
    if (!IsUnityAlive(cam)) {
        core::QueueBridgeLines({"HUD:Sausage | Lobby / Loading", "ESP:[]"});
        return;
    }

    int cw = getCamW(cam);
    int ch = getCamH(cam);
    if (cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    core::Vec3 camPos{0, 0, 0};
    if (IsUnityAlive(camTr)) getPos(camTr, &camPos);

    const auto& espCfg = core::GetEspSettings();
    bool espOn  = espCfg.espEnabled.load(std::memory_order_relaxed);
    bool aimOn  = espCfg.aimAssistEnabled.load(std::memory_order_relaxed);
    float fov   = espCfg.fovRadius.load(std::memory_order_relaxed);
    if (fov <= 0.0f) fov = 0.25f;
    float smooth = espCfg.aimSmooth.load(std::memory_order_relaxed);
    if (smooth <= 0.0f || smooth > 1.0f) smooth = 0.35f;

    float bestScrDist = fov * (float)ch;
    bool hasBestTarget = false;
    core::Vec3 bestTarget{0, 0, 0};

    struct RoleEntry { void* role; std::string teamId; };
    std::vector<RoleEntry> roles;
    std::string localTeamId;

    if (typeBattleRole) {
        void* arr = findObjs(typeBattleRole);
        if (core::IsValidPtr(arr)) {
            uint32_t len = 0;
            core::SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 120) len = 120;
            for (uint32_t i = 0; i < len; ++i) {
                void* role = nullptr;
                if (!core::SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), role) || !IsUnityAlive(role)) continue;
                void* logic = nullptr;
                if (!core::SafeRead((uintptr_t)role + 0x208, logic) || !core::IsValidPtr(logic)) continue;
                void* client = nullptr;
                if (!core::SafeRead((uintptr_t)logic + 0xB00, client) || !core::IsValidPtr(client)) continue;
                void* backLogic = nullptr;
                void* backRole = nullptr;
                core::SafeRead((uintptr_t)client + 0x78, backLogic);
                core::SafeRead((uintptr_t)client + 0x80, backRole);
                if (backLogic != logic || backRole != role) continue;

                bool isLocal = isLocalRole(client) != 0;
                std::string teamId = ReadCsString(getTeamId(client));
                if (isLocal) {
                    if (!teamId.empty()) localTeamId = teamId;
                    continue;
                }
                uint8_t dead = 0;
                float hp = 0.0f;
                core::SafeRead((uintptr_t)client + 0xF8, dead);
                core::SafeRead((uintptr_t)client + 0xB8, hp);
                if (dead != 0 || hp <= 0.0f) continue;

                roles.push_back({role, teamId});
            }
        }
    }

    std::string json = "[";
    bool first = true;
    int enemyCnt = 0, botCnt = 0, teamSkip = 0;

    auto processTarget = [&](void* obj, const char* label, const char* color) -> bool {
        if (!IsUnityAlive(obj)) return false;
        void* tr = getTr(obj);
        if (!IsUnityAlive(tr)) return false;
        core::Vec3 pos{0, 0, 0};
        getPos(tr, &pos);

        float dx = pos.x - camPos.x, dy = pos.y - camPos.y, dz = pos.z - camPos.z;
        int dist = (int)sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > 350 || dist < 1) return false;

        core::Vec3 headPos{pos.x, pos.y + 1.65f, pos.z};
        core::Vec3 spFoot{0, 0, 0}, spHead{0, 0, 0};
        w2s(cam, &pos, 2, &spFoot);
        w2s(cam, &headPos, 2, &spHead);
        if (spFoot.z <= 0.1f || spHead.z <= 0.1f) return false;

        float sx = spFoot.x;
        float nyF = 1.0f - (spFoot.y / (float)ch);
        float nyH = 1.0f - (spHead.y / (float)ch);
        float nh = fabsf(nyF - nyH);
        if (nh < 0.015f) nh = 0.015f;

        if (espOn) {
            char item[256];
            snprintf(item, sizeof(item),
                     "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s [%dm]\",\"color\":\"%s\"}",
                     first ? "" : ",", sx / (float)cw, (nyH + nyF) * 0.5f, nh * 0.55f, nh, label, dist, color);
            json += item;
            first = false;
        }

        if (aimOn && dist <= 200) {
            float sy = (float)ch - spHead.y + (nh * (float)ch * 0.25f);
            float sDist = hypotf(sx - (float)cw * 0.5f, sy - (float)ch * 0.5f);
            if (sDist < bestScrDist) {
                bestScrDist = sDist;
                hasBestTarget = true;
                bestTarget = {pos.x, pos.y + 1.25f, pos.z};
            }
        }
        return true;
    };

    for (const auto& it : roles) {
        if (!localTeamId.empty() && !it.teamId.empty() && it.teamId == localTeamId) {
            teamSkip++;
            continue; // Skip 1 party / same team
        }
        if (processTarget(it.role, "Enemy", "#EF4444")) enemyCnt++;
    }

    if (typeBot) {
        void* arr = findObjs(typeBot);
        if (core::IsValidPtr(arr)) {
            uint32_t len = 0;
            core::SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 48) len = 48;
            for (uint32_t i = 0; i < len; ++i) {
                void* bot = nullptr;
                if (core::SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), bot) && IsUnityAlive(bot)) {
                    if (processTarget(bot, "Bot", "#FACC15")) botCnt++;
                }
            }
        }
    }

    if (aimOn && hasBestTarget && IsUnityAlive(camCtrl)) {
        float dx = bestTarget.x - camPos.x;
        float dy = bestTarget.y - camPos.y;
        float dz = bestTarget.z - camPos.z;
        float horiz = hypotf(dx, dz);
        if (horiz > 0.01f) {
            float targetYaw = atan2f(dx, dz) * (180.0f / kPi);
            float targetPitch = -atan2f(dy, horiz) * (180.0f / kPi);

            float qx_y = 0.0f, qx_w = 1.0f, qy_x = 0.0f, qy_w = 1.0f;
            core::SafeRead((uintptr_t)camCtrl + 0xA4, qx_y);
            core::SafeRead((uintptr_t)camCtrl + 0xAC, qx_w);
            core::SafeRead((uintptr_t)camCtrl + 0xB0, qy_x);
            core::SafeRead((uintptr_t)camCtrl + 0xBC, qy_w);

            float curYaw = atan2f(2.0f * qx_w * qx_y, 1.0f - 2.0f * qx_y * qx_y) * (180.0f / kPi);
            float curPitch = atan2f(2.0f * qy_w * qy_x, 1.0f - 2.0f * qy_x * qy_x) * (180.0f / kPi);

            float newYaw = LerpAngleDeg(curYaw, targetYaw, smooth);
            float newPitch = LerpAngleDeg(curPitch, targetPitch, smooth);
            if (newPitch > 80.0f) newPitch = 80.0f;
            if (newPitch < -80.0f) newPitch = -80.0f;

            float halfY = (newYaw * kPi / 180.0f) * 0.5f;
            float sinY = sinf(halfY), cosY = cosf(halfY);
            core::Quat qYaw{0.0f, sinY, 0.0f, cosY};
            memcpy((void*)((uintptr_t)camCtrl + 0xA0), &qYaw, sizeof(qYaw));

            float halfP = (newPitch * kPi / 180.0f) * 0.5f;
            float sinP = sinf(halfP), cosP = cosf(halfP);
            core::Quat qPitch{sinP, 0.0f, 0.0f, cosP};
            memcpy((void*)((uintptr_t)camCtrl + 0xB0), &qPitch, sizeof(qPitch));

            void* lookX = nullptr;
            void* lookY = nullptr;
            if (core::SafeRead((uintptr_t)camCtrl + 0x88, lookX) && IsUnityAlive(lookX)) setLRot(lookX, &qYaw);
            if (core::SafeRead((uintptr_t)camCtrl + 0x90, lookY) && IsUnityAlive(lookY)) setLRot(lookY, &qPitch);
        }
    }

    json += "]";
    std::vector<std::string> batch;
    char hudBuf[128];
    snprintf(hudBuf, sizeof(hudBuf), "HUD:Sausage | Enemy:%d Bot:%d TeamSkip:%d", enemyCnt, botCnt, teamSkip);
    batch.emplace_back(hudBuf);

    char fovBuf[48];
    snprintf(fovBuf, sizeof(fovBuf), "FOV:%.3f", aimOn ? fov : 0.0f);
    batch.emplace_back(fovBuf);
    batch.emplace_back(espOn ? ("ESP:" + json) : "ESP:[]");
    core::QueueBridgeLines(batch);
}

typedef void (*CamUpdateFn)(void*);
CamUpdateFn g_OrigCamUpdate = nullptr;
void HookCameraUpdate(void* self) {
    if (g_OrigCamUpdate) g_OrigCamUpdate(self);
    const auto& esp = core::GetEspSettings();
    uintptr_t realBase = g_RealBase.load(std::memory_order_relaxed);
    if ((!esp.espEnabled.load(std::memory_order_relaxed) &&
         !esp.aimAssistEnabled.load(std::memory_order_relaxed)) || !realBase) {
        return;
    }

    static thread_local bool inTick = false;
    static long long lastTickMs = 0;
    if (inTick) return;
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
    if (nowMs - lastTickMs < 33) return;

    inTick = true;
    lastTickMs = nowMs;
    SausageEspTick(self, realBase, core::GetIl2CppHandle());
    inTick = false;
}

void EnsureSausageSwaps(uintptr_t libBase, void* il2cppHandle) {
    if (g_AllSwapped.load(std::memory_order_relaxed)) return;

    uintptr_t realBase = g_RealBase.load(std::memory_order_relaxed);
    if (!realBase && libBase) {
        uintptr_t symGetMainCam = core::ResolveIl2CppMethodBySym(libBase, il2cppHandle, "UnityEngine.Camera::get_main");
        if (symGetMainCam) {
            uintptr_t candidate = symGetMainCam - OFF_GET_MAIN_CAM;
            uint8_t elfMagic[4] = {0};
            if (core::SafeReadBytes((const void*)candidate, elfMagic, 4) && memcmp(elfMagic, ELFMAG, SELFMAG) == 0) {
                realBase = candidate;
            } else {
                realBase = libBase;
            }
            g_RealBase.store(realBase, std::memory_order_relaxed);
        }
    }
    if (!realBase) return;

    if (!g_AllSwapped.exchange(true)) {
        int swapped = 0;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "CameraController::Update", (void*)HookCameraUpdate, (void**)&g_OrigCamUpdate)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "BattleRoleFireComponent::IgnoreRecoilInternal", (void*)HookIgnoreRecoil, (void**)&g_OrigIgnoreRecoil)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "BattleRoleFireComponent::SetCameraRecoilInternal", (void*)HookSetCamRecoil, (void**)&g_OrigSetCamRecoil)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "PickItemNet::GetMaxLeftRightRecoil", (void*)HookPickLR, (void**)&g_OrigPickLR)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "PickItemNet::GetUpMaxRecoil", (void*)HookPickUpMax, (void**)&g_OrigPickUpMax)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "PickItemNet::GetUpMinRecoil", (void*)HookPickUpMin, (void**)&g_OrigPickUpMin)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "PickItemNet::GetDownRecoilRatio", (void*)HookPickDown, (void**)&g_OrigPickDown)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "GoldDashPickItemNet::GetMaxLeftRightRecoil", (void*)HookGoldLR, (void**)&g_OrigGoldLR)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "GoldDashPickItemNet::GetUpMaxRecoil", (void*)HookGoldUpMax, (void**)&g_OrigGoldUpMax)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "GoldDashPickItemNet::GetUpMinRecoil", (void*)HookGoldUpMin, (void**)&g_OrigGoldUpMin)) swapped++;
        if (core::SwapIl2CppMethodBySym(realBase, il2cppHandle, "GoldDashPickItemNet::GetDownRecoilRatio", (void*)HookGoldDown, (void**)&g_OrigGoldDown)) swapped++;

        char msg[160];
        snprintf(msg, sizeof(msg), "HUD:Sausage | MethodInfo swaps=%d realBase=0x%lx", swapped, (unsigned long)realBase);
        core::BridgeSendLine(msg);
        LOGI("Sausage MethodInfo swaps=%d @ realBase=0x%lx", swapped, (unsigned long)realBase);
    }
}

class SausageModule final : public core::GameModule {
public:
    const char* Name() const override { return "Sausage"; }

    bool OnRule(const core::CfgRule& r,
                uintptr_t libBase,
                uintptr_t,
                uintptr_t,
                uintptr_t,
                void* il2cppHandle) override {
        EnsureSausageSwaps(libBase, il2cppHandle);

        if (r.type == "esp_sausage") return true;
        if (r.type == "sausage_no_recoil") {
            g_NoRecoil.store(r.enabled, std::memory_order_relaxed);
            return true;
        }
        return false;
    }
};

SausageModule g_SausageModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_SausageModule;
}
