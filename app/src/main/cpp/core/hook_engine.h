#pragma once

#include "config.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace core {

using EspTickFn = void (*)();

bool InstallInlineHook(void* target, void* replaceFn, void** origFn);

bool IsGenericRuleType(const std::string& type);
bool HasGenericRuleState(const std::string& id);
void ApplyGenericRule(const CfgRule& rule, uintptr_t target);

int GetActiveHookCount();
size_t GetActivePatchCount();
int FindHookSlot(const std::string& id);
int GetEspHookSlot();
void SetEspHookSlot(int slot);
void SetEspTickCallback(EspTickFn cb);

} // namespace core
