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

constexpr uintptr_t OFF_ONESTATE_UPDATE = 0x3A95900;
constexpr uintptr_t OFF_GET_MAIN_CAM    = 0x4CED584;
constexpr uintptr_t OFF_GET_STORAGE_CAM = 0x28CB70C;
constexpr uintptr_t OFF_SET_CAM_LOOK    = 0x28CB77C;
constexpr uintptr_t OFF_W2S             = 0x4CECA10;
constexpr uintptr_t OFF_GET_CAM_W       = 0x4CEBF0C;
constexpr uintptr_t OFF_GET_CAM_H       = 0x4CEBF48;
constexpr uintptr_t OFF_GET_TRANSFORM   = 0x4D36688;
constexpr uintptr_t OFF_GET_POSITION    = 0x4D4675C;
constexpr uintptr_t OFF_FIND_OBJECTS    = 0x4D3F924;

using OneStateUpdateFn = void (*)(void*, float);
OneStateUpdateFn g_OrigOneStateUpdate = nullptr;
std::atomic<bool> g_OneStateHooked{false};
std::atomic<bool> g_OneStateInWorld{false};

void OneStateEspTick(uintptr_t base, void* il2cppHandle, void* sysSelf) {
    if (!base) return;
    static void* typePedView = nullptr;
    static long long lastTypeTryMs = 0;
    if (!typePedView) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - lastTypeTryMs < 1000) return;
        lastTypeTryMs = nowMs;
        typePedView = core::FindCSharpSystemTypeNs(
            base, il2cppHandle,
            "dev.Scripts.ECS.Morpeh.Features.PedViewFeature.Providers",
            "PedViewProvider");
        if (!typePedView) return;
    }

    typedef void* (*GetMainCamFn)();
    typedef void* (*GetStorageCamFn)(void*);
    typedef void (*SetCamLookDirFn)(void*, float, float, float);
    typedef void (*W2SFn)(void*, const core::Vec3*, int, core::Vec3*);
    typedef int (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosFn)(void*, core::Vec3*);
    typedef void* (*FindObjsFn)(void*);

    auto getMainCam    = (GetMainCamFn)(base + OFF_GET_MAIN_CAM);
    auto getStorageCam = (GetStorageCamFn)(base + OFF_GET_STORAGE_CAM);
    auto setCamLookDir = (SetCamLookDirFn)(base + OFF_SET_CAM_LOOK);
    auto w2s           = (W2SFn)(base + OFF_W2S);
    auto getCamW       = (GetIntCamFn)(base + OFF_GET_CAM_W);
    auto getCamH       = (GetIntCamFn)(base + OFF_GET_CAM_H);
    auto getTr         = (GetTrFn)(base + OFF_GET_TRANSFORM);
    auto getPos        = (GetPosFn)(base + OFF_GET_POSITION);
    auto findObjs      = (FindObjsFn)(base + OFF_FIND_OBJECTS);

    void* camStorage = nullptr;
    if (core::IsValidPtr(sysSelf)) {
        core::SafeRead((uintptr_t)sysSelf + 0x10, camStorage);
    }
    void* cam = core::IsValidPtr(camStorage) ? getStorageCam(camStorage) : nullptr;
    if (!core::IsValidPtr(cam)) cam = getMainCam();
    if (!core::IsValidPtr(cam)) {
        g_OneStateInWorld.store(false, std::memory_order_relaxed);
        return;
    }

    int cw = getCamW(cam);
    int ch = getCamH(cam);
    if (cw <= 0 || ch <= 0) {
        g_OneStateInWorld.store(false, std::memory_order_relaxed);
        return;
    }

    void* camTr = getTr(cam);
    core::Vec3 camPos{0, 0, 0};
    bool hasCamPos = false;
    if (core::IsValidPtr(camTr)) {
        getPos(camTr, &camPos);
        hasCamPos = true;
    }

    const auto& esp = core::GetEspSettings();
    bool espOn = esp.espEnabled.load(std::memory_order_relaxed);
    bool aimOn = esp.aimAssistEnabled.load(std::memory_order_relaxed);
    float fovNorm = esp.fovRadius.load(std::memory_order_relaxed);
    float fovPx = (fovNorm > 0.0f ? fovNorm : 0.22f) * (float)ch;

    float bestWorldDist = 999999.0f;
    bool hasBestAim = false;
    core::Vec3 bestAimPos{0, 0, 0};

    std::string json = "[";
    bool first = true;
    int pedCount = 0;
    size_t rawSamples = 0;

    if (typePedView) {
        void* arr = findObjs(typePedView);
        if (core::IsValidPtr(arr)) {
            uint32_t len = 0;
            core::SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 64) len = 64;

            struct PedSample { core::Vec3 pos; float camDist; };
            std::vector<PedSample> samples;
            samples.reserve(len);
            int localIdx = -1;
            float minCamDist = 4.6f;

            for (uint32_t i = 0; i < len; ++i) {
                void* p = nullptr;
                if (!core::SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), p) || !core::IsValidPtr(p)) continue;
                void* tr = getTr(p);
                if (!core::IsValidPtr(tr)) continue;
                core::Vec3 pos{};
                getPos(tr, &pos);
                float dCam = 9999.0f;
                if (hasCamPos) {
                    float dx = pos.x - camPos.x;
                    float dy = pos.y - camPos.y;
                    float dz = pos.z - camPos.z;
                    dCam = sqrtf(dx * dx + dy * dy + dz * dz);
                    if (dCam < minCamDist) {
                        minCamDist = dCam;
                        localIdx = (int)samples.size();
                    }
                }
                samples.push_back({pos, dCam});
            }
            rawSamples = samples.size();

            for (int i = 0; i < (int)samples.size(); ++i) {
                if (i == localIdx) continue;
                const core::Vec3& pos = samples[i].pos;
                float dist = samples[i].camDist;
                if (dist > 300.0f) continue;

                core::Vec3 headPos{pos.x, pos.y + 1.75f, pos.z};
                core::Vec3 aimPos{pos.x, pos.y + 1.45f, pos.z};

                if (aimOn && hasCamPos && dist <= 180.0f) {
                    core::Vec3 aimScr{};
                    w2s(cam, &aimPos, 2, &aimScr);
                    if (aimScr.z > 0.1f) {
                        float sx = aimScr.x;
                        float sy = (float)ch - aimScr.y;
                        float sd = sqrtf((sx - (float)cw * 0.5f) * (sx - (float)cw * 0.5f) +
                                         (sy - (float)ch * 0.5f) * (sy - (float)ch * 0.5f));
                        if (sd <= fovPx && dist < bestWorldDist) {
                            bestWorldDist = dist;
                            bestAimPos = aimPos;
                            hasBestAim = true;
                        }
                    }
                }

                if (!espOn) continue;
                core::Vec3 spFoot{}, spHead{};
                w2s(cam, &pos, 2, &spFoot);
                w2s(cam, &headPos, 2, &spHead);
                if (spFoot.z <= 0.1f || spHead.z <= 0.1f) continue;

                float nx = spFoot.x / (float)cw;
                float nyFoot = 1.0f - (spFoot.y / (float)ch);
                float nyHead = 1.0f - (spHead.y / (float)ch);
                float nh = fabsf(nyFoot - nyHead);
                if (nh < 0.015f) nh = 0.015f;
                float nw = nh * 0.55f;
                float nyCenter = (nyHead + nyFoot) * 0.5f;

                char item[256];
                snprintf(item, sizeof(item),
                         "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"Ped [%dm]\",\"color\":\"#EF4444\"}",
                         first ? "" : ",", nx, nyCenter, nw, nh, (int)dist);
                json += item;
                first = false;
                pedCount++;
            }
        }
    }

    g_OneStateInWorld.store(rawSamples > 0, std::memory_order_relaxed);

    if (aimOn && hasBestAim && core::IsValidPtr(camStorage) && hasCamPos) {
        float dx = bestAimPos.x - camPos.x;
        float dy = bestAimPos.y - camPos.y;
        float dz = bestAimPos.z - camPos.z;
        float len = sqrtf(dx * dx + dy * dy + dz * dz);
        if (len > 0.1f) {
            setCamLookDir(camStorage, dx / len, dy / len, dz / len);
        }
    }

    json += "]";
    static int osTick = 0;
    static float lastFov = -1.0f;
    osTick++;
    std::vector<std::string> batch;
    float sendFov = aimOn ? fovNorm : 0.0f;
    if (fabsf(sendFov - lastFov) > 0.001f || (osTick % 30 == 0)) {
        lastFov = sendFov;
        char fbuf[48];
        snprintf(fbuf, sizeof(fbuf), "FOV:%.3f", sendFov);
        batch.emplace_back(fbuf);
    }
    char hbuf[128];
    if (rawSamples == 0) {
        snprintf(hbuf, sizeof(hbuf), "HUD:OneState | Loading Server...");
    } else {
        snprintf(hbuf, sizeof(hbuf), "HUD:OneState | Peds:%d | Aim:%s", pedCount, aimOn ? "ON" : "OFF");
    }
    batch.emplace_back(hbuf);
    batch.emplace_back(espOn ? ("ESP:" + json) : "ESP:[]");
    core::QueueBridgeLines(batch);
}

void TryRunOneStateEspOnUnityMain(void* sysSelf) {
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
    long long minInterval = g_OneStateInWorld.load(std::memory_order_relaxed) ? 16 : 500;
    if (nowMs - lastTickMs < minInterval) return;

    inTick = true;
    lastTickMs = nowMs;
    OneStateEspTick(il2cppBase, core::GetIl2CppHandle(), sysSelf);
    inTick = false;
}

void HookOneStateUpdate(void* self, float dt) {
    if (g_OrigOneStateUpdate) {
        g_OrigOneStateUpdate(self, dt);
    }
    TryRunOneStateEspOnUnityMain(self);
}

class OneStateModule final : public core::GameModule {
public:
    const char* Name() const override { return "OneState"; }

    bool OnRule(const core::CfgRule& rule,
                uintptr_t libBase,
                uintptr_t libEnd,
                uintptr_t targetAddr,
                uintptr_t,
                void*) override {
        if (rule.type != "esp_onestate") return false;
        if (!g_OneStateHooked.load(std::memory_order_relaxed)) {
            uintptr_t hookAddr = targetAddr ? targetAddr : (libBase + OFF_ONESTATE_UPDATE);
            if (!libEnd || hookAddr < libEnd) {
                if (core::InstallInlineHook((void*)hookAddr, (void*)HookOneStateUpdate, (void**)&g_OrigOneStateUpdate)) {
                    g_OneStateHooked.store(true, std::memory_order_relaxed);
                    core::SetEspHookSlot(101);
                    LOGI("A64Hook installed: esp_onestate @ 0x%lx", (unsigned long)(hookAddr - libBase));
                }
            }
        }
        return true;
    }
};

OneStateModule g_OneStateModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_OneStateModule;
}
