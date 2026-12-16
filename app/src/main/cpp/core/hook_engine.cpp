#include "hook_engine.h"
#include "log.h"
#include "memory.h"

#ifdef __aarch64__
#include "And64InlineHook.hpp"
#endif

#include <atomic>
#include <unordered_map>

namespace core {

namespace {

struct HookState {
    void* orig = nullptr;
    std::atomic<bool> enabled{false};
    std::atomic<intptr_t> intVal{0};
    std::atomic<float> floatVal{0.0f};
    bool installed = false;
    int kind = 0; // 1=bool/int, 2=float, 3=void
};

constexpr int MAX_HOOKS = 32;
HookState g_Hooks[MAX_HOOKS];
std::atomic<int> g_EspHookSlot{-1};
EspTickFn g_EspTickCb = nullptr;

std::unordered_map<std::string, KittyPatch> g_Patches;
std::unordered_map<std::string, int> g_HookIndexMap;
int g_NextHookIdx = 0;

template <int N>
void* HookPtrStub(void* a0, void* a1, void* a2, void* a3) {
    if (g_Hooks[N].enabled.load(std::memory_order_relaxed)) {
        return (void*)g_Hooks[N].intVal.load(std::memory_order_relaxed);
    }
    typedef void* (*OrigFn)(void*, void*, void*, void*);
    return ((OrigFn)g_Hooks[N].orig)(a0, a1, a2, a3);
}

template <int N>
float HookFloatStub(void* a0, void* a1, void* a2, void* a3) {
    if (N == g_EspHookSlot.load(std::memory_order_relaxed) && g_EspTickCb) {
        g_EspTickCb();
    }
    if (g_Hooks[N].enabled.load(std::memory_order_relaxed)) {
        return g_Hooks[N].floatVal.load(std::memory_order_relaxed);
    }
    typedef float (*OrigFn)(void*, void*, void*, void*);
    return ((OrigFn)g_Hooks[N].orig)(a0, a1, a2, a3);
}

template <int N>
void HookVoidStub(void* a0, void* a1, void* a2, void* a3) {
    if (g_Hooks[N].enabled.load(std::memory_order_relaxed)) {
        return;
    }
    typedef void (*OrigFn)(void*, void*, void*, void*);
    ((OrigFn)g_Hooks[N].orig)(a0, a1, a2, a3);
}

typedef void* (*PtrStubFn)(void*, void*, void*, void*);
typedef float (*FloatStubFn)(void*, void*, void*, void*);
typedef void (*VoidStubFn)(void*, void*, void*, void*);

template <int... Is>
struct StubTables {
    static constexpr PtrStubFn ptrs[sizeof...(Is)] = { &HookPtrStub<Is>... };
    static constexpr FloatStubFn floats[sizeof...(Is)] = { &HookFloatStub<Is>... };
    static constexpr VoidStubFn voids[sizeof...(Is)] = { &HookVoidStub<Is>... };
};

template <int... Is>
constexpr PtrStubFn StubTables<Is...>::ptrs[sizeof...(Is)];
template <int... Is>
constexpr FloatStubFn StubTables<Is...>::floats[sizeof...(Is)];
template <int... Is>
constexpr VoidStubFn StubTables<Is...>::voids[sizeof...(Is)];

using Table32 = StubTables<0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31>;

} // namespace

bool InstallInlineHook(void* target, void* replaceFn, void** origFn) {
#ifdef __aarch64__
    if (!target || !replaceFn) return false;
    A64HookFunction(target, replaceFn, origFn);
    return true;
#else
    (void)target;
    (void)replaceFn;
    (void)origFn;
    return false;
#endif
}

bool IsGenericRuleType(const std::string& type) {
    return type == "patch" ||
           type == "hook_ret_bool" ||
           type == "hook_ret_int" ||
           type == "hook_ret_float" ||
           type == "hook_ret_void";
}

bool HasGenericRuleState(const std::string& id) {
    return g_Patches.find(id) != g_Patches.end() ||
           g_HookIndexMap.find(id) != g_HookIndexMap.end();
}

void ApplyGenericRule(const CfgRule& r, uintptr_t target) {
    if (r.type == "patch") {
        auto it = g_Patches.find(r.id);
        if (it == g_Patches.end()) {
            KittyPatch kp;
            if (kp.Init(target, r.hex)) {
                kp.Apply(r.enabled);
                g_Patches[r.id] = kp;
            }
        } else {
            it->second.Apply(r.enabled);
        }
        return;
    }

    if (r.type == "hook_ret_bool" || r.type == "hook_ret_int" ||
        r.type == "hook_ret_float" || r.type == "hook_ret_void") {
        int idx = -1;
        auto it = g_HookIndexMap.find(r.id);
        if (it == g_HookIndexMap.end()) {
            if (g_NextHookIdx >= MAX_HOOKS) return;
            idx = g_NextHookIdx++;
            g_HookIndexMap[r.id] = idx;

            void* replaceFn = nullptr;
            if (r.type == "hook_ret_float") {
                g_Hooks[idx].kind = 2;
                replaceFn = (void*)Table32::floats[idx];
            } else if (r.type == "hook_ret_void") {
                g_Hooks[idx].kind = 3;
                replaceFn = (void*)Table32::voids[idx];
            } else {
                g_Hooks[idx].kind = 1;
                replaceFn = (void*)Table32::ptrs[idx];
            }
            if (InstallInlineHook((void*)target, replaceFn, &g_Hooks[idx].orig)) {
                g_Hooks[idx].installed = true;
                LOGI("A64Hook installed: %s @ 0x%lx", r.id.c_str(), (unsigned long)r.offset);
            } else {
                LOGE("Inline hook requires arm64-v8a (use patch hex for armeabi-v7a): %s", r.id.c_str());
            }
        } else {
            idx = it->second;
        }
        if (idx >= 0 && idx < MAX_HOOKS) {
            g_Hooks[idx].intVal.store((intptr_t)r.value, std::memory_order_relaxed);
            g_Hooks[idx].floatVal.store((float)r.value, std::memory_order_relaxed);
            g_Hooks[idx].enabled.store(r.enabled, std::memory_order_relaxed);
        }
    }
}

int GetActiveHookCount() {
    return g_NextHookIdx;
}

size_t GetActivePatchCount() {
    return g_Patches.size();
}

int FindHookSlot(const std::string& id) {
    auto it = g_HookIndexMap.find(id);
    return it == g_HookIndexMap.end() ? -1 : it->second;
}

int GetEspHookSlot() {
    return g_EspHookSlot.load(std::memory_order_relaxed);
}

void SetEspHookSlot(int slot) {
    g_EspHookSlot.store(slot, std::memory_order_relaxed);
}

void SetEspTickCallback(EspTickFn cb) {
    g_EspTickCb = cb;
}

} // namespace core
