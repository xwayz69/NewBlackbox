#include <android/log.h>
#include <arpa/inet.h>
#include <dlfcn.h>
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
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "dobby.h"

#define LOG_TAG "NativeMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

const char* CFG_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_native.cfg";
const int BRIDGE_PORT = 27052;

uintptr_t FindLibraryBase(const char* libName) {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, libName)) {
            unsigned long start = 0;
            if (sscanf(line, "%lx-", &start) == 1) {
                base = (uintptr_t)start;
                break;
            }
        }
    }
    fclose(fp);
    return base;
}

bool IsIl2CppReady(const char* libName) {
    uintptr_t base = FindLibraryBase(libName);
    if (!base) return false;
    if (strcmp(libName, "libil2cpp.so") != 0) return true;
    void* handle = dlopen("libil2cpp.so", RTLD_NOLOAD);
    if (!handle) return false;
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

// Dobby dynamic hook slots (up to 32 concurrent hooks from offsets.json)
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
        r.offset = (uintptr_t)strtoull(cols[4].c_str(), nullptr, 0);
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
    for (const auto& r : rules) {
        if (r.offset == 0) continue;
        uintptr_t base = FindLibraryBase(r.lib.c_str());
        if (!base) continue;
        uintptr_t target = base + r.offset;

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
                if (DobbyHook((void*)target, (dobby_dummy_func_t)replaceFn, (dobby_dummy_func_t*)&g_Hooks[idx].orig) == 0) {
                    g_Hooks[idx].installed = true;
                    LOGI("DobbyHook installed: %s @ 0x%lx", r.id.c_str(), (unsigned long)r.offset);
                } else {
                    LOGE("DobbyHook failed: %s @ 0x%lx", r.id.c_str(), (unsigned long)r.offset);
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
}

void* ModWorkerThread(void*) {
    std::vector<CfgRule> rules = ReadConfigFile();
    std::string waitLib = rules.empty() ? "libil2cpp.so" : rules[0].lib;

    for (int i = 0; i < 120; ++i) {
        if (IsIl2CppReady(waitLib.c_str())) break;
        usleep(500000);
    }
    sleep(2);

    SendBridgeLog("[NativeMod] KittyMemory + Dobby aktif!");
    time_t lastMtime = 0;
    while (true) {
        struct stat st{};
        if (stat(CFG_PATH, &st) == 0) {
            if (st.st_mtime != lastMtime) {
                lastMtime = st.st_mtime;
                rules = ReadConfigFile();
                ApplyRules(rules);
            }
        }
        usleep(400000);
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
