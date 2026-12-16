#include "../game_module.h"
#include "../../core/hook_engine.h"
#include "../../core/log.h"

#include <math.h>
#include <stdint.h>

#include <atomic>

namespace {

constexpr uintptr_t OFF_LOOT_UPDATE_0 = 0x3FAE0FC;
constexpr uintptr_t OFF_LOOT_UPDATE_1 = 0x3FB0540;
constexpr uintptr_t OFF_LOOT_UPDATE_2 = 0x3FAFF6C;

std::atomic<bool> g_WlGodmode{false};
std::atomic<bool> g_WlDamageEn{false};
std::atomic<float> g_WlDamageMult{1.0f};
std::atomic<bool> g_WlCritEn{false};
std::atomic<bool> g_WlInstaKillEn{false};
std::atomic<bool> g_WlFastGatherEn{false};
std::atomic<float> g_WlFastGatherMult{1.0f};
std::atomic<bool> g_WlFastLootEn{false};
std::atomic<float> g_WlFastLootMult{1.0f};
std::atomic<bool> g_WlLootMultEn{false};
std::atomic<float> g_WlLootMultVal{1.0f};

bool IsWestlandPlayerModel(void* ptr) {
    uintptr_t v = (uintptr_t)ptr;
    if (v <= 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
    return *(uint8_t*)(v + 0xC8) == 1;
}

typedef int (*WlEvalImmortalFn)(void*);
WlEvalImmortalFn g_OrigWlImmortal = nullptr;
int HookWlImmortal(void* target) {
    if (g_WlGodmode.load(std::memory_order_relaxed) && IsWestlandPlayerModel(target)) return 1;
    return g_OrigWlImmortal ? g_OrigWlImmortal(target) : 0;
}

typedef float (*WlCalcDmgFn)(void*, void*, void*, void*, float);
WlCalcDmgFn g_OrigWlCalcDmg = nullptr;
float HookWlCalcDmg(void* attacker, void* weaponDesc, void* weaponStack, void* dmgForCrit, float maxDmg) {
    float d = g_OrigWlCalcDmg ? g_OrigWlCalcDmg(attacker, weaponDesc, weaponStack, dmgForCrit, maxDmg) : 0.0f;
    if (g_WlDamageEn.load(std::memory_order_relaxed) && IsWestlandPlayerModel(attacker)) {
        float m = g_WlDamageMult.load(std::memory_order_relaxed);
        if (m > 1.0f) d *= m;
    }
    return d;
}

typedef int (*WlCheckCritFn)(void*, void*, void*, void*);
WlCheckCritFn g_OrigWlCheckCrit = nullptr;
int HookWlCheckCrit(void* attacker, void* weaponDesc, void* weaponStack, void* player) {
    if (g_WlCritEn.load(std::memory_order_relaxed) && IsWestlandPlayerModel(attacker)) return 1;
    return g_OrigWlCheckCrit ? g_OrigWlCheckCrit(attacker, weaponDesc, weaponStack, player) : 0;
}

typedef int (*WlInstaKillFn)(void*, void*, void*);
WlInstaKillFn g_OrigWlInstaKill = nullptr;
int HookWlInstaKill(void* attacker, void* target, void* weaponStack) {
    if (g_WlInstaKillEn.load(std::memory_order_relaxed) && IsWestlandPlayerModel(attacker)) return 1;
    return g_OrigWlInstaKill ? g_OrigWlInstaKill(attacker, target, weaponStack) : 0;
}

typedef void (*WlActionUpdateFn)(void*, double);
WlActionUpdateFn g_OrigWlGatherUpdate = nullptr;
void HookWlGatherUpdate(void* self, double dt) {
    if (g_WlFastGatherEn.load(std::memory_order_relaxed)) {
        float m = g_WlFastGatherMult.load(std::memory_order_relaxed);
        if (m > 1.0f) dt *= (double)m;
    }
    if (g_OrigWlGatherUpdate) g_OrigWlGatherUpdate(self, dt);
}

WlActionUpdateFn g_OrigWlLootUpdate[3] = {nullptr, nullptr, nullptr};
template <int I>
void HookWlLootUpdate(void* self, double dt) {
    if (g_WlFastLootEn.load(std::memory_order_relaxed)) {
        float m = g_WlFastLootMult.load(std::memory_order_relaxed);
        if (m > 1.0f) dt *= (double)m;
    }
    if (g_OrigWlLootUpdate[I]) g_OrigWlLootUpdate[I](self, dt);
}

typedef int (*WlEvalCountFn)(void*, void*, int);
WlEvalCountFn g_OrigWlEvalCount = nullptr;
int HookWlEvalCount(void* item, void* rnd, int allItems) {
    int c = g_OrigWlEvalCount ? g_OrigWlEvalCount(item, rnd, allItems) : 0;
    if (c > 0 && g_WlLootMultEn.load(std::memory_order_relaxed)) {
        int m = (int)roundf(g_WlLootMultVal.load(std::memory_order_relaxed));
        if (m > 1) c *= m;
    }
    return c;
}

class WestlandModule final : public core::GameModule {
public:
    const char* Name() const override { return "Westland"; }

    bool OnRule(const core::CfgRule& r,
                uintptr_t libBase,
                uintptr_t libEnd,
                uintptr_t targetAddr,
                uintptr_t,
                void*) override {
        auto validTarget = [libBase, libEnd](uintptr_t addr) {
            return addr != 0 && addr >= libBase && (!libEnd || addr < libEnd);
        };

        if (r.type == "westland_godmode") {
            static bool hooked = false;
            g_WlGodmode.store(r.enabled, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlImmortal, (void**)&g_OrigWlImmortal);
            }
            return true;
        }
        if (r.type == "westland_damage") {
            static bool hooked = false;
            g_WlDamageEn.store(r.enabled, std::memory_order_relaxed);
            g_WlDamageMult.store((float)r.value, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlCalcDmg, (void**)&g_OrigWlCalcDmg);
            }
            return true;
        }
        if (r.type == "westland_crit") {
            static bool hooked = false;
            g_WlCritEn.store(r.enabled, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlCheckCrit, (void**)&g_OrigWlCheckCrit);
            }
            return true;
        }
        if (r.type == "westland_instakill") {
            static bool hooked = false;
            g_WlInstaKillEn.store(r.enabled, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlInstaKill, (void**)&g_OrigWlInstaKill);
            }
            return true;
        }
        if (r.type == "westland_fast_gather") {
            static bool hooked = false;
            g_WlFastGatherEn.store(r.enabled, std::memory_order_relaxed);
            g_WlFastGatherMult.store((float)r.value, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlGatherUpdate, (void**)&g_OrigWlGatherUpdate);
            }
            return true;
        }
        if (r.type == "westland_fast_loot") {
            static bool hooked = false;
            g_WlFastLootEn.store(r.enabled, std::memory_order_relaxed);
            g_WlFastLootMult.store((float)r.value, std::memory_order_relaxed);
            if (!hooked && r.enabled) {
                bool ok0 = core::InstallInlineHook((void*)(libBase + OFF_LOOT_UPDATE_0), (void*)HookWlLootUpdate<0>, (void**)&g_OrigWlLootUpdate[0]);
                bool ok1 = core::InstallInlineHook((void*)(libBase + OFF_LOOT_UPDATE_1), (void*)HookWlLootUpdate<1>, (void**)&g_OrigWlLootUpdate[1]);
                bool ok2 = core::InstallInlineHook((void*)(libBase + OFF_LOOT_UPDATE_2), (void*)HookWlLootUpdate<2>, (void**)&g_OrigWlLootUpdate[2]);
                hooked = ok0 || ok1 || ok2;
            }
            return true;
        }
        if (r.type == "westland_loot_mult") {
            static bool hooked = false;
            g_WlLootMultEn.store(r.enabled, std::memory_order_relaxed);
            g_WlLootMultVal.store((float)r.value, std::memory_order_relaxed);
            if (!hooked && r.enabled && validTarget(targetAddr)) {
                hooked = core::InstallInlineHook((void*)targetAddr, (void*)HookWlEvalCount, (void**)&g_OrigWlEvalCount);
            }
            return true;
        }
        return false;
    }
};

WestlandModule g_WestlandModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_WestlandModule;
}
