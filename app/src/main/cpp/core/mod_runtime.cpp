#include "mod_runtime.h"
#include "bridge.h"
#include "config.h"
#include "hook_engine.h"
#include "il2cpp.h"
#include "log.h"
#include "memory.h"

#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace core {

namespace {

EspSettings g_EspSettings;
uintptr_t g_Il2CppBase = 0;
void* g_Il2CppHandle = nullptr;
GameModule* g_ActiveModule = nullptr;

void ApplyAllRules(const std::vector<CfgRule>& rules, GameModule* mod) {
    char pbuf[512] = {0};
    void* il2cppH = OpenLibraryNoLoad("libil2cpp.so", pbuf, sizeof(pbuf));

    for (const auto& r : rules) {
        const bool isGeneric = IsGenericRuleType(r.type);
        if (isGeneric && !r.enabled && !HasGenericRuleState(r.id)) {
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

        if (isGeneric) {
            if (!target || target < base || (endAddr && target >= endAddr)) {
                char warn[160];
                snprintf(warn, sizeof(warn), "Skip invalid target %s (%s)", r.id.c_str(), r.offsetStr.c_str());
                WriteDebugLog(warn);
                continue;
            }
            ApplyGenericRule(r, target);
        } else if (mod) {
            mod->OnRule(r, base, endAddr, target, g_Il2CppBase, g_Il2CppHandle);
        }
    }
}

void UpdateEspSettingsFromRules(const std::vector<CfgRule>& rules) {
    bool espFlag = false;
    bool aimFlag = false;
    bool mateFlag = false;
    bool skipKnockFlag = true;
    float fovVal = 0.0f;
    float smoothVal = 1.0f;

    for (const auto& r : rules) {
        if (r.type == "esp_lastisle" || r.type == "esp_onestate" || r.type == "esp_ffmax") {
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

    g_EspSettings.espEnabled.store(espFlag, std::memory_order_relaxed);
    g_EspSettings.showTeammate.store(mateFlag, std::memory_order_relaxed);
    g_EspSettings.aimSkipKnocked.store(skipKnockFlag, std::memory_order_relaxed);
    g_EspSettings.fovRadius.store(fovVal, std::memory_order_relaxed);
    g_EspSettings.aimAssistEnabled.store(aimFlag, std::memory_order_relaxed);
    g_EspSettings.aimSmooth.store(smoothVal, std::memory_order_relaxed);
}

void* ModWorkerThread(void*) {
    const char* modName = g_ActiveModule ? g_ActiveModule->Name() : "Generic";
    char startMsg[128];
    snprintf(startMsg, sizeof(startMsg), "=== NativeMod (%s) Worker Start ===", modName);
    WriteDebugLog(startMsg);

    EnsureBridgeConnected();
    std::vector<CfgRule> rules = ReadConfigFile();
    std::string waitLib = rules.empty() ? "libil2cpp.so" : rules[0].lib;
    {
        char waitMsg[128];
        snprintf(waitMsg, sizeof(waitMsg), "HUD:[%s] Menunggu %s (rules=%zu)...",
                 modName, waitLib.c_str(), rules.size());
        BridgeSendLine(waitMsg);
    }

    for (int i = 0; i < 30; ++i) {
        if (IsIl2CppReady(waitLib.c_str())) break;
        if (i >= 15 && FindLibraryBase(waitLib.c_str()) != 0) break;
        if (!IsBridgeConnected() && (i % 2 == 0)) EnsureBridgeConnected();
        usleep(500000);
    }
    sleep(1);

    char pathBuf[512] = {0};
    g_Il2CppHandle = OpenLibraryNoLoad("libil2cpp.so", pathBuf, sizeof(pathBuf));
    g_Il2CppBase = FindLibraryBase("libil2cpp.so");

    char initMsg[192];
    snprintf(initMsg, sizeof(initMsg), "[%s] il2cppBase=0x%lx handle=%p rules=%zu",
             modName, (unsigned long)g_Il2CppBase, g_Il2CppHandle, rules.size());
    WriteDebugLog(initMsg);
    BridgeSendLine(std::string("LOG:[NativeMod] ") + initMsg + "\nHUD:" + initMsg);

    time_t lastMtime = 0;
    int reconnectTicks = 0;
    while (true) {
        if (!IsBridgeConnected()) {
            if (++reconnectTicks >= 40) {
                reconnectTicks = 0;
                EnsureBridgeConnected();
            }
        } else {
            reconnectTicks = 0;
        }

        struct stat st{};
        if (stat(CFG_PATH, &st) == 0 && st.st_mtime != lastMtime) {
            lastMtime = st.st_mtime;
            rules = ReadConfigFile();
            ApplyAllRules(rules, g_ActiveModule);
            UpdateEspSettingsFromRules(rules);

            if (g_ActiveModule) {
                g_ActiveModule->OnConfigApplied(rules, g_EspSettings, g_Il2CppBase, g_Il2CppHandle);
            }

            char cfgHud[192];
            snprintf(cfgHud, sizeof(cfgHud), "HUD:Cfg[%s] rules=%zu hooks=%d esp=%d aim=%d fov=%.2f",
                     modName,
                     rules.size(),
                     GetActiveHookCount(),
                     (int)g_EspSettings.espEnabled.load(std::memory_order_relaxed),
                     (int)g_EspSettings.aimAssistEnabled.load(std::memory_order_relaxed),
                     g_EspSettings.fovRadius.load(std::memory_order_relaxed));
            WriteDebugLog(cfgHud);
            BridgeSendLine(cfgHud);
        }

        if (g_ActiveModule) {
            int sleepUs = g_ActiveModule->OnWorkerTick(g_EspSettings, g_Il2CppBase, g_Il2CppHandle);
            if (sleepUs > 0) {
                usleep((useconds_t)sleepUs);
                continue;
            }
        }

        WaitAndFlushBridgeQueue(25, GetActiveHookCount(), GetActivePatchCount());
    }
    return nullptr;
}

} // namespace

EspSettings& GetEspSettings() {
    return g_EspSettings;
}

uintptr_t GetIl2CppBase() {
    return g_Il2CppBase;
}

void* GetIl2CppHandle() {
    return g_Il2CppHandle;
}

void StartModRuntime(GameModule* module) {
    g_ActiveModule = module;
    pthread_t tid;
    pthread_create(&tid, nullptr, ModWorkerThread, nullptr);
    pthread_detach(tid);
}

} // namespace core
