#include "../game_module.h"

namespace {

// Tenants uses generic patch / hook_ret_* rules via core::ApplyGenericRule.
// Add Tenants-specific native hooks or custom rule handlers here as needed.
class TenantsModule final : public core::GameModule {
public:
    const char* Name() const override { return "Tenants"; }
};

TenantsModule g_TenantsModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_TenantsModule;
}
