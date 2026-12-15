#include <android/log.h>
#include <arpa/inet.h>
#include <dlfcn.h>
#include <link.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef __aarch64__
#include "And64InlineHook.hpp"
#endif

#define LOG_TAG "NativeMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

const char* CFG_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_native.cfg";
const int BRIDGE_PORT = 27052;

uintptr_t FindLibraryRange(const char* libName, uintptr_t* outEnd) {
    struct PhdrCtx {
        const char* lib;
        uintptr_t base;
        uintptr_t endMax;
    } ctx{ libName, 0, 0 };

    if (libName) {
        dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
            auto* c = (PhdrCtx*)data;
            if (info->dlpi_name && strstr(info->dlpi_name, c->lib)) {
                uintptr_t b = (uintptr_t)info->dlpi_addr;
                uintptr_t mx = b;
                for (int i = 0; i < info->dlpi_phnum; ++i) {
                    if (info->dlpi_phdr[i].p_type == PT_LOAD) {
                        uintptr_t segEnd = b + info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz;
                        if (segEnd > mx) mx = segEnd;
                    }
                }
                c->base = b;
                c->endMax = mx;
                return 1;
            }
            return 0;
        }, &ctx);
        if (ctx.base) {
            if (outEnd) *outEnd = ctx.endMax;
            return ctx.base;
        }
    }

    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    uintptr_t endMax = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, libName)) {
            unsigned long start = 0, end = 0;
            if (sscanf(line, "%lx-%lx", &start, &end) == 2) {
                if (!base) base = (uintptr_t)start;
                if ((uintptr_t)end > endMax) endMax = (uintptr_t)end;
            }
        }
    }
    fclose(fp);
    if (outEnd) *outEnd = endMax;
    return base;
}

uintptr_t FindLibraryBase(const char* libName) {
    return FindLibraryRange(libName, nullptr);
}

void* OpenLibraryNoLoad(const char* libName, char* outPath, size_t outPathSize) {
    void* h = dlopen(libName, RTLD_NOLOAD);
    if (h) return h;
    FILE* fp = fopen("/proc/self/maps", "r");
    if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
            if (strstr(line, libName)) {
                char* slash = strchr(line, '/');
                if (slash) {
                    size_t len = strcspn(slash, "\r\n");
                    if (len > 0 && len < outPathSize) {
                        memcpy(outPath, slash, len);
                        outPath[len] = '\0';
                        h = dlopen(outPath, RTLD_NOLOAD);
                        if (h) break;
                    }
                }
            }
        }
        fclose(fp);
    }
    return h ? h : RTLD_DEFAULT;
}

bool IsIl2CppReady(const char* libName) {
    uintptr_t base = FindLibraryBase(libName);
    if (!base) return false;
    if (strcmp(libName, "libil2cpp.so") != 0) return true;
    char pathBuf[512] = {0};
    void* handle = OpenLibraryNoLoad("libil2cpp.so", pathBuf, sizeof(pathBuf));
    typedef void* (*DomainGetFn)();
    DomainGetFn fn = (DomainGetFn)dlsym(handle, "il2cpp_domain_get");
    if (!fn) return false;
    return fn() != nullptr;
}

void SendBridgeLog(const std::string& msg) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return;
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(BRIDGE_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        std::string line = "LOG:" + msg + "\n";
        send(sock, line.c_str(), line.size(), 0);
    }
    close(sock);
}

bool WriteProtectedMemory(uintptr_t addr, const void* data, size_t len) {
    long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) pageSize = 4096;
    uintptr_t pageStart = addr & ~(uintptr_t)(pageSize - 1);
    uintptr_t pageEnd = (addr + len + pageSize - 1) & ~(uintptr_t)(pageSize - 1);
    size_t protLen = pageEnd - pageStart;
    if (mprotect((void*)pageStart, protLen, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return false;
    }
    memcpy((void*)addr, data, len);
    __builtin___clear_cache((char*)addr, (char*)(addr + len));
    mprotect((void*)pageStart, protLen, PROT_READ | PROT_EXEC);
    return true;
}

std::vector<uint8_t> ParseHexBytes(const std::string& hexStr) {
    std::vector<uint8_t> bytes;
    std::string clean;
    clean.reserve(hexStr.size());
    for (char c : hexStr) {
        if (std::isxdigit((unsigned char)c)) clean.push_back(c);
    }
    for (size_t i = 0; i + 1 < clean.size(); i += 2) {
        uint8_t b = (uint8_t)strtoul(clean.substr(i, 2).c_str(), nullptr, 16);
        bytes.push_back(b);
    }
    return bytes;
}

// KittyMemory-style MemoryPatch
struct KittyPatch {
    uintptr_t addr = 0;
    std::vector<uint8_t> origBytes;
    std::vector<uint8_t> patchBytes;
    bool active = false;

    bool Init(uintptr_t targetAddr, const std::string& hex) {
        patchBytes = ParseHexBytes(hex);
        if (!targetAddr || patchBytes.empty()) return false;
        addr = targetAddr;
        origBytes.resize(patchBytes.size());
        memcpy(origBytes.data(), (const void*)addr, patchBytes.size());
        return true;
    }

    void Apply(bool enable) {
        if (!addr || patchBytes.empty()) return;
        if (enable && !active) {
            if (WriteProtectedMemory(addr, patchBytes.data(), patchBytes.size())) {
                active = true;
            }
        } else if (!enable && active) {
            if (WriteProtectedMemory(addr, origBytes.data(), origBytes.size())) {
                active = false;
            }
        }
    }
};

void WriteDebugLog(const char* msg) {
    FILE* fp = fopen("/data/user/0/top.niunaijun.blackbox/files/native_debug.log", "a");
    if (fp) {
        fprintf(fp, "%s\n", msg);
        fclose(fp);
    }
    LOGI("%s", msg);
}

// Dobby/A64 dynamic hook slots (up to 32 concurrent hooks from offsets.json)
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
std::atomic<bool> g_AimAssistEnabled{false};
std::atomic<bool> g_ShowTeammate{false};
std::atomic<bool> g_AimSkipKnocked{true};
std::atomic<float> g_AimSmooth{1.0f};
std::atomic<bool> g_HasAimTarget{false};
std::atomic<float> g_BestAimYaw{0.0f};
std::atomic<float> g_BestAimPitch{0.0f};
std::atomic<long long> g_BestAimTimeMs{0};
typedef void (*CamUpdateInputFn)(void*, float);
CamUpdateInputFn g_OrigCamUpdateInput = nullptr;
std::atomic<bool> g_CamUpdateHooked{false};
void TryRunLastIsleEspOnUnityMain();
void HookCamUpdateInput(void* self, float frameTime) {
    TryRunLastIsleEspOnUnityMain();
    if (g_OrigCamUpdateInput) {
        g_OrigCamUpdateInput(self, frameTime);
    }
    if (self && g_AimAssistEnabled.load(std::memory_order_relaxed) &&
        g_HasAimTarget.load(std::memory_order_relaxed)) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - g_BestAimTimeMs.load(std::memory_order_relaxed) <= 150) {
            float curPitch = *(float*)((uintptr_t)self + 0x154);
            float curYaw = *(float*)((uintptr_t)self + 0x158);
            float targetYaw = g_BestAimYaw.load(std::memory_order_relaxed);
            float targetPitch = g_BestAimPitch.load(std::memory_order_relaxed);
            float dYaw = targetYaw - curYaw;
            while (dYaw > 180.0f) dYaw -= 360.0f;
            while (dYaw < -180.0f) dYaw += 360.0f;
            float dPitch = targetPitch - curPitch;
            float sm = g_AimSmooth.load(std::memory_order_relaxed);
            if (sm < 0.05f) sm = 0.05f;
            if (sm > 1.0f) sm = 1.0f;
            *(float*)((uintptr_t)self + 0x154) = curPitch + dPitch * sm;
            *(float*)((uintptr_t)self + 0x158) = curYaw + dYaw * sm;
        }
    }
}
typedef void (*OneStateUpdateFn)(void*, float);
OneStateUpdateFn g_OrigOneStateUpdate = nullptr;
std::atomic<bool> g_OneStateHooked{false};
void TryRunOneStateEspOnUnityMain(void* sysSelf);
void HookOneStateUpdate(void* self, float dt) {
    if (g_OrigOneStateUpdate) {
        g_OrigOneStateUpdate(self, dt);
    }
    TryRunOneStateEspOnUnityMain(self);
}
// --- Westland Survival Player-Only & Multiplier Hooks ---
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

static bool IsWestlandPlayerModel(void* ptr) {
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

uintptr_t ResolveIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec);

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
    if (N == g_EspHookSlot.load(std::memory_order_relaxed)) {
        TryRunLastIsleEspOnUnityMain();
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

struct CfgRule {
    std::string id;
    std::string label;
    std::string type;
    std::string lib;
    std::string offsetStr;
    uintptr_t offset = 0;
    std::string hex;
    double value = 0.0;
    bool enabled = false;
};

std::vector<CfgRule> ReadConfigFile() {
    std::vector<CfgRule> rules;
    std::ifstream ifs(CFG_PATH);
    if (!ifs.is_open()) return rules;
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty()) continue;
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string tok;
        while (std::getline(ss, tok, '\t')) cols.push_back(tok);
        if (cols.size() < 8) continue;
        CfgRule r;
        r.id = cols[0];
        r.label = cols[1];
        r.type = cols[2];
        r.lib = cols[3].empty() ? "libil2cpp.so" : cols[3];
        r.offsetStr = cols[4];
        if (r.offsetStr.rfind("sym:", 0) != 0) {
            r.offset = (uintptr_t)strtoull(r.offsetStr.c_str(), nullptr, 0);
        }
        r.hex = cols[5];
        r.value = strtod(cols[6].c_str(), nullptr);
        r.enabled = (cols[7] == "1" || cols[7] == "true");
        rules.push_back(r);
    }
    return rules;
}

std::unordered_map<std::string, KittyPatch> g_Patches;
std::unordered_map<std::string, int> g_HookIndexMap;
int g_NextHookIdx = 0;

void ApplyRules(const std::vector<CfgRule>& rules) {
    char pbuf[512] = {0};
    void* il2cppH = OpenLibraryNoLoad("libil2cpp.so", pbuf, sizeof(pbuf));
    for (const auto& r : rules) {
        if (!r.enabled && g_Patches.find(r.id) == g_Patches.end() && g_HookIndexMap.find(r.id) == g_HookIndexMap.end()) {
            continue;
        }
        uintptr_t endAddr = 0;
        uintptr_t base = FindLibraryRange(r.lib.c_str(), &endAddr);
        if (!base) continue;

        uintptr_t target = 0;
        if (r.offsetStr.rfind("sym:", 0) == 0) {
            target = ResolveIl2CppMethodBySym(base, il2cppH, r.offsetStr.substr(4));
        } else if (r.offset != 0) {
            target = base + r.offset;
        }
        if (!target || target < base || (endAddr && target >= endAddr)) {
            char warn[160];
            snprintf(warn, sizeof(warn), "Skip invalid target %s (%s)", r.id.c_str(), r.offsetStr.c_str());
            WriteDebugLog(warn);
            continue;
        }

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
        } else if (r.type == "hook_ret_bool" || r.type == "hook_ret_int" ||
                   r.type == "hook_ret_float" || r.type == "hook_ret_void") {
            int idx = -1;
            auto it = g_HookIndexMap.find(r.id);
            if (it == g_HookIndexMap.end()) {
                if (g_NextHookIdx >= MAX_HOOKS) continue;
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
#ifdef __aarch64__
                A64HookFunction((void*)target, replaceFn, &g_Hooks[idx].orig);
                g_Hooks[idx].installed = true;
                LOGI("A64Hook installed: %s @ 0x%lx", r.id.c_str(), (unsigned long)r.offset);
#else
                LOGE("Inline hook requires arm64-v8a (use patch hex for armeabi-v7a): %s", r.id.c_str());
#endif
            } else {
                idx = it->second;
            }
            if (idx >= 0 && idx < MAX_HOOKS) {
                g_Hooks[idx].intVal.store((intptr_t)r.value, std::memory_order_relaxed);
                g_Hooks[idx].floatVal.store((float)r.value, std::memory_order_relaxed);
                g_Hooks[idx].enabled.store(r.enabled, std::memory_order_relaxed);
            }
        } else if (r.type == "esp_lastisle") {
            if (!g_CamUpdateHooked.load(std::memory_order_relaxed)) {
#ifdef __aarch64__
                uintptr_t camUpdateAddr = base + 0x1EBC254;
                if (!endAddr || camUpdateAddr < endAddr) {
                    A64HookFunction((void*)camUpdateAddr, (void*)HookCamUpdateInput, (void**)&g_OrigCamUpdateInput);
                    g_CamUpdateHooked.store(true, std::memory_order_relaxed);
                    g_EspHookSlot.store(100, std::memory_order_relaxed);
                    LOGI("A64Hook installed: esp_lastisle CameraController.UpdateInput @ 0x1EBC254");
                }
#endif
            }
        } else if (r.type == "westland_godmode") {
            static bool hooked = false;
            g_WlGodmode.store(r.enabled, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlImmortal, (void**)&g_OrigWlImmortal);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_damage") {
            static bool hooked = false;
            g_WlDamageEn.store(r.enabled, std::memory_order_relaxed);
            g_WlDamageMult.store((float)r.value, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlCalcDmg, (void**)&g_OrigWlCalcDmg);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_crit") {
            static bool hooked = false;
            g_WlCritEn.store(r.enabled, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlCheckCrit, (void**)&g_OrigWlCheckCrit);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_instakill") {
            static bool hooked = false;
            g_WlInstaKillEn.store(r.enabled, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlInstaKill, (void**)&g_OrigWlInstaKill);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_fast_gather") {
            static bool hooked = false;
            g_WlFastGatherEn.store(r.enabled, std::memory_order_relaxed);
            g_WlFastGatherMult.store((float)r.value, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlGatherUpdate, (void**)&g_OrigWlGatherUpdate);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_fast_loot") {
            static bool hooked = false;
            g_WlFastLootEn.store(r.enabled, std::memory_order_relaxed);
            g_WlFastLootMult.store((float)r.value, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)(base + 0x3FAE0FC), (void*)HookWlLootUpdate<0>, (void**)&g_OrigWlLootUpdate[0]);
                A64HookFunction((void*)(base + 0x3FB0540), (void*)HookWlLootUpdate<1>, (void**)&g_OrigWlLootUpdate[1]);
                A64HookFunction((void*)(base + 0x3FAFF6C), (void*)HookWlLootUpdate<2>, (void**)&g_OrigWlLootUpdate[2]);
                hooked = true;
            }
#endif
        } else if (r.type == "westland_loot_mult") {
            static bool hooked = false;
            g_WlLootMultEn.store(r.enabled, std::memory_order_relaxed);
            g_WlLootMultVal.store((float)r.value, std::memory_order_relaxed);
#ifdef __aarch64__
            if (!hooked && r.enabled) {
                A64HookFunction((void*)target, (void*)HookWlEvalCount, (void**)&g_OrigWlEvalCount);
                hooked = true;
            }
#endif
        } else if (r.type == "esp_onestate") {
            if (!g_OneStateHooked.load(std::memory_order_relaxed)) {
#ifdef __aarch64__
                uintptr_t hookAddr = base + 0x3A95900;
                if (!endAddr || hookAddr < endAddr) {
                    A64HookFunction((void*)hookAddr, (void*)HookOneStateUpdate, (void**)&g_OrigOneStateUpdate);
                    g_OneStateHooked.store(true, std::memory_order_relaxed);
                    g_EspHookSlot.store(101, std::memory_order_relaxed);
                    LOGI("A64Hook installed: esp_onestate @ 0x3A95900");
                }
#endif
            }
        }
    }
}

// --- Native ESP Engine (Last Island of Survival) ---
struct Vec3 { float x, y, z; };

std::atomic<bool> g_EspEnabled{false};
std::atomic<float> g_FovRadius{0.0f};
int g_BridgeSock = -1;

void EnsureBridgeConnected() {
    if (g_BridgeSock >= 0) return;
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return;
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(BRIDGE_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        g_BridgeSock = sock;
        const char* hello = "LOG:[NativeMod] ESP + Kitty + A64Hook aktif!\n";
        send(g_BridgeSock, hello, strlen(hello), MSG_NOSIGNAL);
    } else {
        close(sock);
    }
}

void BridgeSendLine(const std::string& line) {
    EnsureBridgeConnected();
    if (g_BridgeSock < 0) return;
    std::string out = line + "\n";
    ssize_t n = send(g_BridgeSock, out.c_str(), out.size(), MSG_NOSIGNAL);
    if (n <= 0) {
        close(g_BridgeSock);
        g_BridgeSock = -1;
    }
}

void* ResolveElfExportFromPhdr(uintptr_t base, const ElfW(Phdr)* phdr, int phnum, const char* name) {
    if (!base || !phdr || !name) return nullptr;
    const ElfW(Dyn)* dyn = nullptr;
    for (int i = 0; i < phnum; ++i) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            uintptr_t v = phdr[i].p_vaddr;
            dyn = (const ElfW(Dyn)*)((v >= base) ? v : (base + v));
            break;
        }
    }
    if (!dyn) return nullptr;
    auto fixPtr = [base](uintptr_t val) -> uintptr_t {
        if (!val) return 0;
        return (val >= base) ? val : (base + val);
    };
    const ElfW(Sym)* symtab = nullptr;
    const char* strtab = nullptr;
    const uint32_t* hash = nullptr;
    const uint32_t* gnuHash = nullptr;
    for (const ElfW(Dyn)* d = dyn; d->d_tag != DT_NULL; ++d) {
        if (d->d_tag == DT_SYMTAB) symtab = (const ElfW(Sym)*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_STRTAB) strtab = (const char*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_HASH) hash = (const uint32_t*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_GNU_HASH) gnuHash = (const uint32_t*)fixPtr(d->d_un.d_ptr);
    }
    if (!symtab || !strtab) return nullptr;
    if (hash) {
        uint32_t nchain = hash[1];
        for (uint32_t i = 0; i < nchain; ++i) {
            if (symtab[i].st_value && strcmp(strtab + symtab[i].st_name, name) == 0) {
                return (void*)(base + symtab[i].st_value);
            }
        }
    } else if (gnuHash) {
        uint32_t nbuckets = gnuHash[0];
        uint32_t symoffset = gnuHash[1];
        uint32_t bloomSize = gnuHash[2];
        const uintptr_t* bloom = (const uintptr_t*)(gnuHash + 4);
        const uint32_t* buckets = (const uint32_t*)(bloom + bloomSize);
        const uint32_t* chain = buckets + nbuckets;
        uint32_t h = 5381;
        for (const unsigned char* s = (const unsigned char*)name; *s; ++s) {
            h = (h << 5) + h + *s;
        }
        uint32_t idx = buckets[h % nbuckets];
        if (idx >= symoffset) {
            for (;;) {
                const uint32_t ch = chain[idx - symoffset];
                if (((h ^ ch) >> 1) == 0) {
                    if (symtab[idx].st_value && strcmp(strtab + symtab[idx].st_name, name) == 0) {
                        return (void*)(base + symtab[idx].st_value);
                    }
                }
                if (ch & 1) break;
                idx++;
            }
        }
    }
    return nullptr;
}

void* ResolveElfExport(uintptr_t base, const char* name) {
    struct PhdrSearch {
        const char* targetLib;
        const char* symName;
        void* result;
    } ctx{ "libil2cpp.so", name, nullptr };

    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* c = (PhdrSearch*)data;
        if (info->dlpi_name && strstr(info->dlpi_name, c->targetLib)) {
            void* r = ResolveElfExportFromPhdr(info->dlpi_addr, info->dlpi_phdr, info->dlpi_phnum, c->symName);
            if (r) {
                c->result = r;
                return 1;
            }
        }
        return 0;
    }, &ctx);
    if (ctx.result) return ctx.result;

    if (!base || !name) return nullptr;
    const ElfW(Ehdr)* ehdr = (const ElfW(Ehdr)*)base;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return nullptr;
    const ElfW(Phdr)* phdr = (const ElfW(Phdr)*)(base + ehdr->e_phoff);
    return ResolveElfExportFromPhdr(base, phdr, ehdr->e_phnum, name);
}

void* ResolveIl2CppExport(uintptr_t base, void* handle, const char* name) {
    void* p = dlsym(handle, name);
    if (p) return p;
    return ResolveElfExport(base, name);
}

void* FindCSharpSystemTypeNs(uintptr_t base, void* il2cppHandle, const char* ns, const char* className) {
    typedef void* (*DomainGetFn)();
    typedef void* (*ThreadAttachFn)(void*);
    typedef void** (*DomainGetAsmsFn)(void*, size_t*);
    typedef void* (*AsmGetImgFn)(void*);
    typedef const char* (*ImgGetNameFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*ClassGetTypeFn)(void*);
    typedef void* (*TypeGetObjFn)(void*);

    static bool attached = false;
    static void* csharpImg = nullptr;
    auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
    auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_thread_attach");
    auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get_assemblies");
    auto asmImg = (AsmGetImgFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_assembly_get_image");
    auto imgName = (ImgGetNameFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_image_get_name");
    auto classFromName = (ClassFromNameFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_class_from_name");
    auto classGetType = (ClassGetTypeFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_class_get_type");
    auto typeGetObj = (TypeGetObjFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_type_get_object");
    if (!domainGet || !threadAttach || !domainAsms || !asmImg || !imgName || !classFromName || !classGetType || !typeGetObj) {
        return nullptr;
    }
    void* dom = domainGet();
    if (!dom) return nullptr;
    if (!attached) {
        threadAttach(dom);
        attached = true;
    }
    if (!csharpImg) {
        size_t cnt = 0;
        void** asms = domainAsms(dom, &cnt);
        for (size_t i = 0; i < cnt; ++i) {
            void* img = asmImg(asms[i]);
            const char* nm = img ? imgName(img) : nullptr;
            if (nm && strstr(nm, "Assembly-CSharp.dll")) {
                csharpImg = img;
                break;
            }
        }
    }
    if (!csharpImg) return nullptr;
    void* klass = classFromName(csharpImg, ns ? ns : "", className);
    if (!klass) return nullptr;
    void* type = classGetType(klass);
    if (!type) return nullptr;
    return typeGetObj(type);
}

void* FindCSharpSystemType(uintptr_t base, void* il2cppHandle, const char* className) {
    return FindCSharpSystemTypeNs(base, il2cppHandle, "", className);
}

uintptr_t ResolveIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec) {
    size_t sep = symSpec.find("::");
    if (sep == std::string::npos) return 0;
    std::string fullCls = symSpec.substr(0, sep);
    std::string methodName = symSpec.substr(sep + 2);
    std::string ns, cls;
    size_t dot = fullCls.rfind('.');
    if (dot != std::string::npos) {
        ns = fullCls.substr(0, dot);
        cls = fullCls.substr(dot + 1);
    } else {
        cls = fullCls;
    }

    typedef void* (*DomainGetFn)();
    typedef void* (*ThreadAttachFn)(void*);
    typedef void** (*DomainGetAsmsFn)(void*, size_t*);
    typedef void* (*AsmGetImgFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*GetMethodsFn)(void*, void**);
    typedef const char* (*MethodGetNameFn)(void*);

    auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get");
    auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, handle, "il2cpp_thread_attach");
    auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get_assemblies");
    auto asmImg = (AsmGetImgFn)ResolveIl2CppExport(base, handle, "il2cpp_assembly_get_image");
    auto classFromName = (ClassFromNameFn)ResolveIl2CppExport(base, handle, "il2cpp_class_from_name");
    auto getMethods = (GetMethodsFn)ResolveIl2CppExport(base, handle, "il2cpp_class_get_methods");
    auto methodGetName = (MethodGetNameFn)ResolveIl2CppExport(base, handle, "il2cpp_method_get_name");
    if (!domainGet || !domainAsms || !asmImg || !classFromName || !getMethods || !methodGetName) {
        return 0;
    }
    void* dom = domainGet();
    if (!dom) return 0;
    if (threadAttach) threadAttach(dom);

    size_t cnt = 0;
    void** asms = domainAsms(dom, &cnt);
    for (size_t i = 0; i < cnt; ++i) {
        void* img = asmImg(asms[i]);
        if (!img) continue;
        void* klass = classFromName(img, ns.c_str(), cls.c_str());
        if (!klass) continue;
        void* iter = nullptr;
        void* m = nullptr;
        while ((m = getMethods(klass, &iter)) != nullptr) {
            const char* mn = methodGetName(m);
            if (mn && methodName == mn) {
                uintptr_t fnPtr = *(uintptr_t*)m;
                if (fnPtr) return fnPtr;
            }
        }
    }
    return 0;
}

void QueueBridgeLines(const std::vector<std::string>& lines);

void LastIsleEspTick(uintptr_t base, void* il2cppHandle, void* cam) {
    static void* typePlayer = nullptr;
    static void* typeMonster = nullptr;
    static void* typeCollect = nullptr;
    static int tickCount = 0;
    if (!typePlayer) typePlayer = FindCSharpSystemType(base, il2cppHandle, "ClientPlayerCtrl");
    if (!typeMonster) typeMonster = FindCSharpSystemType(base, il2cppHandle, "Monster");
    if (!typeCollect) typeCollect = FindCSharpSystemType(base, il2cppHandle, "CollectObject");

    typedef void (*W2SFn)(void*, const Vec3*, int, Vec3*);
    typedef int (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosFn)(void*, Vec3*);
    typedef void* (*FindObjsFn)(void*);
    typedef int (*IsFn)(void*);

    auto w2s = (W2SFn)(base + 0x3CC7FF0);
    auto getCamW = (GetIntCamFn)(base + 0x3CC74EC);
    auto getCamH = (GetIntCamFn)(base + 0x3CC7528);
    auto getTr = (GetTrFn)(base + 0x3D140A4);
    auto getPos = (GetPosFn)(base + 0x3D23AD8);
    auto findObjs = (FindObjsFn)(base + 0x3D1CD3C);
    auto isLocalPlayer = (IsFn)(base + 0x334048C);
    auto playerIsAlive = (IsFn)(base + 0x2CD1844);
    auto monsterIsAlive = (IsFn)(base + 0x296A5D8);
    auto collectIsAlive = (IsFn)(base + 0x2940760);

    int cw = cam ? getCamW(cam) : 0;
    int ch = cam ? getCamH(cam) : 0;
    if (!cam || cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    Vec3 camPos{0, 0, 0};
    if (camTr) getPos(camTr, &camPos);

    std::string json = "[";
    int pCount = 0, mCount = 0, cCount = 0;
    bool hasLocalPlayer = false;
    bool first = true;

    bool aimOn = g_AimAssistEnabled.load(std::memory_order_relaxed);
    float fovNorm = g_FovRadius.load(std::memory_order_relaxed);
    float fovPx = (fovNorm > 0.0f ? fovNorm : 0.25f) * (float)ch;
    float bestWorldDist = 999999.0f;
    bool bestIsPlayer = false;
    bool foundAim = false;
    float bestAimYaw = 0.0f, bestAimPitch = 0.0f;

    auto considerAim = [&](const Vec3& pos, float aimHeight, const Vec3& spFoot, bool isPlayer) {
        if (!aimOn || spFoot.z <= 0.1f) return;
        float scrX = spFoot.x;
        float scrY = (float)ch - spFoot.y;
        float sdx = scrX - (float)cw * 0.5f;
        float sdy = scrY - (float)ch * 0.5f;
        if (sqrtf(sdx * sdx + sdy * sdy) > fovPx) return;
        if (bestIsPlayer && !isPlayer) return;

        float dx = pos.x - camPos.x;
        float dy = (pos.y + aimHeight) - camPos.y;
        float dz = pos.z - camPos.z;
        float wDist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (wDist > 200.0f) return;

        if ((!bestIsPlayer && isPlayer) || wDist < bestWorldDist) {
            float hDist = sqrtf(dx * dx + dz * dz);
            if (hDist > 0.01f) {
                bestWorldDist = wDist;
                if (isPlayer) bestIsPlayer = true;
                bestAimYaw = atan2f(dx, dz) * 57.2957795f;
                bestAimPitch = -atan2f(dy, hDist) * 57.2957795f;
                foundAim = true;
            }
        }
    };

    auto appendBox = [&](const Vec3& pos, float heightWorld, const char* label, const char* color, bool checkAim, bool isPlayer) {
        Vec3 spFoot{}, spHead{};
        Vec3 headPos{pos.x, pos.y + heightWorld, pos.z};
        w2s(cam, &pos, 2, &spFoot);
        w2s(cam, &headPos, 2, &spHead);
        if (spFoot.z <= 0.1f || spHead.z <= 0.1f) return;

        if (checkAim) {
            considerAim(pos, isPlayer ? 1.45f : 1.25f, spFoot, isPlayer);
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
        int dist = (int)sqrtf(dx*dx + dy*dy + dz*dz);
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
                Vec3 pos{};
                getPos(tr, &pos);
                appendBox(pos, 1.75f, "Player", "#EF4444", true, true);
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
                Vec3 pos{};
                getPos(tr, &pos);
                appendBox(pos, 1.7f, "Monster", "#F59E0B", true, false);
                mCount++;
            }
        }
    }

    static std::vector<Vec3> cachedCollects;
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
                    Vec3 pos{};
                    getPos(tr, &pos);
                    cachedCollects.push_back(pos);
                }
            }
        }
        for (const auto& pos : cachedCollects) {
            appendBox(pos, 1.0f, "Gather", "#10B981", false, false);
            cCount++;
        }
    } else if (!hasLocalPlayer) {
        cachedCollects.clear();
    }

    if (foundAim) {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        g_BestAimYaw.store(bestAimYaw, std::memory_order_relaxed);
        g_BestAimPitch.store(bestAimPitch, std::memory_order_relaxed);
        g_BestAimTimeMs.store(nowMs, std::memory_order_relaxed);
        g_HasAimTarget.store(true, std::memory_order_relaxed);
    } else {
        g_HasAimTarget.store(false, std::memory_order_relaxed);
    }

    json += "]";
    tickCount++;

    std::vector<std::string> batch;
    static float lastSentFov = -1.0f;
    if (fabsf(fovNorm - lastSentFov) > 0.001f || (tickCount % 30 == 0)) {
        lastSentFov = fovNorm;
        char fovBuf[64];
        snprintf(fovBuf, sizeof(fovBuf), "FOV:%.3f", fovNorm);
        batch.emplace_back(fovBuf);
    }
    char hudBuf[160];
    snprintf(hudBuf, sizeof(hudBuf), "HUD:Hooks=%d | P:%d M:%d G:%d | Aim:%s",
             g_NextHookIdx, pCount, mCount, cCount, aimOn ? "ON" : "OFF");
    batch.emplace_back(hudBuf);
    if (g_EspEnabled.load(std::memory_order_relaxed)) {
        batch.emplace_back("ESP:" + json);
    } else {
        batch.emplace_back("ESP:[]");
    }
    QueueBridgeLines(batch);
}

static bool SafeReadBytes(const void* src, void* dst, size_t len) {
    if (!src || !dst || len == 0) return false;
    uintptr_t v = (uintptr_t)src;
    if (v < 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
    static int fds[2] = {-1, -1};
    if (fds[0] < 0) {
        if (pipe(fds) != 0) return false;
    }
    ssize_t w = write(fds[1], src, len);
    if (w != (ssize_t)len) {
        if (w > 0) {
            uint8_t drain[64];
            while (w > 0) {
                ssize_t r = read(fds[0], drain, (size_t)w > sizeof(drain) ? sizeof(drain) : (size_t)w);
                if (r <= 0) break;
                w -= r;
            }
        }
        return false;
    }
    ssize_t r = read(fds[0], dst, len);
    return r == (ssize_t)len;
}

template <typename T>
static bool SafeRead(uintptr_t addr, T& out) {
    return SafeReadBytes((const void*)addr, &out, sizeof(T));
}

void FfmaxEspTick(uintptr_t base, void* il2cppHandle) {
    if (!base) return;
    static bool threadAttached = false;
    if (!threadAttached) {
        typedef void* (*DomainGetFn)();
        typedef void* (*ThreadAttachFn)(void*);
        auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
        auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_thread_attach");
        if (domainGet && threadAttach) {
            void* dom = domainGet();
            if (dom) {
                threadAttach(dom);
                threadAttached = true;
            }
        }
    }
    if (!threadAttached) {
        static int attachWarnTick = 0;
        if ((attachWarnTick++ % 50) == 0) {
            BridgeSendLine("HUD:FFMax | Menunggu attach IL2CPP...\nESP:[]");
        }
        return;
    }

    static int versionState = 0; // 0=unchecked, 1=ok, -1=mismatch
    static uintptr_t realBase = 0;
    static uintptr_t symGetMainCam = 0;
    static uintptr_t symW2S = 0;
    static uintptr_t symGetCamW = 0;
    static uintptr_t symGetCamH = 0;
    static uintptr_t symGetTr = 0;
    static uintptr_t symGetPos = 0;
    static uintptr_t symLookRot = 0;
    if (versionState == 0) {
        static long long lastCheckMs = 0;
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - lastCheckMs < 1000) {
            return;
        }
        lastCheckMs = nowMs;

        typedef void* (*DomainGetFn)();
        typedef void** (*DomainGetAsmsFn)(void*, size_t*);
        auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
        auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get_assemblies");
        size_t asmCount = 0;
        if (domainGet && domainAsms) {
            void* dom = domainGet();
            if (dom) domainAsms(dom, &asmCount);
        }
        if (asmCount < 15) {
            BridgeSendLine("HUD:FFMax | Menunggu IL2CPP...\nESP:[]");
            return;
        }

        symGetMainCam = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_main");
        if (!symGetMainCam) {
            BridgeSendLine("HUD:FFMax | Menunggu IL2CPP (cam=0)...\nESP:[]");
            return;
        }
        symW2S = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::WorldToScreenPoint_Injected");
        symGetCamW = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_pixelWidth");
        symGetCamH = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_pixelHeight");
        symGetTr = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Component::get_transform");
        symGetPos = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Transform::get_position_Injected");
        symLookRot = ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Quaternion::LookRotation_Injected");

        uintptr_t candidateBase = symGetMainCam - 0xA0C9ACC;
        uint8_t elfMagic[4] = {0};
        if (SafeReadBytes((const void*)candidateBase, elfMagic, 4) && memcmp(elfMagic, ELFMAG, SELFMAG) == 0) {
            realBase = candidateBase;
            versionState = 1;
            BridgeSendLine("HUD:FFMax | IL2CPP Siap! Menunggu Match...\nESP:[]");
        } else {
            uintptr_t expectedCam = base + 0xA0C9ACC;
            uintptr_t diff = symGetMainCam > expectedCam ? (symGetMainCam - expectedCam) : (expectedCam - symGetMainCam);
            if (diff > 0x1000) {
                versionState = -1;
                char msg[160];
                snprintf(msg, sizeof(msg), "HUD:FFMax | Versi game != 2.133.1 (cam=0x%lx)\nFOV:0\nESP:[]",
                         (unsigned long)(symGetMainCam - base));
                WriteDebugLog(msg);
                BridgeSendLine(msg);
                return;
            }
            realBase = base;
            versionState = 1;
            BridgeSendLine("HUD:FFMax | IL2CPP Siap! Menunggu Match...\nESP:[]");
        }
    } else if (versionState < 0) {
        static int warnTick = 0;
        if ((warnTick++ % 50) == 0) {
            BridgeSendLine("HUD:FFMax | Versi game bukan 2.133.1 (butuh update offset)\nFOV:0\nESP:[]");
        }
        return;
    }

    uintptr_t ffBase = realBase ? realBase : base;
    struct Quat { float x, y, z, w; };
    typedef void* (*GetPtrFn)();
    typedef void* (*GetPtr1Fn)(void*);
    typedef void (*W2SFn)(void*, const Vec3*, int, Vec3*);
    typedef int (*GetInt1Fn)(void*);
    typedef int (*GetInt2Fn)(void*, int);
    typedef void (*GetPosFn)(void*, Vec3*);
    typedef void (*LookRotFn)(const Vec3*, const Vec3*, Quat*);

    auto currentMatchFn = (GetPtrFn)(ffBase + 0x75EBD88);
    auto getMainCam = (GetPtrFn)(symGetMainCam ? symGetMainCam : (ffBase + 0xA0C9ACC));
    auto w2s = (W2SFn)(symW2S ? symW2S : (ffBase + 0xA0C9490));
    auto getCamW = (GetInt1Fn)(symGetCamW ? symGetCamW : (ffBase + 0xA0C8F54));
    auto getCamH = (GetInt1Fn)(symGetCamH ? symGetCamH : (ffBase + 0xA0C8F90));
    auto getTr = (GetPtr1Fn)(symGetTr ? symGetTr : (ffBase + 0xA1116F8));
    auto getPos = (GetPosFn)(symGetPos ? symGetPos : (ffBase + 0xA11FC4C));
    auto lookRotation = (LookRotFn)(symLookRot ? symLookRot : (ffBase + 0xA107704));
    auto isLocalPlayer = (GetInt1Fn)(ffBase + 0x6FE2244);
    auto isLocalTeammate = (GetInt2Fn)(ffBase + 0x7032608);
    auto getCurHp = (GetInt1Fn)(ffBase + 0x707E2E4);
    auto getMaxHp = (GetInt1Fn)(ffBase + 0x6FF81B8);
    auto getHeadTf = (GetPtr1Fn)(ffBase + 0x7099FBC);

    auto validObj = [](void* p) -> bool {
        uintptr_t v = (uintptr_t)p;
        if (v <= 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
        uintptr_t klass = 0;
        return SafeRead(v, klass) && klass > 0x10000ULL && klass < 0x0000FFFFFFFFFFFFULL;
    };

    void* cam = getMainCam();
    if (!validObj(cam)) {
        BridgeSendLine("HUD:FFMax | Lobby...\nFOV:0\nESP:[]");
        return;
    }
    void* match = currentMatchFn();
    if (!validObj(match)) {
        BridgeSendLine("HUD:FFMax | Lobby...\nFOV:0\nESP:[]");
        return;
    }
    int cw = getCamW(cam);
    int ch = getCamH(cam);
    if (cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    Vec3 camPos{0, 0, 0};
    bool hasCamPos = false;
    if (validObj(camTr)) {
        getPos(camTr, &camPos);
        hasCamPos = true;
    }

    void* localPlayer = nullptr;
    SafeRead((uintptr_t)match + 0xD8, localPlayer);
    Vec3 localPos{0, 0, 0};
    bool hasLocalPos = false;
    if (validObj(localPlayer)) {
        void* lTr = getTr(localPlayer);
        if (validObj(lTr)) {
            getPos(lTr, &localPos);
            hasLocalPos = true;
        }
    }

    std::vector<void*> players;
    auto readPlayerList = [&](uintptr_t listOff) {
        void* listPtr = nullptr;
        if (!SafeRead((uintptr_t)match + listOff, listPtr) || !validObj(listPtr)) return;
        void* items = nullptr;
        int32_t size = 0;
        if (!SafeRead((uintptr_t)listPtr + 0x10, items) || !validObj(items)) return;
        if (!SafeRead((uintptr_t)listPtr + 0x18, size) || size <= 0) return;
        if (size > 64) size = 64;
        for (int32_t i = 0; i < size; ++i) {
            void* obj = nullptr;
            if (SafeRead((uintptr_t)items + 0x20 + (size_t)i * sizeof(void*), obj) && validObj(obj)) {
                players.push_back(obj);
            }
        }
    };
    readPlayerList(0x158);
    if (players.empty()) readPlayerList(0x160);

    if (!hasLocalPos) {
        for (void* p : players) {
            if (isLocalPlayer(p) != 0) {
                localPlayer = p;
                void* lTr = getTr(p);
                if (validObj(lTr)) {
                    getPos(lTr, &localPos);
                    hasLocalPos = true;
                }
                break;
            }
        }
    }

    bool espOn = g_EspEnabled.load(std::memory_order_relaxed);
    bool showMate = g_ShowTeammate.load(std::memory_order_relaxed);
    bool aimOn = g_AimAssistEnabled.load(std::memory_order_relaxed);
    bool skipKnocked = g_AimSkipKnocked.load(std::memory_order_relaxed);
    float fovNorm = g_FovRadius.load(std::memory_order_relaxed);
    float fovPx = (fovNorm > 0.0f ? fovNorm : 0.22f) * (float)ch;

    float bestWorldDist = 999999.0f;
    bool hasBestAim = false;
    Vec3 bestAimPos{0, 0, 0};

    std::string json = "[";
    bool first = true;
    int enemyCount = 0;

    for (void* p : players) {
        if (!validObj(p)) continue;
        if (isLocalPlayer(p) != 0) continue;
        int hp = getCurHp(p);
        if (hp <= 0) continue;

        uint8_t k1 = 0, k2 = 0, k3 = 0;
        SafeRead((uintptr_t)p + 0x1270, k1);
        SafeRead((uintptr_t)p + 0x1271, k2);
        SafeRead((uintptr_t)p + 0xB0, k3);
        bool knocked = (k1 != 0) || (k2 != 0) || (k3 != 0);
        bool isMate = isLocalTeammate(p, 0) != 0;
        if (isMate && !showMate) continue;

        void* tr = getTr(p);
        if (!validObj(tr)) continue;
        Vec3 pos{};
        getPos(tr, &pos);

        float dist = -1.0f;
        if (hasLocalPos) {
            float dx = pos.x - localPos.x;
            float dy = pos.y - localPos.y;
            float dz = pos.z - localPos.z;
            dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }

        Vec3 headWorld{pos.x, pos.y + 1.55f, pos.z};
        void* headTf = getHeadTf(p);
        if (validObj(headTf)) {
            getPos(headTf, &headWorld);
        }

        if (!isMate && !(skipKnocked && knocked) && aimOn && hasCamPos && (dist < 0.0f || dist <= 200.0f)) {
            Vec3 aimWorld{headWorld.x, headWorld.y - 0.25f, headWorld.z};
            Vec3 aimScr{};
            w2s(cam, &aimWorld, 2, &aimScr);
            if (aimScr.z > 0.1f) {
                float sx = aimScr.x;
                float sy = (float)ch - aimScr.y;
                float sd = sqrtf((sx - (float)cw * 0.5f) * (sx - (float)cw * 0.5f) +
                                 (sy - (float)ch * 0.5f) * (sy - (float)ch * 0.5f));
                if (sd <= fovPx) {
                    float wDist = dist >= 0.0f ? dist : 9999.0f;
                    if (wDist < bestWorldDist) {
                        bestWorldDist = wDist;
                        bestAimPos = aimWorld;
                        hasBestAim = true;
                    }
                }
            }
        }

        if (!espOn || (dist >= 0.0f && dist > 350.0f)) continue;
        if (!isMate) enemyCount++;

        Vec3 feet{}, head{};
        Vec3 headTop{headWorld.x, headWorld.y + 0.20f, headWorld.z};
        w2s(cam, &pos, 2, &feet);
        w2s(cam, &headTop, 2, &head);
        if (feet.z <= 0.1f || head.z <= 0.1f) continue;

        float fy = (float)ch - feet.y;
        float hy = (float)ch - head.y;
        float boxH = fabsf(fy - hy);
        if (boxH < 22.0f) boxH = 22.0f;
        float boxW = boxH * 0.52f;
        float cx = (feet.x + head.x) * 0.5f / (float)cw;
        float cy = (fy + hy) * 0.5f / (float)ch;
        float nw = boxW / (float)cw;
        float nh = boxH / (float)ch;

        int maxHp = getMaxHp(p);
        const char* tag = isMate ? "Team" : (knocked ? "Knock" : "Enemy");
        const char* col = isMate ? "#22C55E" : (knocked ? "#FACC15" : "#EF4444");
        char item[256];
        if (maxHp > 0 && dist >= 0.0f) {
            snprintf(item, sizeof(item),
                     "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s %d/%d [%dm]\",\"color\":\"%s\"}",
                     first ? "" : ",", cx, cy, nw, nh, tag, hp, maxHp, (int)dist, col);
        } else {
            snprintf(item, sizeof(item),
                     "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s [%dm]\",\"color\":\"%s\"}",
                     first ? "" : ",", cx, cy, nw, nh, tag, dist >= 0.0f ? (int)dist : 0, col);
        }
        json += item;
        first = false;
    }

    if (aimOn && hasBestAim && validObj(localPlayer) && hasCamPos) {
        float dx = bestAimPos.x - camPos.x;
        float dy = bestAimPos.y - camPos.y;
        float dz = bestAimPos.z - camPos.z;
        float len = sqrtf(dx * dx + dy * dy + dz * dz);
        if (len > 0.1f) {
            Vec3 fwd{dx / len, dy / len, dz / len};
            Vec3 up{0.0f, 1.0f, 0.0f};
            Quat tq{};
            lookRotation(&fwd, &up, &tq);
            Quat curQ{};
            if (SafeRead((uintptr_t)localPlayer + 0x1AA4, curQ)) {
                float qcx = curQ.x, qcy = curQ.y, qcz = curQ.z, qcw = curQ.w;
                float dot = qcx * tq.x + qcy * tq.y + qcz * tq.z + qcw * tq.w;
                float sign = dot < 0.0f ? -1.0f : 1.0f;
                float sm = g_AimSmooth.load(std::memory_order_relaxed);
                if (sm < 0.05f) sm = 0.05f;
                if (sm > 1.0f) sm = 1.0f;
                float rx = qcx + (tq.x * sign - qcx) * sm;
                float ry = qcy + (tq.y * sign - qcy) * sm;
                float rz = qcz + (tq.z * sign - qcz) * sm;
                float rw = qcw + (tq.w * sign - qcw) * sm;
                float qLen = sqrtf(rx * rx + ry * ry + rz * rz + rw * rw);
                if (qLen > 0.0001f) {
                    float* qPtr = (float*)((uintptr_t)localPlayer + 0x1AA4);
                    qPtr[0] = rx / qLen;
                    qPtr[1] = ry / qLen;
                    qPtr[2] = rz / qLen;
                    qPtr[3] = rw / qLen;
                }
            }
        }
    }

    json += "]";
    static int ffTick = 0;
    static float lastFov = -1.0f;
    ffTick++;
    std::string pkt;
    float sendFov = aimOn ? fovNorm : 0.0f;
    if (fabsf(sendFov - lastFov) > 0.001f || (ffTick % 30 == 0)) {
        lastFov = sendFov;
        char fbuf[48];
        snprintf(fbuf, sizeof(fbuf), "FOV:%.3f\n", sendFov);
        pkt += fbuf;
    }
    char hbuf[128];
    snprintf(hbuf, sizeof(hbuf), "HUD:FFMax | P:%zu Enemy:%d | Aim:%s\n",
             players.size(), enemyCount, aimOn ? "ON" : "OFF");
    pkt += hbuf;
    pkt += "ESP:" + json;
    BridgeSendLine(pkt);
}

pthread_mutex_t g_QueueMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_QueueCond = PTHREAD_COND_INITIALIZER;
std::vector<std::string> g_SendQueue;

void QueueBridgeLines(const std::vector<std::string>& lines) {
    pthread_mutex_lock(&g_QueueMutex);
    if (g_SendQueue.size() > 16) g_SendQueue.clear();
    for (const auto& l : lines) g_SendQueue.push_back(l);
    pthread_cond_signal(&g_QueueCond);
    pthread_mutex_unlock(&g_QueueMutex);
}

uintptr_t g_Il2CppBase = 0;
void* g_Il2CppHandle = nullptr;

void TryRunLastIsleEspOnUnityMain() {
    if ((!g_EspEnabled.load(std::memory_order_relaxed) && !g_AimAssistEnabled.load(std::memory_order_relaxed)) || !g_Il2CppBase) return;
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
    auto getMainCam = (GetMainCamFn)(g_Il2CppBase + 0x3CC8B64);
    void* cam = getMainCam();
    if (cam) {
        LastIsleEspTick(g_Il2CppBase, g_Il2CppHandle, cam);
    }
    inTick = false;
}

static std::atomic<bool> g_OneStateInWorld{false};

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
        typePedView = FindCSharpSystemTypeNs(base, il2cppHandle, "dev.Scripts.ECS.Morpeh.Features.PedViewFeature.Providers", "PedViewProvider");
        if (!typePedView) return;
    }

    typedef void* (*GetMainCamFn)();
    typedef void* (*GetStorageCamFn)(void*);
    typedef void (*SetCamLookDirFn)(void*, float, float, float);
    typedef void (*W2SFn)(void*, const Vec3*, int, Vec3*);
    typedef int (*GetIntCamFn)(void*);
    typedef void* (*GetTrFn)(void*);
    typedef void (*GetPosFn)(void*, Vec3*);
    typedef void* (*FindObjsFn)(void*);

    auto getMainCam = (GetMainCamFn)(base + 0x4CED584);
    auto getStorageCam = (GetStorageCamFn)(base + 0x28CB70C);
    auto setCamLookDir = (SetCamLookDirFn)(base + 0x28CB77C);
    auto w2s = (W2SFn)(base + 0x4CECA10);
    auto getCamW = (GetIntCamFn)(base + 0x4CEBF0C);
    auto getCamH = (GetIntCamFn)(base + 0x4CEBF48);
    auto getTr = (GetTrFn)(base + 0x4D36688);
    auto getPos = (GetPosFn)(base + 0x4D4675C);
    auto findObjs = (FindObjsFn)(base + 0x4D3F924);

    auto validObj = [](void* p) -> bool {
        uintptr_t v = (uintptr_t)p;
        if (v <= 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
        uintptr_t klass = 0;
        return SafeRead(v, klass) && klass > 0x10000ULL && klass < 0x0000FFFFFFFFFFFFULL;
    };

    void* camStorage = nullptr;
    if (validObj(sysSelf)) {
        SafeRead((uintptr_t)sysSelf + 0x10, camStorage);
    }
    void* cam = validObj(camStorage) ? getStorageCam(camStorage) : nullptr;
    if (!validObj(cam)) cam = getMainCam();
    if (!validObj(cam)) {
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
    Vec3 camPos{0, 0, 0};
    bool hasCamPos = false;
    if (validObj(camTr)) {
        getPos(camTr, &camPos);
        hasCamPos = true;
    }

    bool espOn = g_EspEnabled.load(std::memory_order_relaxed);
    bool aimOn = g_AimAssistEnabled.load(std::memory_order_relaxed);
    float fovNorm = g_FovRadius.load(std::memory_order_relaxed);
    float fovPx = (fovNorm > 0.0f ? fovNorm : 0.22f) * (float)ch;

    float bestWorldDist = 999999.0f;
    bool hasBestAim = false;
    Vec3 bestAimPos{0, 0, 0};

    std::string json = "[";
    bool first = true;
    int pedCount = 0;
    size_t rawSamples = 0;

    if (typePedView) {
        void* arr = findObjs(typePedView);
        if (validObj(arr)) {
            uint32_t len = 0;
            SafeRead((uintptr_t)arr + 0x18, len);
            if (len > 64) len = 64;

            struct PedSample { Vec3 pos; float camDist; };
            std::vector<PedSample> samples;
            samples.reserve(len);
            int localIdx = -1;
            float minCamDist = 4.6f;

            for (uint32_t i = 0; i < len; ++i) {
                void* p = nullptr;
                if (!SafeRead((uintptr_t)arr + 0x20 + i * sizeof(void*), p) || !validObj(p)) continue;
                void* tr = getTr(p);
                if (!validObj(tr)) continue;
                Vec3 pos{};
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
                const Vec3& pos = samples[i].pos;
                float dist = samples[i].camDist;
                if (dist > 300.0f) continue;

                Vec3 headPos{pos.x, pos.y + 1.75f, pos.z};
                Vec3 aimPos{pos.x, pos.y + 1.45f, pos.z};

                if (aimOn && hasCamPos && dist <= 180.0f) {
                    Vec3 aimScr{};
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
                Vec3 spFoot{}, spHead{};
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

    if (aimOn && hasBestAim && validObj(camStorage) && hasCamPos) {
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
    QueueBridgeLines(batch);
}

void TryRunOneStateEspOnUnityMain(void* sysSelf) {
    if ((!g_EspEnabled.load(std::memory_order_relaxed) && !g_AimAssistEnabled.load(std::memory_order_relaxed)) || !g_Il2CppBase) return;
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
    OneStateEspTick(g_Il2CppBase, g_Il2CppHandle, sysSelf);
    inTick = false;
}

void* ModWorkerThread(void*) {
    WriteDebugLog("=== NativeMod Worker Start ===");
    EnsureBridgeConnected();
    std::vector<CfgRule> rules = ReadConfigFile();
    std::string waitLib = rules.empty() ? "libil2cpp.so" : rules[0].lib;

    for (int i = 0; i < 30; ++i) {
        if (IsIl2CppReady(waitLib.c_str())) break;
        if (i >= 15 && FindLibraryBase(waitLib.c_str()) != 0) break;
        if (g_BridgeSock < 0 && (i % 2 == 0)) EnsureBridgeConnected();
        usleep(500000);
    }
    sleep(1);

    char pathBuf[512] = {0};
    g_Il2CppHandle = OpenLibraryNoLoad("libil2cpp.so", pathBuf, sizeof(pathBuf));
    g_Il2CppBase = FindLibraryBase("libil2cpp.so");

    char initMsg[192];
    snprintf(initMsg, sizeof(initMsg), "il2cppBase=0x%lx handle=%p rules=%zu",
             (unsigned long)g_Il2CppBase, g_Il2CppHandle, rules.size());
    WriteDebugLog(initMsg);
    BridgeSendLine(std::string("LOG:[NativeMod] ") + initMsg);

    bool hasLastIsleEsp = false;
    bool hasFfmaxEsp = false;
    time_t lastMtime = 0;
    int reconnectTicks = 0;
    while (true) {
        if (g_BridgeSock < 0) {
            if (++reconnectTicks >= 40) {
                reconnectTicks = 0;
                EnsureBridgeConnected();
            }
        } else {
            reconnectTicks = 0;
        }
        struct stat st{};
        if (stat(CFG_PATH, &st) == 0) {
            if (st.st_mtime != lastMtime) {
                lastMtime = st.st_mtime;
                rules = ReadConfigFile();
                ApplyRules(rules);
                bool espFlag = false;
                bool aimFlag = false;
                bool mateFlag = false;
                bool skipKnockFlag = true;
                float fovVal = 0.0f;
                float smoothVal = 1.0f;
                hasLastIsleEsp = false;
                hasFfmaxEsp = false;
                for (const auto& r : rules) {
                    if (r.type == "esp_lastisle" || r.type == "esp_onestate") {
                        hasLastIsleEsp = true;
                        espFlag = r.enabled;
                    } else if (r.type == "esp_ffmax") {
                        hasFfmaxEsp = true;
                        espFlag = r.enabled;
                    } else if (r.type == "esp_teammate") {
                        mateFlag = r.enabled;
                    } else if (r.type == "aim_skip_knocked") {
                        skipKnockFlag = r.enabled;
                    } else if (r.type == "esp_fov") {
                        fovVal = r.enabled ? (float)r.value : 0.0f;
                    } else if (r.type == "aim_assist") {
                        aimFlag = r.enabled;
                    } else if (r.type == "aim_smooth") {
                        smoothVal = r.enabled ? (float)r.value : 1.0f;
                    }
                }
                auto msIt = g_HookIndexMap.find("move_speed");
                if (msIt != g_HookIndexMap.end() && g_EspHookSlot.load() < 0) {
                    g_EspHookSlot.store(msIt->second, std::memory_order_relaxed);
                }
                g_EspEnabled.store(espFlag);
                g_ShowTeammate.store(mateFlag);
                g_AimSkipKnocked.store(skipKnockFlag);
                g_FovRadius.store(fovVal);
                g_AimAssistEnabled.store(aimFlag);
                g_AimSmooth.store(smoothVal);

                char cfgHud[192];
                snprintf(cfgHud, sizeof(cfgHud), "HUD:Cfg rules=%zu hooks=%d esp=%d ff=%d aim=%d fov=%.2f",
                         rules.size(), g_NextHookIdx, (int)espFlag, (int)hasFfmaxEsp, (int)aimFlag, fovVal);
                WriteDebugLog(cfgHud);
                BridgeSendLine(cfgHud);
            }
        }

        if (hasFfmaxEsp && (g_EspEnabled.load(std::memory_order_relaxed) || g_AimAssistEnabled.load(std::memory_order_relaxed))) {
            FfmaxEspTick(g_Il2CppBase, g_Il2CppHandle);
            usleep(33000);
            continue;
        }

        std::vector<std::string> pending;
        pthread_mutex_lock(&g_QueueMutex);
        if (g_SendQueue.empty()) {
            struct timespec wakeTs{};
            clock_gettime(CLOCK_REALTIME, &wakeTs);
            wakeTs.tv_nsec += 25000000L; // 25ms max wait
            if (wakeTs.tv_nsec >= 1000000000L) {
                wakeTs.tv_sec += 1;
                wakeTs.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&g_QueueCond, &g_QueueMutex, &wakeTs);
        }
        pending.swap(g_SendQueue);
        pthread_mutex_unlock(&g_QueueMutex);
        if (!pending.empty()) {
            std::string combined;
            for (size_t i = 0; i < pending.size(); ++i) {
                combined += pending[i];
                if (i + 1 < pending.size()) combined += '\n';
            }
            BridgeSendLine(combined);
        } else {
            static int hbTicks = 0;
            if (++hbTicks >= 120) { // ~3s
                hbTicks = 0;
                char hb[96];
                snprintf(hb, sizeof(hb), "LOG:[NativeMod] Aktif (hooks=%d, patches=%zu)",
                         g_NextHookIdx, g_Patches.size());
                BridgeSendLine(hb);
            }
        }
    }
    return nullptr;
}

} // namespace

__attribute__((constructor))
void NativeModInit() {
    pthread_t tid;
    pthread_create(&tid, nullptr, ModWorkerThread, nullptr);
    pthread_detach(tid);
}
