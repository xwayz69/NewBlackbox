#pragma once

#include "../core/config.h"

#include <atomic>
#include <stdint.h>
#include <vector>

namespace core {

struct EspSettings {
    std::atomic<bool> espEnabled{false};
    std::atomic<bool> aimAssistEnabled{false};
    std::atomic<bool> showTeammate{false};
    std::atomic<bool> aimSkipKnocked{true};
    std::atomic<float> fovRadius{0.0f};
    std::atomic<float> aimSmooth{1.0f};
};

class GameModule {
public:
    virtual ~GameModule() = default;
    virtual const char* Name() const = 0;

    // Called when a non-generic rule is encountered in active_native.cfg.
    // Return true if the rule was handled by this game module.
    virtual bool OnRule(const CfgRule& rule,
                        uintptr_t libBase,
                        uintptr_t libEnd,
                        uintptr_t targetAddr,
                        uintptr_t il2cppBase,
                        void* il2cppHandle) {
        (void)rule;
        (void)libBase;
        (void)libEnd;
        (void)targetAddr;
        (void)il2cppBase;
        (void)il2cppHandle;
        return false;
    }

    // Called after all rules from active_native.cfg have been applied.
    virtual void OnConfigApplied(const std::vector<CfgRule>& rules,
                                 const EspSettings& esp,
                                 uintptr_t il2cppBase,
                                 void* il2cppHandle) {
        (void)rules;
        (void)esp;
        (void)il2cppBase;
        (void)il2cppHandle;
    }

    // Called on each worker loop iteration.
    // Return > 0 to usleep(ret) instead of waiting on the bridge send queue.
    virtual int OnWorkerTick(const EspSettings& esp,
                             uintptr_t il2cppBase,
                             void* il2cppHandle) {
        (void)esp;
        (void)il2cppBase;
        (void)il2cppHandle;
        return 0;
    }
};

} // namespace core

// Each game .so implements this factory function.
core::GameModule* GetGameModule();
