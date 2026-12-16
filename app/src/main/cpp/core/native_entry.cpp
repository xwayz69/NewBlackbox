#include "mod_runtime.h"
#include "../games/game_module.h"

__attribute__((constructor))
void NativeModInit() {
    core::StartModRuntime(GetGameModule());
}
