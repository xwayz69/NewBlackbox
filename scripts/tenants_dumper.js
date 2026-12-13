// Frida IL2CPP Runtime Dumper for com.shimmergames.tenants.gp (ARM64)
// Dumps namespaces, classes, fields (+offsets), and methods (+RVA offsets)

setImmediate(() => {
    const il2cpp = Process.findModuleByName("libil2cpp.so");
    if (!il2cpp) {
        console.log("[Dumper] Error: libil2cpp.so belum ter-load!");
        return;
    }
    console.log("[Dumper] libil2cpp.so base:", il2cpp.base);

    function exp(name, ret, args) {
        const p = il2cpp.findExportByName(name);
        return p ? new NativeFunction(p, ret, args) : null;
    }

    const domainGet = exp("il2cpp_domain_get", "pointer", []);
    const domainGetAssemblies = exp("il2cpp_domain_get_assemblies", "pointer", ["pointer", "pointer"]);
    const assemblyGetImage = exp("il2cpp_assembly_get_image", "pointer", ["pointer"]);
    const imageGetName = exp("il2cpp_image_get_name", "pointer", ["pointer"]);
    const imageGetClassCount = exp("il2cpp_image_get_class_count", "uint", ["pointer"]);
    const imageGetClass = exp("il2cpp_image_get_class", "pointer", ["pointer", "uint"]);
    const classGetNamespace = exp("il2cpp_class_get_namespace", "pointer", ["pointer"]);
    const classGetName = exp("il2cpp_class_get_name", "pointer", ["pointer"]);
    const classGetFields = exp("il2cpp_class_get_fields", "pointer", ["pointer", "pointer"]);
    const fieldGetName = exp("il2cpp_field_get_name", "pointer", ["pointer"]);
    const fieldGetOffset = exp("il2cpp_field_get_offset", "int", ["pointer"]);
    const fieldGetType = exp("il2cpp_field_get_type", "pointer", ["pointer"]);
    const classGetMethods = exp("il2cpp_class_get_methods", "pointer", ["pointer", "pointer"]);
    const methodGetName = exp("il2cpp_method_get_name", "pointer", ["pointer"]);
    const methodGetParamCount = exp("il2cpp_method_get_param_count", "int", ["pointer"]);
    const methodGetReturnType = exp("il2cpp_method_get_return_type", "pointer", ["pointer"]);
    const methodGetParam = exp("il2cpp_method_get_param", "pointer", ["pointer", "int"]);
    const typeGetName = exp("il2cpp_type_get_name", "pointer", ["pointer"]);

    if (!domainGet || !domainGetAssemblies || !assemblyGetImage || !imageGetClassCount || !imageGetClass) {
        console.log("[Dumper] Error: Export IL2CPP tidak lengkap!");
        return;
    }

    function readCStr(p) {
        if (!p || p.isNull()) return "";
        try { return p.readCString() || ""; } catch (_) { return ""; }
    }

    function getTypeName(typePtr) {
        if (!typeGetName || !typePtr || typePtr.isNull()) return "var";
        try { return readCStr(typeGetName(typePtr)) || "var"; } catch (_) { return "var"; }
    }

    // Determine writable output path
    const candidates = [
        "/storage/emulated/0/Documents/tenants_dump.cs",
        "/storage/emulated/0/Android/data/com.shimmergames.tenants.gp/files/tenants_dump.cs",
        "/data/data/com.shimmergames.tenants.gp/cache/tenants_dump.cs"
    ];
    let outFile = null;
    let outPath = "";
    for (const path of candidates) {
        try {
            outFile = new File(path, "w");
            outPath = path;
            break;
        } catch (_) {}
    }
    if (!outFile) {
        console.log("[Dumper] Error: Tidak bisa membuat file output!");
        return;
    }
    console.log("[Dumper] Menulis dump ke:", outPath);

    const domain = domainGet();
    const asmCountBuf = Memory.alloc(Process.pointerSize);
    const assemblies = domainGetAssemblies(domain, asmCountBuf);
    const asmCount = asmCountBuf.readUInt();
    const iterBuf = Memory.alloc(Process.pointerSize);

    let totalClasses = 0;
    let buffer = [];

    function flush() {
        if (buffer.length > 0) {
            outFile.write(buffer.join("\n") + "\n");
            buffer = [];
        }
    }

    for (let i = 0; i < asmCount; i++) {
        const asm = assemblies.add(i * Process.pointerSize).readPointer();
        if (asm.isNull()) continue;
        const img = assemblyGetImage(asm);
        if (img.isNull()) continue;

        const imgName = readCStr(imageGetName(img));
        const classCount = imageGetClassCount(img);

        for (let c = 0; c < classCount; c++) {
            const klass = imageGetClass(img, c);
            if (klass.isNull()) continue;

            const ns = classGetNamespace ? readCStr(classGetNamespace(klass)) : "";
            const name = classGetName ? readCStr(classGetName(klass)) : "";
            totalClasses++;

            buffer.push("// Dll: " + imgName);
            if (ns) buffer.push("// Namespace: " + ns);
            buffer.push("public class " + name + " {");

            // Fields
            if (classGetFields && fieldGetName && fieldGetOffset) {
                iterBuf.writePointer(NULL);
                let field;
                while (!(field = classGetFields(klass, iterBuf)).isNull()) {
                    const fName = readCStr(fieldGetName(field));
                    const fOff = fieldGetOffset(field);
                    const fType = fieldGetType ? getTypeName(fieldGetType(field)) : "var";
                    buffer.push("\t" + fType + " " + fName + "; // 0x" + fOff.toString(16));
                }
            }

            // Methods
            if (classGetMethods && methodGetName) {
                iterBuf.writePointer(NULL);
                let method;
                while (!(method = classGetMethods(klass, iterBuf)).isNull()) {
                    const mName = readCStr(methodGetName(method));
                    const mAddr = method.readPointer();
                    const rva = (!mAddr.isNull() && mAddr.compare(il2cpp.base) >= 0)
                        ? ("0x" + mAddr.sub(il2cpp.base).toString(16))
                        : "0x0";
                    const retType = methodGetReturnType ? getTypeName(methodGetReturnType(method)) : "void";
                    const pCount = methodGetParamCount ? methodGetParamCount(method) : 0;
                    const params = [];
                    for (let p = 0; p < pCount; p++) {
                        const pt = methodGetParam ? getTypeName(methodGetParam(method, p)) : "var";
                        params.push(pt + " p" + p);
                    }
                    buffer.push("\t" + retType + " " + mName + "(" + params.join(", ") + "); // " + rva);
                }
            }

            buffer.push("}\n");
            if (buffer.length >= 400) flush();
        }
    }

    flush();
    outFile.close();
    console.log("[Dumper] SELESAI! Total class: " + totalClasses);
    console.log("[Dumper] File tersimpan di: " + outPath);
});
