#pragma once

#include "../games/game_module.h"

namespace core {

EspSettings& GetEspSettings();
uintptr_t GetIl2CppBase();
void* GetIl2CppHandle();

void StartModRuntime(GameModule* module);

} // namespace core
