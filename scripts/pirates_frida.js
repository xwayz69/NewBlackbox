// Mutiny: Pirate Survival (com.heliogames.pirates) - Frida Script (ARM64)
// Generated from /storage/emulated/0/Download/com.heliogames.pirates_dump.cs

const CONFIG = {
    GODMODE_PLAYER_ONLY: false,   // Player immortal (enemies remain killable)
    DAMAGE_MULTIPLIER: 10.0,      // 1.0 = normal, 10.0 = 10x player damage
    ALWAYS_CRITICAL: true,        // 100% critical hit for player
    UNLIMITED_DURABILITY: true,   // Weapons & tools don't lose durability
    TOOL_NEVER_BROKEN: true,      // TagTool.get_IsBroken -> false
    FREE_ENERGY_BOOST: true,      // 0 Energy cost for GlobalMap boost
    FAST_LOOT_MULTIPLIER: 15.0,   // 1.0 = normal, 15.0 = 15x quick-loot speed
    FAST_GATHER_MULTIPLIER: 15.0, // 1.0 = normal, 15.0 = 15x gathering speed
    ESP_OVERLAY: true             // Stream live WorldToScreen ESP & HUD to overlay
};

// CharacterModel.<IsPlayer>k__BackingField = 0x2A0
const OFFSET_IS_PLAYER = 0x2A0;
const RVA_GET_MAIN_CAM = 0x8631614;

function isPlayerModel(ptr) {
    try {
        return !ptr.isNull() && ptr.add(OFFSET_IS_PLAYER).readU8() === 1;
    } catch (_) {
        return false;
    }
}

function resolveMethodBySym(il2cppMod, ns, cls, methodName) {
    try {
        const domainGet = new NativeFunction(il2cppMod.findExportByName("il2cpp_domain_get"), "pointer", []);
        const threadAttach = new NativeFunction(il2cppMod.findExportByName("il2cpp_thread_attach"), "pointer", ["pointer"]);
        const domainAsms = new NativeFunction(il2cppMod.findExportByName("il2cpp_domain_get_assemblies"), "pointer", ["pointer", "pointer"]);
        const asmImg = new NativeFunction(il2cppMod.findExportByName("il2cpp_assembly_get_image"), "pointer", ["pointer"]);
        const classFromName = new NativeFunction(il2cppMod.findExportByName("il2cpp_class_from_name"), "pointer", ["pointer", "pointer", "pointer"]);
        const getMethods = new NativeFunction(il2cppMod.findExportByName("il2cpp_class_get_methods"), "pointer", ["pointer", "pointer"]);
        const methodGetName = new NativeFunction(il2cppMod.findExportByName("il2cpp_method_get_name"), "pointer", ["pointer"]);

        const dom = domainGet();
        if (dom.isNull()) return null;
        threadAttach(dom);

        const cntBuf = Memory.alloc(8);
        const asms = domainAsms(dom, cntBuf);
        const cnt = cntBuf.readU32();
        const iter = Memory.alloc(8);
        for (let i = 0; i < cnt; i++) {
            const img = asmImg(asms.add(i * 8).readPointer());
            if (img.isNull()) continue;
            const klass = classFromName(img, Memory.allocUtf8String(ns), Memory.allocUtf8String(cls));
            if (klass.isNull()) continue;
            iter.writePointer(ptr(0));
            let m;
            while (!(m = getMethods(klass, iter)).isNull()) {
                const mn = methodGetName(m).readCString();
                if (mn === methodName) {
                    const fnPtr = m.readPointer();
                    if (!fnPtr.isNull()) return fnPtr;
                }
            }
        }
    } catch (_) {}
    return null;
}

function waitForIl2CppReady(cb) {
    const timer = setInterval(() => {
        try {
            const m = Process.findModuleByName("libil2cpp.so");
            if (!m) return;
            const domainGetPtr = m.findExportByName("il2cpp_domain_get");
            if (!domainGetPtr) return;
            const domainGet = new NativeFunction(domainGetPtr, "pointer", []);
            const dom = domainGet();
            if (dom && !dom.isNull()) {
                const symCam = resolveMethodBySym(m, "UnityEngine", "Camera", "get_main");
                if (!symCam) return;
                clearInterval(timer);
                const realBase = symCam.sub(RVA_GET_MAIN_CAM);
                setTimeout(() => cb(realBase, m), 1500);
            }
        } catch (_) {}
    }, 500);
}

waitForIl2CppReady((base, il2cppMod) => {
    console.log("[Pirates] realBase:", base);

    // 1. Godmode (Player Only) - CharacterModel.get_IsImmortal
    try {
        const isImmortalAddr = base.add(0x4391A88);
        const origIsImmortal = new NativeFunction(isImmortalAddr, "int", ["pointer"]);
        Interceptor.replace(isImmortalAddr, new NativeCallback((self) => {
            if (CONFIG.GODMODE_PLAYER_ONLY && isPlayerModel(self)) return 1;
            return origIsImmortal(self);
        }, "int", ["pointer"]));
    } catch (e) {
        console.log("[Pirates WARN] Godmode:", e.message);
    }

    // 2. Player Damage Multiplier - BattleSystemFormulas.CalculateAttackerDamage
    try {
        const calcDmgAddr = base.add(0x43E7164);
        const origCalcDmg = new NativeFunction(calcDmgAddr, "float", ["pointer", "pointer", "pointer"]);
        Interceptor.replace(calcDmgAddr, new NativeCallback((character, weaponDesc, weaponStack) => {
            let d = origCalcDmg(character, weaponDesc, weaponStack);
            if (CONFIG.DAMAGE_MULTIPLIER > 1.0 && isPlayerModel(character)) {
                d *= CONFIG.DAMAGE_MULTIPLIER;
            }
            return d;
        }, "float", ["pointer", "pointer", "pointer"]));
    } catch (e) {
        console.log("[Pirates WARN] Damage:", e.message);
    }

    // 3. Always Critical (Player Only) - BattleSystemFormulas.ApplyAttackerCriticalHitToDamage
    try {
        Interceptor.attach(base.add(0x43E734C), {
            onEnter(args) {
                if (!CONFIG.ALWAYS_CRITICAL) return;
                try {
                    if (isPlayerModel(args[1]) && args[6] && !args[6].isNull()) {
                        args[6].writeU8(1);
                    }
                } catch (_) {}
            }
        });
    } catch (e) {
        console.log("[Pirates WARN] Critical:", e.message);
    }

    // 4. Unlimited Durability - DurabilityInventoryStack.ChangeDurability
    try {
        const changeDurAddr = base.add(0x4332DC8);
        const origChangeDur = new NativeFunction(changeDurAddr, "int", ["pointer", "int"]);
        Interceptor.replace(changeDurAddr, new NativeCallback((self, diff) => {
            if (CONFIG.UNLIMITED_DURABILITY && diff < 0) diff = 0;
            return origChangeDur(self, diff);
        }, "int", ["pointer", "int"]));
    } catch (e) {
        console.log("[Pirates WARN] Durability:", e.message);
    }

    // 5. Tool Never Broken - TagTool.get_IsBroken
    try {
        Interceptor.attach(base.add(0x41C9104), {
            onLeave(retval) {
                if (CONFIG.TOOL_NEVER_BROKEN) retval.replace(0);
            }
        });
    } catch (e) {
        console.log("[Pirates WARN] IsBroken:", e.message);
    }

    // 6. Free Energy Boost - GlobalMapMovement.get_BoostEnergyPrice
    try {
        Interceptor.attach(base.add(0x43543E4), {
            onLeave(retval) {
                if (CONFIG.FREE_ENERGY_BOOST) retval.replace(0);
            }
        });
    } catch (e) {
        console.log("[Pirates WARN] Energy:", e.message);
    }

    // 7. Fast Quick-Loot - QuickLootAction.Update(double dt)
    try {
        const quickLootAddr = base.add(0x4232C80);
        const origQuickLoot = new NativeFunction(quickLootAddr, "void", ["pointer", "double"]);
        Interceptor.replace(quickLootAddr, new NativeCallback((self, dt) => {
            if (CONFIG.FAST_LOOT_MULTIPLIER > 1.0) dt *= CONFIG.FAST_LOOT_MULTIPLIER;
            origQuickLoot(self, dt);
        }, "void", ["pointer", "double"]));
    } catch (e) {
        console.log("[Pirates WARN] QuickLoot:", e.message);
    }

    // 7b. Fast Gather - GatheringAction.Update(double dt)
    try {
        const gatherAddr = base.add(0x4374810);
        const origGather = new NativeFunction(gatherAddr, "void", ["pointer", "double"]);
        Interceptor.replace(gatherAddr, new NativeCallback((self, dt) => {
            if (CONFIG.FAST_GATHER_MULTIPLIER > 1.0) dt *= CONFIG.FAST_GATHER_MULTIPLIER;
            origGather(self, dt);
        }, "void", ["pointer", "double"]));
    } catch (e) {
        console.log("[Pirates WARN] FastGather:", e.message);
    }

    // 8. Live ESP (Units + Loot Boxes) + Bridge (127.0.0.1:27055)
    // Unity 6 *_Injected takes m_CachedPtr (obj + 0x10) as IntPtr _unity_self!
    try {
        const getMainCam = new NativeFunction(base.add(RVA_GET_MAIN_CAM), "pointer", []);
        const w2sInjected = new NativeFunction(base.add(0x86307F4), "void", ["pointer", "pointer", "int", "pointer"]);
        const getCamW = new NativeFunction(base.add(0x862F29C), "int", ["pointer"]);
        const getCamH = new NativeFunction(base.add(0x862F350), "int", ["pointer"]);
        const getTransform = new NativeFunction(base.add(0x869D3D4), "pointer", ["pointer"]);
        const getPosInjected = new NativeFunction(base.add(0x86B3E34), "void", ["pointer", "pointer"]);
        const findObjectsOfType = new NativeFunction(base.add(0x86A9FB4), "pointer", ["pointer"]);

        const il2cppDomainGet = new NativeFunction(il2cppMod.findExportByName("il2cpp_domain_get"), "pointer", []);
        const il2cppThreadAttach = new NativeFunction(il2cppMod.findExportByName("il2cpp_thread_attach"), "pointer", ["pointer"]);
        const il2cppDomainAsms = new NativeFunction(il2cppMod.findExportByName("il2cpp_domain_get_assemblies"), "pointer", ["pointer", "pointer"]);
        const il2cppAsmImage = new NativeFunction(il2cppMod.findExportByName("il2cpp_assembly_get_image"), "pointer", ["pointer"]);
        const il2cppImageName = new NativeFunction(il2cppMod.findExportByName("il2cpp_image_get_name"), "pointer", ["pointer"]);
        const il2cppClassFromName = new NativeFunction(il2cppMod.findExportByName("il2cpp_class_from_name"), "pointer", ["pointer", "pointer", "pointer"]);
        const il2cppClassGetType = new NativeFunction(il2cppMod.findExportByName("il2cpp_class_get_type"), "pointer", ["pointer"]);
        const il2cppTypeGetObj = new NativeFunction(il2cppMod.findExportByName("il2cpp_type_get_object"), "pointer", ["pointer"]);

        let csharpImg = null;
        const typeCache = {};
        function getSystemType(ns, cls) {
            const k = ns + "." + cls;
            if (typeCache[k]) return typeCache[k];
            try {
                const dom = il2cppDomainGet();
                if (dom.isNull()) return null;
                il2cppThreadAttach(dom);
                if (!csharpImg) {
                    const cntBuf = Memory.alloc(8);
                    const asms = il2cppDomainAsms(dom, cntBuf);
                    const cnt = cntBuf.readU32();
                    for (let i = 0; i < cnt; i++) {
                        const img = il2cppAsmImage(asms.add(i * 8).readPointer());
                        const nm = il2cppImageName(img).readCString();
                        if (nm && nm.indexOf("Assembly-CSharp.dll") !== -1) {
                            csharpImg = img;
                            break;
                        }
                    }
                }
                if (!csharpImg) return null;
                const klass = il2cppClassFromName(csharpImg, Memory.allocUtf8String(ns), Memory.allocUtf8String(cls));
                if (klass.isNull()) return null;
                const tObj = il2cppTypeGetObj(il2cppClassGetType(klass));
                if (!tObj.isNull()) {
                    typeCache[k] = tObj;
                    return tObj;
                }
            } catch (_) {}
            return null;
        }

        let bridgeOut = null;
        let connecting = false;
        let writing = false;
        let pendingMsg = null;
        function ensureBridge() {
            if (bridgeOut || connecting) return;
            connecting = true;
            Socket.connect({ host: "127.0.0.1", port: 27055 }).then((conn) => {
                bridgeOut = conn.output;
                connecting = false;
                writing = false;
                const inp = conn.input;
                let rxBuf = "";
                function readNext() {
                    inp.read(4096).then((ab) => {
                        if (ab.byteLength === 0) return;
                        const u8 = new Uint8Array(ab);
                        for (let i = 0; i < u8.length; i++) rxBuf += String.fromCharCode(u8[i]);
                        let nl;
                        while ((nl = rxBuf.indexOf("\n")) !== -1) {
                            const line = rxBuf.substring(0, nl).trim();
                            rxBuf = rxBuf.substring(nl + 1);
                            if (line.indexOf("CMD:SET:") === 0) {
                                const kv = line.substring(8);
                                const eq = kv.indexOf("=");
                                if (eq > 0) {
                                    const key = kv.substring(0, eq).trim();
                                    const val = kv.substring(eq + 1).trim();
                                    if (val === "true" || val === "false") CONFIG[key] = (val === "true");
                                    else { const num = parseFloat(val); if (!isNaN(num)) CONFIG[key] = num; }
                                }
                            }
                        }
                        readNext();
                    }).catch(() => {});
                }
                readNext();
                sendLine("LOG:[Pirates] ESP Bridge Connected!\n");
            }).catch(() => { connecting = false; });
        }

        function flushWrite() {
            if (!bridgeOut || writing || !pendingMsg) return;
            const str = pendingMsg;
            pendingMsg = null;
            writing = true;
            try {
                const utf8 = unescape(encodeURIComponent(str));
                const buf = new Uint8Array(utf8.length);
                for (let i = 0; i < utf8.length; i++) buf[i] = utf8.charCodeAt(i) & 0xFF;
                bridgeOut.write(buf.buffer).then(() => {
                    writing = false;
                    if (pendingMsg) flushWrite();
                }).catch(() => {
                    writing = false;
                    bridgeOut = null;
                });
            } catch (_) {
                writing = false;
                bridgeOut = null;
            }
        }

        function sendLine(msg) {
            if (!bridgeOut) {
                ensureBridge();
                return;
            }
            pendingMsg = msg;
            flushWrite();
        }

        const isDeadFn = new NativeFunction(base.add(0x4391644), "int", ["pointer"]);
        const vPos = Memory.alloc(16);
        const vHead = Memory.alloc(16);
        const vSpFoot = Memory.alloc(16);
        const vSpHead = Memory.alloc(16);
        let lastTick = 0;
        let inTick = false;

        ensureBridge();
        Interceptor.attach(base.add(0x47753B4), { // CameraSystemController.Update
            onEnter(args) {
                if (!CONFIG.ESP_OVERLAY || inTick) return;
                const now = Date.now();
                if (now - lastTick < 33) return;
                lastTick = now;
                inTick = true;
                try {
                    const camSys = args[0];
                    let cam = ptr(0);
                    if (camSys && !camSys.isNull()) {
                        cam = camSys.add(0x38).readPointer();
                    }
                    if (cam.isNull()) cam = getMainCam();
                    if (cam.isNull()) {
                        sendLine("HUD:Pirates | cam=null\nESP:[]\n");
                    } else {
                        const camNative = cam.add(0x10).readPointer();
                        const cw = getCamW(cam);
                        const ch = getCamH(cam);
                        if (!camNative.isNull() && cw > 0 && ch > 0) {
                            const camTr = getTransform(cam);
                            let cx = 0, cy = 0, cz = 0;
                            if (!camTr.isNull()) {
                                const camTrNative = camTr.add(0x10).readPointer();
                                if (!camTrNative.isNull()) {
                                    getPosInjected(camTrNative, vPos);
                                    cx = vPos.readFloat(); cy = vPos.add(4).readFloat(); cz = vPos.add(8).readFloat();
                                }
                            }
                            const esp = [];
                            const tChar = getSystemType("Core.Game.Battle.Character", "GameCharacterController");
                            const tChest = getSystemType("Core.Game.Battle.Location.Generation", "LocationChestController");

                            function pushBox(px, py, pz, hWorld, label, color) {
                                const dist = Math.round(Math.hypot(px - cx, py - cy, pz - cz));
                                if (dist > 300) return false;
                                vPos.writeFloat(px); vPos.add(4).writeFloat(py); vPos.add(8).writeFloat(pz);
                                vHead.writeFloat(px); vHead.add(4).writeFloat(py + hWorld); vHead.add(8).writeFloat(pz);
                                w2sInjected(camNative, vPos, 2, vSpFoot);
                                w2sInjected(camNative, vHead, 2, vSpHead);
                                if (vSpFoot.add(8).readFloat() <= 0.1 || vSpHead.add(8).readFloat() <= 0.1) return false;
                                const nyF = 1.0 - (vSpFoot.add(4).readFloat() / ch);
                                const nyH = 1.0 - (vSpHead.add(4).readFloat() / ch);
                                const nh = Math.max(0.015, Math.abs(nyF - nyH));
                                esp.push({
                                    norm: true,
                                    x: vSpFoot.readFloat() / cw,
                                    y: (nyH + nyF) * 0.5,
                                    w: nh * 0.55,
                                    h: nh,
                                    label: label + " [" + dist + "m]",
                                    color: color
                                });
                                return true;
                            }

                            let uCnt = 0;
                            if (tChar) {
                                const arr = findObjectsOfType(tChar);
                                if (!arr.isNull()) {
                                    const len = Math.min(64, arr.add(0x18).readU32());
                                    for (let i = 0; i < len; i++) {
                                        const obj = arr.add(0x20 + i * 8).readPointer();
                                        if (obj.isNull()) continue;
                                        const model = obj.add(0x70).readPointer();
                                        if (!model.isNull()) {
                                            if (isPlayerModel(model)) continue;
                                            if (isDeadFn(model)) continue;
                                        }
                                        const tr = getTransform(obj);
                                        if (tr.isNull()) continue;
                                        const trNative = tr.add(0x10).readPointer();
                                        if (trNative.isNull()) continue;
                                        getPosInjected(trNative, vPos);
                                        const iconType = obj.add(0x190).readS32();
                                        let label = "Enemy", color = "#EF4444";
                                        if (iconType === 5) { label = "Ally"; color = "#22C55E"; }
                                        else if (iconType === 6) { label = "Monster"; color = "#FACC15"; }
                                        else if (iconType === 2 || iconType === 8 || iconType === 9 || iconType === 10) { label = "Corpse"; color = "#38BDF8"; }
                                        pushBox(vPos.readFloat(), vPos.add(4).readFloat(), vPos.add(8).readFloat(), 1.75, label, color);
                                        uCnt++;
                                    }
                                }
                            }

                            let cCnt = 0;
                            if (tChest) {
                                const arr = findObjectsOfType(tChest);
                                if (!arr.isNull()) {
                                    const len = Math.min(48, arr.add(0x18).readU32());
                                    for (let i = 0; i < len; i++) {
                                        const obj = arr.add(0x20 + i * 8).readPointer();
                                        if (obj.isNull()) continue;
                                        const tr = getTransform(obj);
                                        if (tr.isNull()) continue;
                                        const trNative = tr.add(0x10).readPointer();
                                        if (trNative.isNull()) continue;
                                        getPosInjected(trNative, vPos);
                                        pushBox(vPos.readFloat(), vPos.add(4).readFloat(), vPos.add(8).readFloat(), 1.0, "Chest", "#38BDF8");
                                        cCnt++;
                                    }
                                }
                            }

                            sendLine("HUD:Pirates | Units:" + uCnt + " Chest:" + cCnt + "\nESP:" + JSON.stringify(esp) + "\n");
                        }
                    }
                } catch (e) {
                    sendLine("HUD:Pirates ERR: " + e.message + "\n");
                }
                inTick = false;
            }
        });
    } catch (e) {
        console.log("[Pirates WARN] ESP:", e.message);
    }

    console.log("[Pirates] Mod loaded!");
});
