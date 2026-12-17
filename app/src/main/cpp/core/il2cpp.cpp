#include "il2cpp.h"
#include "memory.h"

#include <dlfcn.h>
#include <link.h>
#include <string.h>

namespace core {

namespace {

void* ResolveElfExportFromPhdr(uintptr_t base, const ElfW(Phdr)* phdr, int phnum, const char* name) {
    if (!base || !phdr || !name) return nullptr;
    const ElfW(Dyn)* dyn = nullptr;
    for (int i = 0; i < phnum; ++i) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            uintptr_t v = phdr[i].p_vaddr;
            dyn = (const ElfW(Dyn)*)((v >= base) ? v : (base + v));
            break;
        }
    }
    if (!dyn) return nullptr;
    auto fixPtr = [base](uintptr_t val) -> uintptr_t {
        if (!val) return 0;
        return (val >= base) ? val : (base + val);
    };
    const ElfW(Sym)* symtab = nullptr;
    const char* strtab = nullptr;
    const uint32_t* hash = nullptr;
    const uint32_t* gnuHash = nullptr;
    for (const ElfW(Dyn)* d = dyn; d->d_tag != DT_NULL; ++d) {
        if (d->d_tag == DT_SYMTAB) symtab = (const ElfW(Sym)*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_STRTAB) strtab = (const char*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_HASH) hash = (const uint32_t*)fixPtr(d->d_un.d_ptr);
        else if (d->d_tag == DT_GNU_HASH) gnuHash = (const uint32_t*)fixPtr(d->d_un.d_ptr);
    }
    if (!symtab || !strtab) return nullptr;
    if (hash) {
        uint32_t nchain = hash[1];
        for (uint32_t i = 0; i < nchain; ++i) {
            if (symtab[i].st_value && strcmp(strtab + symtab[i].st_name, name) == 0) {
                return (void*)(base + symtab[i].st_value);
            }
        }
    } else if (gnuHash) {
        uint32_t nbuckets = gnuHash[0];
        uint32_t symoffset = gnuHash[1];
        uint32_t bloomSize = gnuHash[2];
        const uintptr_t* bloom = (const uintptr_t*)(gnuHash + 4);
        const uint32_t* buckets = (const uint32_t*)(bloom + bloomSize);
        const uint32_t* chain = buckets + nbuckets;
        uint32_t h = 5381;
        for (const unsigned char* s = (const unsigned char*)name; *s; ++s) {
            h = (h << 5) + h + *s;
        }
        uint32_t idx = buckets[h % nbuckets];
        if (idx >= symoffset) {
            for (;;) {
                const uint32_t ch = chain[idx - symoffset];
                if (((h ^ ch) >> 1) == 0) {
                    if (symtab[idx].st_value && strcmp(strtab + symtab[idx].st_name, name) == 0) {
                        return (void*)(base + symtab[idx].st_value);
                    }
                }
                if (ch & 1) break;
                idx++;
            }
        }
    }
    return nullptr;
}

void* ResolveElfExport(uintptr_t base, const char* name) {
    struct PhdrSearch {
        const char* targetLib;
        const char* symName;
        void* result;
    } ctx{ "libil2cpp.so", name, nullptr };

    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* c = (PhdrSearch*)data;
        if (info->dlpi_name && strstr(info->dlpi_name, c->targetLib)) {
            void* r = ResolveElfExportFromPhdr(info->dlpi_addr, info->dlpi_phdr, info->dlpi_phnum, c->symName);
            if (r) {
                c->result = r;
                return 1;
            }
        }
        return 0;
    }, &ctx);
    if (ctx.result) return ctx.result;

    if (!base || !name) return nullptr;
    const ElfW(Ehdr)* ehdr = (const ElfW(Ehdr)*)base;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return nullptr;
    const ElfW(Phdr)* phdr = (const ElfW(Phdr)*)(base + ehdr->e_phoff);
    return ResolveElfExportFromPhdr(base, phdr, ehdr->e_phnum, name);
}

} // namespace

bool IsIl2CppReady(const char* libName) {
    uintptr_t base = FindLibraryBase(libName);
    if (!base) return false;
    if (strcmp(libName, "libil2cpp.so") != 0) return true;
    char pathBuf[512] = {0};
    void* handle = OpenLibraryNoLoad("libil2cpp.so", pathBuf, sizeof(pathBuf));
    typedef void* (*DomainGetFn)();
    DomainGetFn fn = (DomainGetFn)dlsym(handle, "il2cpp_domain_get");
    if (!fn) return false;
    return fn() != nullptr;
}

void* ResolveIl2CppExport(uintptr_t base, void* handle, const char* name) {
    void* p = dlsym(handle, name);
    if (p) return p;
    return ResolveElfExport(base, name);
}

void* FindCSharpSystemTypeNs(uintptr_t base, void* il2cppHandle, const char* ns, const char* className) {
    typedef void* (*DomainGetFn)();
    typedef void* (*ThreadAttachFn)(void*);
    typedef void** (*DomainGetAsmsFn)(void*, size_t*);
    typedef void* (*AsmGetImgFn)(void*);
    typedef const char* (*ImgGetNameFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*ClassGetTypeFn)(void*);
    typedef void* (*TypeGetObjFn)(void*);

    static bool attached = false;
    static void* csharpImg = nullptr;
    auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
    auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_thread_attach");
    auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get_assemblies");
    auto asmImg = (AsmGetImgFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_assembly_get_image");
    auto imgName = (ImgGetNameFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_image_get_name");
    auto classFromName = (ClassFromNameFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_class_from_name");
    auto classGetType = (ClassGetTypeFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_class_get_type");
    auto typeGetObj = (TypeGetObjFn)ResolveIl2CppExport(base, il2cppHandle, "il2cpp_type_get_object");
    if (!domainGet || !threadAttach || !domainAsms || !asmImg || !imgName || !classFromName || !classGetType || !typeGetObj) {
        return nullptr;
    }
    void* dom = domainGet();
    if (!dom) return nullptr;
    if (!attached) {
        threadAttach(dom);
        attached = true;
    }
    if (!csharpImg) {
        size_t cnt = 0;
        void** asms = domainAsms(dom, &cnt);
        for (size_t i = 0; i < cnt; ++i) {
            void* img = asmImg(asms[i]);
            const char* nm = img ? imgName(img) : nullptr;
            if (nm && strstr(nm, "Assembly-CSharp.dll")) {
                csharpImg = img;
                break;
            }
        }
    }
    if (!csharpImg) return nullptr;
    void* klass = classFromName(csharpImg, ns ? ns : "", className);
    if (!klass) return nullptr;
    void* type = classGetType(klass);
    if (!type) return nullptr;
    return typeGetObj(type);
}

void* FindCSharpSystemType(uintptr_t base, void* il2cppHandle, const char* className) {
    return FindCSharpSystemTypeNs(base, il2cppHandle, "", className);
}

uintptr_t ResolveIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec) {
    size_t sep = symSpec.find("::");
    if (sep == std::string::npos) return 0;
    std::string fullCls = symSpec.substr(0, sep);
    std::string methodName = symSpec.substr(sep + 2);
    std::string ns, cls;
    size_t dot = fullCls.rfind('.');
    if (dot != std::string::npos) {
        ns = fullCls.substr(0, dot);
        cls = fullCls.substr(dot + 1);
    } else {
        cls = fullCls;
    }

    typedef void* (*DomainGetFn)();
    typedef void* (*ThreadAttachFn)(void*);
    typedef void** (*DomainGetAsmsFn)(void*, size_t*);
    typedef void* (*AsmGetImgFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*GetMethodsFn)(void*, void**);
    typedef const char* (*MethodGetNameFn)(void*);

    auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get");
    auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, handle, "il2cpp_thread_attach");
    auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get_assemblies");
    auto asmImg = (AsmGetImgFn)ResolveIl2CppExport(base, handle, "il2cpp_assembly_get_image");
    auto classFromName = (ClassFromNameFn)ResolveIl2CppExport(base, handle, "il2cpp_class_from_name");
    auto getMethods = (GetMethodsFn)ResolveIl2CppExport(base, handle, "il2cpp_class_get_methods");
    auto methodGetName = (MethodGetNameFn)ResolveIl2CppExport(base, handle, "il2cpp_method_get_name");
    if (!domainGet || !domainAsms || !asmImg || !classFromName || !getMethods || !methodGetName) {
        return 0;
    }
    void* dom = domainGet();
    if (!dom) return 0;
    if (threadAttach) threadAttach(dom);

    size_t cnt = 0;
    void** asms = domainAsms(dom, &cnt);
    for (size_t i = 0; i < cnt; ++i) {
        void* img = asmImg(asms[i]);
        if (!img) continue;
        void* klass = classFromName(img, ns.c_str(), cls.c_str());
        if (!klass) continue;
        void* iter = nullptr;
        void* m = nullptr;
        while ((m = getMethods(klass, &iter)) != nullptr) {
            const char* mn = methodGetName(m);
            if (mn && methodName == mn) {
                uintptr_t fnPtr = *(uintptr_t*)m;
                if (fnPtr) return fnPtr;
            }
        }
    }
    return 0;
}

bool SwapIl2CppMethodBySym(uintptr_t base, void* handle, const std::string& symSpec, void* newFn, void** outOrigFn) {
    if (!newFn) return false;
    size_t sep = symSpec.find("::");
    if (sep == std::string::npos) return false;
    std::string fullCls = symSpec.substr(0, sep);
    std::string methodName = symSpec.substr(sep + 2);
    std::string ns, cls;
    size_t dot = fullCls.rfind('.');
    if (dot != std::string::npos) {
        ns = fullCls.substr(0, dot);
        cls = fullCls.substr(dot + 1);
    } else {
        cls = fullCls;
    }

    typedef void* (*DomainGetFn)();
    typedef void* (*ThreadAttachFn)(void*);
    typedef void** (*DomainGetAsmsFn)(void*, size_t*);
    typedef void* (*AsmGetImgFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*GetMethodsFn)(void*, void**);
    typedef const char* (*MethodGetNameFn)(void*);

    auto domainGet = (DomainGetFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get");
    auto threadAttach = (ThreadAttachFn)ResolveIl2CppExport(base, handle, "il2cpp_thread_attach");
    auto domainAsms = (DomainGetAsmsFn)ResolveIl2CppExport(base, handle, "il2cpp_domain_get_assemblies");
    auto asmImg = (AsmGetImgFn)ResolveIl2CppExport(base, handle, "il2cpp_assembly_get_image");
    auto classFromName = (ClassFromNameFn)ResolveIl2CppExport(base, handle, "il2cpp_class_from_name");
    auto getMethods = (GetMethodsFn)ResolveIl2CppExport(base, handle, "il2cpp_class_get_methods");
    auto methodGetName = (MethodGetNameFn)ResolveIl2CppExport(base, handle, "il2cpp_method_get_name");
    if (!domainGet || !domainAsms || !asmImg || !classFromName || !getMethods || !methodGetName) {
        return false;
    }
    void* dom = domainGet();
    if (!dom) return false;
    if (threadAttach) threadAttach(dom);

    size_t cnt = 0;
    void** asms = domainAsms(dom, &cnt);
    for (size_t i = 0; i < cnt; ++i) {
        void* img = asmImg(asms[i]);
        if (!img) continue;
        void* klass = classFromName(img, ns.c_str(), cls.c_str());
        if (!klass) continue;
        void* iter = nullptr;
        void* m = nullptr;
        while ((m = getMethods(klass, &iter)) != nullptr) {
            const char* mn = methodGetName(m);
            if (mn && methodName == mn) {
                void* orig = *(void**)m;
                if (orig) {
                    if (outOrigFn) *outOrigFn = orig;
                    *(void**)m = newFn;
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace core
