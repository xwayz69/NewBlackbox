#pragma once

#include <stdint.h>
#include <string>

namespace core {

struct Vec3 {
    float x, y, z;
};

struct Quat {
    float x, y, z, w;
};

bool IsIl2CppReady(const char* libName);
void* ResolveIl2CppExport(uintptr_t base, void* handle, const char* name);
void* FindCSharpSystemTypeNs(uintptr_t base, void* il2cppHandle, const char* ns, const char* className);
void* FindCSharpSystemType(uintptr_t base, void* il2cppHandle, const char* className);
uintptr_t ResolveIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec);
bool SwapIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec, void* newFn, void** outOrigFn);

} // namespace core
