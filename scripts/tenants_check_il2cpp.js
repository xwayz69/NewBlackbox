// Diagnostic Frida Script for com.shimmergames.tenants.gp
// Checks if libil2cpp.so is loaded, its exports, and Unity assemblies

const CONFIG = {
    CHECK_EXPORTS: true,
    LIST_ASSEMBLIES: true,
    SEND_TO_OVERLAY: true
};

let bridgeOut = null;
function connectBridge() {
    if (!CONFIG.SEND_TO_OVERLAY || bridgeOut) return;
    Socket.connect({ host: "127.0.0.1", port: 27052 }).then((conn) => {
        bridgeOut = conn.output;
    }).catch(() => {
        bridgeOut = null;
    });
}

function sendBridge(prefix, msg) {
    if (!bridgeOut) return;
    const str = prefix + msg + "\n";
    const buf = new Uint8Array(str.length);
    for (let i = 0; i < str.length; i++) buf[i] = str.charCodeAt(i) & 0xFF;
    bridgeOut.write(buf.buffer).catch(() => { bridgeOut = null; });
}

function logBoth(msg) {
    console.log(msg);
    sendBridge("LOG:", msg);
}

connectBridge();

function checkIl2Cpp() {
    const il2cpp = Process.findModuleByName("libil2cpp.so");
    if (!il2cpp) {
        logBoth("[Check] libil2cpp.so BELUM ter-load!");
        sendBridge("HUD:", "libil2cpp.so: NOT LOADED");
        return false;
    }

    logBoth("[Check] libil2cpp.so TER-LOAD!");
    logBoth("  Base: " + il2cpp.base + " | Size: 0x" + il2cpp.size.toString(16));
    logBoth("  Path: " + il2cpp.path);
    sendBridge("HUD:", "il2cpp.so LOADED @ " + il2cpp.base + " (" + (il2cpp.size / (1024 * 1024)).toFixed(1) + " MB)");

    if (CONFIG.CHECK_EXPORTS) {
        const exportsToCheck = [
            "il2cpp_init",
            "il2cpp_domain_get",
            "il2cpp_domain_get_assemblies",
            "il2cpp_assembly_get_image",
            "il2cpp_image_get_name"
        ];
        for (const name of exportsToCheck) {
            const addr = il2cpp.findExportByName(name);
            logBoth("  Export " + name + ": " + (addr ? addr : "NULL/Stripped"));
        }
    }

    if (CONFIG.LIST_ASSEMBLIES) {
        try {
            const domainGetPtr = il2cpp.findExportByName("il2cpp_domain_get");
            const getAssembliesPtr = il2cpp.findExportByName("il2cpp_domain_get_assemblies");
            const getImagePtr = il2cpp.findExportByName("il2cpp_assembly_get_image");
            const getNamePtr = il2cpp.findExportByName("il2cpp_image_get_name");

            if (domainGetPtr && getAssembliesPtr && getImagePtr && getNamePtr) {
                const domainGet = new NativeFunction(domainGetPtr, "pointer", []);
                const getAssemblies = new NativeFunction(getAssembliesPtr, "pointer", ["pointer", "pointer"]);
                const getImage = new NativeFunction(getImagePtr, "pointer", ["pointer"]);
                const getName = new NativeFunction(getNamePtr, "pointer", ["pointer"]);

                const domain = domainGet();
                const sizeBuf = Memory.alloc(Process.pointerSize);
                const assemblies = getAssemblies(domain, sizeBuf);
                const count = sizeBuf.readUInt();
                logBoth("[Check] Total Assemblies: " + count);

                const show = Math.min(count, 15);
                for (let i = 0; i < show; i++) {
                    const asm = assemblies.add(i * Process.pointerSize).readPointer();
                    const img = getImage(asm);
                    const namePtr = getName(img);
                    const imgName = namePtr.isNull() ? "?" : namePtr.readCString();
                    if (imgName.indexOf("Assembly-CSharp") !== -1 || imgName.indexOf("Game") !== -1 || i < 5) {
                        logBoth("    [" + i + "] " + imgName);
                    }
                }
            } else {
                logBoth("[Check] Export IL2CPP tidak lengkap (mungkin obfuscated/stripped).");
            }
        } catch (e) {
            logBoth("[Check] Gagal baca assemblies: " + e.message);
        }
    }
    return true;
}

if (!checkIl2Cpp()) {
    let tries = 0;
    const timer = setInterval(() => {
        tries++;
        if (checkIl2Cpp() || tries >= 20) {
            clearInterval(timer);
            if (tries >= 20) {
                logBoth("[Check] Timeout: libil2cpp.so tidak ditemukan setelah 10 detik.");
            }
        }
    }, 500);
}
