#include "../game_module.h"

namespace {

// Fallback native module for any game using generic patch / hook_ret_* rules.
class GenericModule final : public core::GameModule {
public:
    const char* Name() const override { return "Generic"; }
};

GenericModule g_GenericModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_GenericModule;
}
