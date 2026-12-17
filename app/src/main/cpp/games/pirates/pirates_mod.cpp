#include "../game_module.h"
#include "../../core/bridge.h"
#include "../../core/hook_engine.h"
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

constexpr uintptr_t OFF_BATTLE_UPDATE     = 0x467185C;
constexpr uintptr_t OFF_GET_MAIN_CAM      = 0x8631614;
constexpr uintptr_t OFF_W2S_INJECTED      = 0x86307F4;
constexpr uintptr_t OFF_GET_CAM_W         = 0x862F29C;
constexpr uintptr_t OFF_GET_CAM_H         = 0x862F350;
constexpr uintptr_t OFF_GET_TRANSFORM     = 0x869D3D4;
constexpr uintptr_t OFF_GET_POS_INJECTED  = 0x86B3E34;
constexpr uintptr_t OFF_FIND_OBJECTS      = 0x86A9FB4;

constexpr uintptr_t OFF_IS_DEAD           = 0x4391644;
constexpr uintptr_t OFF_IS_IMMORTAL       = 0x4391A88;
constexpr uintptr_t OFF_CALC_ATK_DMG      = 0x43E7164;
constexpr uintptr_t OFF_APPLY_CRIT        = 0x43E734C;
constexpr uintptr_t OFF_CHANGE_DUR        = 0x4332DC8;
constexpr uintptr_t OFF_QUICK_LOOT_UPDATE = 0x4232C80;
constexpr uintptr_t OFF_GATHER_UPDATE     = 0x4374810;

std::atomic<uintptr_t> g_RealBase{0};
std::atomic<bool> g_PirateGodmode{false};
std::atomic<bool> g_PirateDamageEn{false};
std::atomic<float> g_PirateDamageMult{10.0f};
std::atomic<bool> g_PirateCritEn{false};
std::atomic<bool> g_PirateUnliDurEn{false};
std::atomic<bool> g_PirateFastLootEn{false};
std::atomic<float> g_PirateFastLootMult{15.0f};
std::atomic<bool> g_PirateFastGatherEn{false};
std::atomic<float> g_PirateFastGatherMult{15.0f};
std::atomic<bool> g_AllHooksInstalled{false};

inline bool IsPiratesPlayerModel(void* ptr) {
    uintptr_t v = (uintptr_t)ptr;
    if (v <= 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
    uint8_t isPlayer = 0;
    return core::SafeRead(v + 0x2A0, isPlayer) && isPlayer == 1;
}

typedef int (*GetIsImmortalFn)(void*);
GetIsImmortalFn g_OrigIsImmortal = nullptr;
int HookIsImmortal(void* self) {
    if (g_PirateGodmode.load(std::memory_order_relaxed) && IsPiratesPlayerModel(self)) return 1;
    return g_OrigIsImmortal ? g_OrigIsImmortal(self) : 0;
}

typedef float (*CalcAtkDmgFn)(void*, void*, void*);
CalcAtkDmgFn g_OrigCalcAtkDmg = nullptr;
float HookCalcAtkDmg(void* character, void* weaponDesc, void* weaponStack) {
    float d = g_OrigCalcAtkDmg ? g_OrigCalcAtkDmg(character, weaponDesc, weaponStack) : 0.0f;
    if (g_PirateDamageEn.load(std::memory_order_relaxed) && IsPiratesPlayerModel(character)) {
        float m = g_PirateDamageMult.load(std::memory_order_relaxed);
        if (m > 1.0f) d *= m;
    }
    return d;
}

typedef float (*ApplyCritFn)(float, void*, void*, void*, void*, void*, uint8_t*);
ApplyCritFn g_OrigApplyCrit = nullptr;
float HookApplyCrit(float damage, void* character, void* weaponDesc, void* weaponStack,
                    void* target, void* references, uint8_t* isCritical) {
    if (g_PirateCritEn.load(std::memory_order_relaxed) && IsPiratesPlayerModel(character)) {
        if ((uintptr_t)isCritical > 0x10000ULL && (uintptr_t)isCritical < 0x0000FFFFFFFFFFFFULL) {
            *isCritical = 1;
        }
    }
    return g_OrigApplyCrit
        ? g_OrigApplyCrit(damage, character, weaponDesc, weaponStack, target, references, isCritical)
        : damage;
}

typedef int (*ChangeDurFn)(void*, int);
ChangeDurFn g_OrigChangeDur = nullptr;
int HookChangeDur(void* self, int diff) {
    if (g_PirateUnliDurEn.load(std::memory_order_relaxed) && diff < 0) {
        diff = 0;
    }
    return g_OrigChangeDur ? g_OrigChangeDur(self, diff) : 0;
}

typedef void (*QuickLootUpdateFn)(void*, double);
QuickLootUpdateFn g_OrigQuickLootUpdate = nullptr;
void HookQuickLootUpdate(void* self, double dt) {
    if (g_PirateFastLootEn.load(std::memory_order_relaxed)) {
        float m = g_PirateFastLootMult.load(std::memory_order_relaxed);
        if (m > 1.0f) dt *= (double)m;
    }
    if (g_OrigQuickLootUpdate) g_OrigQuickLootUpdate(self, dt);
}

typedef void (*GatherUpdateFn)(void*, double);
GatherUpdateFn g_OrigGatherUpdate = nullptr;
void HookGatherUpdate(void* self, double dt) {
    if (g_PirateFastGatherEn.load(std::memory_order_relaxed)) {
        float m = g_PirateFastGatherMult.load(std::memory_order_relaxed);
        if (m > 1.0f) dt *= (double)m;
    }
    if (g_OrigGatherUpdate) g_OrigGatherUpdate(self, dt);
}

inline void* GetUnityNativePtr(void* managedObj) {
    if (!core::IsValidPtr(managedObj)) return nullptr;
    void* nativePtr = nullptr;
    if (!core::SafeRead((uintptr_t)managedObj + 0x10, nativePtr) || !core::IsValidPtr(nativePtr)) {
        return nullptr;
    }
    return nativePtr;
}

void PiratesEspTick(void* battleCtrl, uintptr_t realBase, void* il2cppHandle) {
    if (!realBase) return;
    static void* typeCharCtrl  = nullptr;
    static void* typeChestCtrl = nullptr;
    static long long lastTryMs = 0;

    if (!typeCharCtrl || !typeChestCtrl) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - lastTryMs >= 1000) {
            lastTryMs = nowMs;
            if (!typeCharCtrl) {
                typeCharCtrl = core::FindCSharpSystemTypeNs(realBase, il2cppHandle, "Core.Game.Battle.Character", "GameCharacterController");
            }
            if (!typeChestCtrl) {
                typeChestCtrl = core::FindCSharpSystemTypeNs(realBase, il2cppHandle, "Core.Game.Battle.Location.Generation", "LocationChestController");
            }
        }
    }

    typedef void* (*GetMainCamFn)();
    typedef void (*W2SInjectedFn)(void*, const core::Vec3*, int, core::Vec3*);
    typedef int (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosInjectedFn)(void*, core::Vec3*);
    typedef void* (*FindObjsFn)(void*);
    typedef int (*IsDeadFn)(void*);

    auto getMainCam = (GetMainCamFn)(realBase + OFF_GET_MAIN_CAM);
    auto w2s        = (W2SInjectedFn)(realBase + OFF_W2S_INJECTED);
    auto getCamW    = (GetIntCamFn)(realBase + OFF_GET_CAM_W);
    auto getCamH    = (GetIntCamFn)(realBase + OFF_GET_CAM_H);
    auto getTr      = (GetTrFn)(realBase + OFF_GET_TRANSFORM);
    auto getPos     = (GetPosInjectedFn)(realBase + OFF_GET_POS_INJECTED);
    auto findObjs   = (FindObjsFn)(realBase + OFF_FIND_OBJECTS);
    auto isDeadFn   = (IsDeadFn)(realBase + OFF_IS_DEAD);

    void* cam = nullptr;
    if (core::IsValidPtr(battleCtrl)) {
        void* camSys = nullptr;
        if (core::SafeRead((uintptr_t)battleCtrl + 0x88, camSys) && core::IsValidPtr(camSys)) {
            core::SafeRead((uintptr_t)camSys + 0x38, cam);
        }
    }
    if (!core::IsValidPtr(cam)) {
        cam = getMainCam();
    }
    void* camNative = GetUnityNativePtr(cam);
    if (!camNative) return;
    int cw = getCamW(cam);
    int ch = getCamH(cam);
    if (cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    void* camTrNative = GetUnityNativePtr(camTr);
    core::Vec3 camPos{0, 0, 0};
    if (camTrNative) getPos(camTrNative, &camPos);

    std::string json = "[";
    bool first = true;
    int unitCount = 0, chestCount = 0;

    auto appendBox = [&](const core::Vec3& pos, float heightWorld, const char* label, const char* color) {
        core::Vec3 headPos{pos.x, pos.y + heightWorld, pos.z};
        core::Vec3 spFoot{0, 0, 0}, spHead{0, 0, 0};
        w2s(camNative, &pos, 2, &spFoot);
        w2s(camNative, &headPos, 2, &spHead);
        if (spFoot.z <= 0.1f || spHead.z <= 0.1f) return;

        float nx = spFoot.x / (float)cw;
        float nyFoot = 1.0f - (spFoot.y / (float)ch);
        float nyHead = 1.0f - (spHead.y / (float)ch);
        float nh = fabsf(nyFoot - nyHead);
        if (nh < 0.015f) nh = 0.015f;
        float nw = nh * 0.55f;
        float nyCenter = (nyHead + nyFoot) * 0.5f;

        float dx = pos.x - camPos.x, dy = pos.y - camPos.y, dz = pos.z - camPos.z;
        int dist = (int)sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > 300) return;

        char item[256];
        snprintf(item, sizeof(item),
                 "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s [%dm]\",\"color\":\"%s\"}",
                 first ? "" : ",", nx, nyCenter, nw, nh, label, dist, color);
        json += item;
        first = false;
    };

    if (typeCharCtrl) {
        void* arr = findObjs(typeCharCtrl);
        if (core::IsValidPtr(arr)) {
            uint32_t len = 0;
            core::SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 64) len = 64;
            for (uint32_t i = 0; i < len; ++i) {
                void* c = nullptr;
                if (!core::SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), c) || !core::IsValidPtr(c)) continue;
                void* model = nullptr;
                core::SafeRead((uintptr_t)c + 0x70, model);
                if (core::IsValidPtr(model)) {
                    if (IsPiratesPlayerModel(model)) continue;
                    if (isDeadFn(model)) continue;
                }
                void* tr = getTr(c);
                void* trNative = GetUnityNativePtr(tr);
                if (!trNative) continue;
                core::Vec3 pos{0, 0, 0};
                getPos(trNative, &pos);

                int iconType = 0;
                core::SafeRead((uintptr_t)c + 0x190, iconType);
                const char* label = "Enemy";
                const char* color = "#EF4444";
                if (iconType == 5) {
                    label = "Ally";
                    color = "#22C55E";
                } else if (iconType == 6) {
                    label = "Monster";
                    color = "#FACC15";
                } else if (iconType == 2 || iconType == 8 || iconType == 9 || iconType == 10) {
                    label = "Corpse";
                    color = "#38BDF8";
                }
                appendBox(pos, 1.75f, label, color);
                unitCount++;
            }
        }
    }

    if (typeChestCtrl) {
        void* arr = findObjs(typeChestCtrl);
        if (core::IsValidPtr(arr)) {
            uint32_t len = 0;
            core::SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 48) len = 48;
            for (uint32_t i = 0; i < len; ++i) {
                void* l = nullptr;
                if (!core::SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), l) || !core::IsValidPtr(l)) continue;
                void* tr = getTr(l);
                void* trNative = GetUnityNativePtr(tr);
                if (!trNative) continue;
                core::Vec3 pos{0, 0, 0};
                getPos(trNative, &pos);
                appendBox(pos, 1.0f, "Chest", "#38BDF8");
                chestCount++;
            }
        }
    }

    json += "]";
    std::vector<std::string> batch;
    char hudBuf[128];
    snprintf(hudBuf, sizeof(hudBuf), "HUD:Pirates | Units:%d Chest:%d", unitCount, chestCount);
    batch.emplace_back(hudBuf);
    const auto& esp = core::GetEspSettings();
    batch.emplace_back(esp.espEnabled.load(std::memory_order_relaxed) ? ("ESP:" + json) : "ESP:[]");
    core::QueueBridgeLines(batch);
}

typedef void (*BattleUpdateFn)(void*);
BattleUpdateFn g_OrigBattleUpdate = nullptr;
void HookBattleUpdate(void* self) {
    if (g_OrigBattleUpdate) g_OrigBattleUpdate(self);
    const auto& esp = core::GetEspSettings();
    uintptr_t realBase = g_RealBase.load(std::memory_order_relaxed);
    if (!esp.espEnabled.load(std::memory_order_relaxed) || !realBase) return;

    static thread_local bool inTick = false;
    static long long lastTickMs = 0;
    if (inTick) return;
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
    if (nowMs - lastTickMs < 33) return;

    inTick = true;
    lastTickMs = nowMs;
    PiratesEspTick(self, realBase, core::GetIl2CppHandle());
    inTick = false;
}

void EnsurePiratesHooks(uintptr_t libBase, void* il2cppHandle) {
    if (g_AllHooksInstalled.load(std::memory_order_relaxed)) return;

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
            char msg[160];
            snprintf(msg, sizeof(msg), "HUD:Pirates | realBase=0x%lx (cam=0x%lx)",
                     (unsigned long)realBase, (unsigned long)symGetMainCam);
            core::BridgeSendLine(msg);
        }
    }
    if (!realBase) return;

    if (!g_AllHooksInstalled.exchange(true)) {
        core::InstallInlineHook((void*)(realBase + OFF_BATTLE_UPDATE),     (void*)HookBattleUpdate,    (void**)&g_OrigBattleUpdate);
        core::InstallInlineHook((void*)(realBase + OFF_IS_IMMORTAL),       (void*)HookIsImmortal,      (void**)&g_OrigIsImmortal);
        core::InstallInlineHook((void*)(realBase + OFF_CALC_ATK_DMG),      (void*)HookCalcAtkDmg,      (void**)&g_OrigCalcAtkDmg);
        core::InstallInlineHook((void*)(realBase + OFF_APPLY_CRIT),        (void*)HookApplyCrit,       (void**)&g_OrigApplyCrit);
        core::InstallInlineHook((void*)(realBase + OFF_CHANGE_DUR),        (void*)HookChangeDur,       (void**)&g_OrigChangeDur);
        core::InstallInlineHook((void*)(realBase + OFF_QUICK_LOOT_UPDATE), (void*)HookQuickLootUpdate, (void**)&g_OrigQuickLootUpdate);
        core::InstallInlineHook((void*)(realBase + OFF_GATHER_UPDATE),     (void*)HookGatherUpdate,    (void**)&g_OrigGatherUpdate);
        LOGI("Pirates hooks installed @ realBase=0x%lx", (unsigned long)realBase);
    }
}

class PiratesModule final : public core::GameModule {
public:
    const char* Name() const override { return "Pirates"; }

    bool OnRule(const core::CfgRule& r,
                uintptr_t libBase,
                uintptr_t,
                uintptr_t,
                uintptr_t,
                void* il2cppHandle) override {
        EnsurePiratesHooks(libBase, il2cppHandle);

        if (r.type == "esp_pirates") {
            return true;
        }
        if (r.type == "pirates_godmode") {
            g_PirateGodmode.store(r.enabled, std::memory_order_relaxed);
            return true;
        }
        if (r.type == "pirates_damage") {
            g_PirateDamageEn.store(r.enabled, std::memory_order_relaxed);
            g_PirateDamageMult.store((float)r.value, std::memory_order_relaxed);
            return true;
        }
        if (r.type == "pirates_crit") {
            g_PirateCritEn.store(r.enabled, std::memory_order_relaxed);
            return true;
        }
        if (r.type == "pirates_unli_durability") {
            g_PirateUnliDurEn.store(r.enabled, std::memory_order_relaxed);
            return true;
        }
        if (r.type == "pirates_fast_loot") {
            g_PirateFastLootEn.store(r.enabled, std::memory_order_relaxed);
            g_PirateFastLootMult.store((float)r.value, std::memory_order_relaxed);
            return true;
        }
        if (r.type == "pirates_fast_gather") {
            g_PirateFastGatherEn.store(r.enabled, std::memory_order_relaxed);
            g_PirateFastGatherMult.store((float)r.value, std::memory_order_relaxed);
            return true;
        }
        return false;
    }
};

PiratesModule g_PiratesModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_PiratesModule;
}
