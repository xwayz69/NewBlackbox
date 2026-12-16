#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace core {

uintptr_t FindLibraryRange(const char* libName, uintptr_t* outEnd);
uintptr_t FindLibraryBase(const char* libName);
void* OpenLibraryNoLoad(const char* libName, char* outPath, size_t outPathSize);

bool WriteProtectedMemory(uintptr_t addr, const void* data, size_t len);
std::vector<uint8_t> ParseHexBytes(const std::string& hexStr);

struct KittyPatch {
    uintptr_t addr = 0;
    std::vector<uint8_t> origBytes;
    std::vector<uint8_t> patchBytes;
    bool active = false;

    bool Init(uintptr_t targetAddr, const std::string& hex);
    void Apply(bool enable);
};

bool SafeReadBytes(const void* src, void* dst, size_t len);

template <typename T>
inline bool SafeRead(uintptr_t addr, T& out) {
    return SafeReadBytes((const void*)addr, &out, sizeof(T));
}

inline bool IsValidPtr(void* p) {
    uintptr_t v = (uintptr_t)p;
    if (v <= 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
    uintptr_t klass = 0;
    return SafeRead(v, klass) && klass > 0x10000ULL && klass < 0x0000FFFFFFFFFFFFULL;
}

} // namespace core
