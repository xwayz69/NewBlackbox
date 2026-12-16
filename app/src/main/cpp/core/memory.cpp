#include "memory.h"

#include <dlfcn.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cctype>

namespace core {

uintptr_t FindLibraryRange(const char* libName, uintptr_t* outEnd) {
    struct PhdrCtx {
        const char* lib;
        uintptr_t base;
        uintptr_t endMax;
    } ctx{ libName, 0, 0 };

    if (libName) {
        dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
            auto* c = (PhdrCtx*)data;
            if (info->dlpi_name && strstr(info->dlpi_name, c->lib)) {
                uintptr_t b = (uintptr_t)info->dlpi_addr;
                uintptr_t mx = b;
                for (int i = 0; i < info->dlpi_phnum; ++i) {
                    if (info->dlpi_phdr[i].p_type == PT_LOAD) {
                        uintptr_t segEnd = b + info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz;
                        if (segEnd > mx) mx = segEnd;
                    }
                }
                c->base = b;
                c->endMax = mx;
                return 1;
            }
            return 0;
        }, &ctx);
        if (ctx.base) {
            if (outEnd) *outEnd = ctx.endMax;
            return ctx.base;
        }
    }

    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    uintptr_t endMax = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, libName)) {
            unsigned long start = 0, end = 0;
            if (sscanf(line, "%lx-%lx", &start, &end) == 2) {
                if (!base) base = (uintptr_t)start;
                if ((uintptr_t)end > endMax) endMax = (uintptr_t)end;
            }
        }
    }
    fclose(fp);
    if (outEnd) *outEnd = endMax;
    return base;
}

uintptr_t FindLibraryBase(const char* libName) {
    return FindLibraryRange(libName, nullptr);
}

void* OpenLibraryNoLoad(const char* libName, char* outPath, size_t outPathSize) {
    void* h = dlopen(libName, RTLD_NOLOAD);
    if (h) return h;
    FILE* fp = fopen("/proc/self/maps", "r");
    if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
            if (strstr(line, libName)) {
                char* slash = strchr(line, '/');
                if (slash) {
                    size_t len = strcspn(slash, "\r\n");
                    if (len > 0 && len < outPathSize) {
                        memcpy(outPath, slash, len);
                        outPath[len] = '\0';
                        h = dlopen(outPath, RTLD_NOLOAD);
                        if (h) break;
                    }
                }
            }
        }
        fclose(fp);
    }
    return h ? h : RTLD_DEFAULT;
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
    mprotect((void*)pageStart, protLen, PROT_READ | PROT_EXEC);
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

bool KittyPatch::Init(uintptr_t targetAddr, const std::string& hex) {
    patchBytes = ParseHexBytes(hex);
    if (!targetAddr || patchBytes.empty()) return false;
    addr = targetAddr;
    origBytes.resize(patchBytes.size());
    memcpy(origBytes.data(), (const void*)addr, patchBytes.size());
    return true;
}

void KittyPatch::Apply(bool enable) {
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

bool SafeReadBytes(const void* src, void* dst, size_t len) {
    if (!src || !dst || len == 0) return false;
    uintptr_t v = (uintptr_t)src;
    if (v < 0x10000ULL || v >= 0x0000FFFFFFFFFFFFULL) return false;
    static int fds[2] = {-1, -1};
    if (fds[0] < 0) {
        if (pipe(fds) != 0) return false;
    }
    ssize_t w = write(fds[1], src, len);
    if (w != (ssize_t)len) {
        if (w > 0) {
            uint8_t drain[64];
            while (w > 0) {
                ssize_t r = read(fds[0], drain, (size_t)w > sizeof(drain) ? sizeof(drain) : (size_t)w);
                if (r <= 0) break;
                w -= r;
            }
        }
        return false;
    }
    ssize_t r = read(fds[0], dst, len);
    return r == (ssize_t)len;
}

} // namespace core
