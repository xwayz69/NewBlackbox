// Free Fire MAX v2.133.1 (com.dts.freefiremax) - Frida Script (ARM64)
// Zero-Hook & Thread-Safe ESP + Skeleton + Draw Zone (FOV) + Aim Assist + Skip Knock/Dead
// Generated from /storage/emulated/0/Documents/com.dts.freefiremax_2.133.1.cs

const CONFIG = {
    ESP_OVERLAY: true,          // Stream live ESP + W2S ke FridaOverlayManager
    ESP_PLAYER: true,           // Enemy Box, Name, HP & Distance
    ESP_PLAYER_SKELETON: true,  // Player Skeleton Bone
    ESP_SHOW_TEAMMATE: false,   // true = tampilkan teman satu tim (hijau)
    ESP_MAX_DISTANCE: 300,      // Jarak maksimal ESP (meter)
    AIM_ASSIST: true,           // Aim Assist ke Enemy terdekat di dalam Draw Zone
    AIM_SKIP_KNOCKED: true,     // true = lewati player yang knock (tidak di-aim)
    AIM_FOV: 0.16,              // Radius Draw Zone FOV (0.05 - 1.00)
    AIM_MAX_DISTANCE: 200,      // Jarak maksimal Aim Assist (meter)
    AIM_SMOOTH: 0.45            // Kehalusan lock (0.05 = halus, 1.00 = snap)
};

function waitForModule(name, cb) {
    const mod = Process.findModuleByName(name);
    if (mod) {
        cb(mod.base);
        return;
    }
    const timer = setInterval(() => {
        const m = Process.findModuleByName(name);
        if (m) {
            clearInterval(timer);
            cb(m.base);
        }
    }, 300);
}

function safeRun(label, fn) {
    try {
        fn();
        console.log("[FFMax] " + label + " ON");
    } catch (e) {
        console.log("[FFMax ERR] " + label + ": " + (e.stack || e.message));
    }
}

waitForModule("libil2cpp.so", (base) => {
    console.log("[FFMax] libil2cpp.so base (Zero-Hook Safe):", base);

    if (CONFIG.ESP_OVERLAY) {
        safeRun("ESP + Skeleton + DrawZone AimAssist", () => {
            const currentMatchFn = new NativeFunction(base.add(0x75EBD88), "pointer", []);
            const getMainCam = new NativeFunction(base.add(0xA0C9ACC), "pointer", []);
            const w2sInjected = new NativeFunction(base.add(0xA0C9490), "void", ["pointer", "pointer", "int", "pointer"]);
            const getCamPixelW = new NativeFunction(base.add(0xA0C8F54), "int", ["pointer"]);
            const getCamPixelH = new NativeFunction(base.add(0xA0C8F90), "int", ["pointer"]);
            const getTransform = new NativeFunction(base.add(0xA1116F8), "pointer", ["pointer"]);
            const getPosInjected = new NativeFunction(base.add(0xA11FC4C), "void", ["pointer", "pointer"]);
            const getCompInChildren = new NativeFunction(base.add(0xA111AA8), "pointer", ["pointer", "pointer"]);
            const getBoneTransform = new NativeFunction(base.add(0xA0AFB74), "pointer", ["pointer", "int"]);
            const lookRotationInjected = new NativeFunction(base.add(0xA107704), "void", ["pointer", "pointer", "pointer"]);

            // COW.GamePlay.Player getters
            const isLocalPlayerFn = new NativeFunction(base.add(0x6FE2244), "int", ["pointer"]);
            const isLocalTeammateFn = new NativeFunction(base.add(0x7032608), "int", ["pointer", "int"]);
            const isDieingFn = new NativeFunction(base.add(0x7000800), "int", ["pointer"]);
            const getCurHpFn = new NativeFunction(base.add(0x707E2E4), "int", ["pointer"]);
            const getMaxHpFn = new NativeFunction(base.add(0x6FF81B8), "int", ["pointer"]);
            const getNickNameFn = new NativeFunction(base.add(0x7012AD4), "pointer", ["pointer"]);
            const getHeadTfFn = new NativeFunction(base.add(0x7099FBC), "pointer", ["pointer"]);

            // IL2CPP helpers (Frida 16 & 17 compatible)
            let il2cppAttached = false;
            const il2cppMod = Process.getModuleByName("libil2cpp.so");
            const expDomainGet = il2cppMod.findExportByName("il2cpp_domain_get");
            const expThreadAttach = il2cppMod.findExportByName("il2cpp_thread_attach");
            const expDomainAssemblies = il2cppMod.findExportByName("il2cpp_domain_get_assemblies");
            const expAsmImage = il2cppMod.findExportByName("il2cpp_assembly_get_image");
            const expImageName = il2cppMod.findExportByName("il2cpp_image_get_name");
            const expClassFromName = il2cppMod.findExportByName("il2cpp_class_from_name");
            const expClassGetType = il2cppMod.findExportByName("il2cpp_class_get_type");
            const expTypeGetObj = il2cppMod.findExportByName("il2cpp_type_get_object");

            const il2cppDomainGet = expDomainGet ? new NativeFunction(expDomainGet, "pointer", []) : null;
            const il2cppThreadAttach = expThreadAttach ? new NativeFunction(expThreadAttach, "pointer", ["pointer"]) : null;
            const il2cppDomainAssemblies = expDomainAssemblies ? new NativeFunction(expDomainAssemblies, "pointer", ["pointer", "pointer"]) : null;
            const il2cppAsmImage = expAsmImage ? new NativeFunction(expAsmImage, "pointer", ["pointer"]) : null;
            const il2cppImageName = expImageName ? new NativeFunction(expImageName, "pointer", ["pointer"]) : null;
            const il2cppClassFromName = expClassFromName ? new NativeFunction(expClassFromName, "pointer", ["pointer", "pointer", "pointer"]) : null;
            const il2cppClassGetType = expClassGetType ? new NativeFunction(expClassGetType, "pointer", ["pointer"]) : null;
            const il2cppTypeGetObj = expTypeGetObj ? new NativeFunction(expTypeGetObj, "pointer", ["pointer"]) : null;

            function ensureIl2cppThread() {
                if (il2cppAttached || !il2cppDomainGet || !il2cppThreadAttach) return;
                try {
                    const dom = il2cppDomainGet();
                    if (!dom.isNull()) {
                        il2cppThreadAttach(dom);
                        il2cppAttached = true;
                    }
                } catch (_) {}
            }

            let animKlass = null;
            function getAnimatorType() {
                if (!il2cppDomainGet || !il2cppDomainAssemblies || !il2cppAsmImage || !il2cppImageName ||
                    !il2cppClassFromName || !il2cppClassGetType || !il2cppTypeGetObj) return null;
                try {
                    if (!animKlass) {
                        const dom = il2cppDomainGet();
                        const countBuf = Memory.alloc(8);
                        const asms = il2cppDomainAssemblies(dom, countBuf);
                        const count = countBuf.readU32();
                        for (let i = 0; i < count; i++) {
                            const img = il2cppAsmImage(asms.add(i * 8).readPointer());
                            const name = il2cppImageName(img).readCString();
                            if (name && name.indexOf("UnityEngine.AnimationModule.dll") !== -1) {
                                animKlass = il2cppClassFromName(
                                    img,
                                    Memory.allocUtf8String("UnityEngine"),
                                    Memory.allocUtf8String("Animator")
                                );
                                break;
                            }
                        }
                    }
                    if (!animKlass || animKlass.isNull()) return null;
                    const typeObj = il2cppTypeGetObj(il2cppClassGetType(animKlass));
                    return typeObj.isNull() ? null : typeObj;
                } catch (_) {}
                return null;
            }

            const animCache = new Map();
            function getPlayerAnimator(playerPtr) {
                const key = playerPtr.toString();
                if (animCache.has(key)) return animCache.get(key);
                const animType = getAnimatorType();
                if (!animType) return null;
                const anim = getCompInChildren(playerPtr, animType);
                if (!anim.isNull()) {
                    animCache.set(key, anim);
                    return anim;
                }
                return null;
            }

            function readIl2cppStr(strPtr) {
                try {
                    if (!strPtr || strPtr.isNull()) return "";
                    const len = strPtr.add(0x10).readS32();
                    if (len <= 0 || len > 64) return "";
                    return strPtr.add(0x14).readUtf16String(len);
                } catch (_) {
                    return "";
                }
            }

            function readListPtrs(listPtr, outArr, maxCount) {
                try {
                    if (!listPtr || listPtr.isNull()) return;
                    const items = listPtr.add(0x10).readPointer();
                    const size = listPtr.add(0x18).readS32();
                    if (items.isNull() || size <= 0 || size > 200) return;
                    const limit = Math.min(size, maxCount);
                    for (let i = 0; i < limit; i++) {
                        const obj = items.add(0x20 + i * 8).readPointer();
                        if (!obj.isNull()) outArr.push(obj);
                    }
                } catch (_) {}
            }

            const tmpVec = Memory.alloc(12);
            const scrVec = Memory.alloc(12);
            const fwdVec = Memory.alloc(12);
            const upVec = Memory.alloc(12);
            upVec.writeFloat(0.0);
            upVec.add(4).writeFloat(1.0);
            upVec.add(8).writeFloat(0.0);
            const quatBuf = Memory.alloc(16);

            function getWorldPos(comp) {
                const tr = getTransform(comp);
                if (tr.isNull()) return null;
                getPosInjected(tr, tmpVec);
                return {
                    x: tmpVec.readFloat(),
                    y: tmpVec.add(4).readFloat(),
                    z: tmpVec.add(8).readFloat()
                };
            }

            function getTransformPos(tr) {
                if (!tr || tr.isNull()) return null;
                getPosInjected(tr, tmpVec);
                return {
                    x: tmpVec.readFloat(),
                    y: tmpVec.add(4).readFloat(),
                    z: tmpVec.add(8).readFloat()
                };
            }

            function w2s(cam, wx, wy, wz, sw, sh) {
                tmpVec.writeFloat(wx);
                tmpVec.add(4).writeFloat(wy);
                tmpVec.add(8).writeFloat(wz);
                w2sInjected(cam, tmpVec, 2, scrVec);
                const sx = scrVec.readFloat();
                const sy = scrVec.add(4).readFloat();
                const sz = scrVec.add(8).readFloat();
                if (sz <= 0.1) return null;
                const ay = sh - sy;
                if (sx < -100 || sx > sw + 100 || ay < -100 || ay > sh + 100) return null;
                return { x: sx, y: ay, z: sz };
            }

            function r4(v) {
                return Math.round(v * 10000) / 10000;
            }

            const BONE_IDS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18];
            const BONE_PAIRS = [
                [10, 9], [9, 8], [8, 7], [7, 0],
                [9, 11], [11, 13], [13, 15], [15, 17],
                [9, 12], [12, 14], [14, 16], [16, 18],
                [0, 1], [1, 3], [3, 5],
                [0, 2], [2, 4], [4, 6]
            ];

            function getPlayerSkeletonBones(playerPtr, cam, sw, sh) {
                try {
                    const anim = getPlayerAnimator(playerPtr);
                    if (!anim || anim.isNull()) return null;
                    const headTr = getBoneTransform(anim, 10);
                    if (headTr.isNull()) return null;

                    const boneScreen = {};
                    getPosInjected(headTr, tmpVec);
                    const hp = w2s(cam, tmpVec.readFloat(), tmpVec.add(4).readFloat(), tmpVec.add(8).readFloat(), sw, sh);
                    if (hp) boneScreen[10] = hp;

                    for (let i = 0; i < BONE_IDS.length; i++) {
                        const bid = BONE_IDS[i];
                        if (bid === 10) continue;
                        const bTr = getBoneTransform(anim, bid);
                        if (bTr.isNull()) continue;
                        getPosInjected(bTr, tmpVec);
                        const p = w2s(cam, tmpVec.readFloat(), tmpVec.add(4).readFloat(), tmpVec.add(8).readFloat(), sw, sh);
                        if (p) boneScreen[bid] = p;
                    }
                    const flat = [];
                    for (let i = 0; i < BONE_PAIRS.length; i++) {
                        const a = boneScreen[BONE_PAIRS[i][0]];
                        const b = boneScreen[BONE_PAIRS[i][1]];
                        if (a && b) {
                            flat.push(r4(a.x / sw), r4(a.y / sh), r4(b.x / sw), r4(b.y / sh));
                        }
                    }
                    return flat.length >= 4 ? flat : null;
                } catch (_) {
                    return null;
                }
            }

            function isPlayerKnocked(p) {
                try {
                    if (isDieingFn(p) !== 0) return true;
                    if (p.add(0x1270).readU8() !== 0) return true; // IsKnockedDownBleed
                    if (p.add(0x1271).readU8() !== 0) return true; // IsKnockDownBleedingFromGS
                    if (p.add(0xB0).readU8() !== 0) return true;   // IsFrozenKnockDown
                } catch (_) {}
                return false;
            }

            // Socket Bridge to FridaOverlayManager
            let bridgeConn = null;
            let bridgeOut = null;
            let connecting = false;
            let writing = false;
            let pendingMsg = null;
            function ensureBridge() {
                if (bridgeOut || connecting) return;
                connecting = true;
                Socket.connect({ host: "127.0.0.1", port: 27052 }).then((conn) => {
                    bridgeConn = conn;
                    bridgeOut = conn.output;
                    connecting = false;
                    writing = false;
                    console.log("[FFMax] ESP Bridge Connected!");
                }).catch(() => {
                    bridgeConn = null;
                    bridgeOut = null;
                    connecting = false;
                    writing = false;
                });
            }
            function flushWrite() {
                if (!bridgeOut || writing || !pendingMsg) return;
                const str = pendingMsg;
                pendingMsg = null;
                writing = true;
                const buf = new Uint8Array(str.length);
                for (let i = 0; i < str.length; i++) {
                    buf[i] = str.charCodeAt(i) & 0xFF;
                }
                bridgeOut.write(buf.buffer).then(() => {
                    writing = false;
                    if (pendingMsg) flushWrite();
                }).catch((e) => {
                    writing = false;
                    bridgeConn = null;
                    bridgeOut = null;
                    console.log("[FFMax WARN] Bridge write err: " + e.message);
                });
            }
            function sendLine(str) {
                if (!bridgeOut) {
                    ensureBridge();
                    return;
                }
                pendingMsg = str;
                flushWrite();
            }

            ensureBridge();
            let lastCamKey = "";
            let lastErrLog = 0;
            let lastCountLog = 0;
            let lastSentFov = -1;
            let lastSentHud = "";

            setInterval(() => {
                try {
                    ensureIl2cppThread();
                    const now = Date.now();
                    const cam = getMainCam();
                    if (cam.isNull()) {
                        if (lastCamKey !== "") {
                            lastCamKey = "";
                            animCache.clear();
                            lastSentFov = -1;
                            lastSentHud = "";
                        }
                        sendLine("HUD:FFMax | Menunggu Match...\nFOV:0\nESP:[]\n");
                        return;
                    }
                    const camKey = cam.toString();
                    if (camKey !== lastCamKey) {
                        lastCamKey = camKey;
                        animCache.clear();
                        lastSentFov = -1;
                        lastSentHud = "";
                    }

                    const match = currentMatchFn();
                    if (match.isNull()) {
                        sendLine("HUD:FFMax | Lobby...\nFOV:0\nESP:[]\n");
                        return;
                    }

                    const sw = getCamPixelW(cam);
                    const sh = getCamPixelH(cam);
                    if (sw <= 0 || sh <= 0) return;

                    let localPlayer = null;
                    let localPos = null;
                    try {
                        const lp = match.add(0xD8).readPointer();
                        if (!lp.isNull()) {
                            localPlayer = lp;
                            localPos = getWorldPos(lp);
                        }
                    } catch (_) {}

                    const playerList = [];
                    try { readListPtrs(match.add(0x158).readPointer(), playerList, 64); } catch (_) {}
                    if (playerList.length === 0) {
                        try { readListPtrs(match.add(0x160).readPointer(), playerList, 64); } catch (_) {}
                    }

                    if (!localPos && playerList.length > 0) {
                        for (let i = 0; i < playerList.length; i++) {
                            try {
                                if (isLocalPlayerFn(playerList[i]) !== 0) {
                                    localPlayer = playerList[i];
                                    localPos = getWorldPos(localPlayer);
                                    break;
                                }
                            } catch (_) {}
                        }
                    }

                    function distToLocal(pos) {
                        if (!localPos || !pos) return -1;
                        const dx = pos.x - localPos.x;
                        const dy = pos.y - localPos.y;
                        const dz = pos.z - localPos.z;
                        return Math.sqrt(dx * dx + dy * dy + dz * dz);
                    }

                    const camPos = CONFIG.AIM_ASSIST ? getWorldPos(cam) : null;
                    const fovPx = CONFIG.AIM_FOV * sh;
                    let bestWorldDist = Infinity;
                    let bestAimPos = null;

                    const esp = [];
                    let enemyCount = 0;

                    for (let i = 0; i < playerList.length; i++) {
                        try {
                            const p = playerList[i];
                            if (isLocalPlayerFn(p) !== 0) continue;

                            // Skip dead body (HP <= 0)
                            const hp = getCurHpFn(p);
                            if (hp <= 0) continue;

                            const knocked = isPlayerKnocked(p);
                            const isMate = isLocalTeammateFn(p, 0) !== 0;
                            if (isMate && !CONFIG.ESP_SHOW_TEAMMATE) continue;

                            const pos = getWorldPos(p);
                            if (!pos) continue;
                            const dist = distToLocal(pos);

                            const headTf = getHeadTfFn(p);
                            const headWorld = getTransformPos(headTf) || { x: pos.x, y: pos.y + 1.55, z: pos.z };

                            // Aim Assist: skip teammate & skip knocked when AIM_SKIP_KNOCKED is true
                            if (!isMate && !(CONFIG.AIM_SKIP_KNOCKED && knocked) &&
                                CONFIG.AIM_ASSIST && camPos && (dist < 0 || dist <= CONFIG.AIM_MAX_DISTANCE)) {
                                const aimWorld = { x: headWorld.x, y: headWorld.y - 0.25, z: headWorld.z };
                                const aimScr = w2s(cam, aimWorld.x, aimWorld.y, aimWorld.z, sw, sh);
                                if (aimScr) {
                                    const sd = Math.hypot(aimScr.x - sw * 0.5, aimScr.y - sh * 0.5);
                                    if (sd <= fovPx) {
                                        const wDist = dist >= 0 ? dist : 9999;
                                        if (wDist < bestWorldDist) {
                                            bestWorldDist = wDist;
                                            bestAimPos = aimWorld;
                                        }
                                    }
                                }
                            }

                            if (!CONFIG.ESP_PLAYER || (dist >= 0 && dist > CONFIG.ESP_MAX_DISTANCE)) continue;
                            if (!isMate) enemyCount++;

                            const feet = w2s(cam, pos.x, pos.y, pos.z, sw, sh);
                            const head = w2s(cam, headWorld.x, headWorld.y + 0.2, headWorld.z, sw, sh);
                            if (!feet || !head) continue;

                            const boxH = Math.max(22, Math.abs(feet.y - head.y));
                            const boxW = boxH * 0.52;
                            const cx = (feet.x + head.x) * 0.5;
                            const cy = (feet.y + head.y) * 0.5;

                            const maxHp = getMaxHpFn(p);
                            const hpStr = maxHp > 0 ? (" " + hp + "/" + maxHp) : "";
                            let pName = readIl2cppStr(getNickNameFn(p));
                            if (!pName) pName = isMate ? "Team" : "Enemy";
                            const knockTag = knocked ? " [KNOCK]" : "";
                            const dStr = dist >= 0 ? (" [" + Math.round(dist) + "m]") : "";

                            const entry = {
                                norm: true,
                                x: r4(cx / sw),
                                y: r4(cy / sh),
                                w: r4(boxW / sw),
                                h: r4(boxH / sh),
                                label: pName + knockTag + hpStr + dStr,
                                color: isMate ? "#22C55E" : (knocked ? "#FACC15" : "#EF4444")
                            };
                            if (CONFIG.ESP_PLAYER_SKELETON && !knocked) {
                                const bones = getPlayerSkeletonBones(p, cam, sw, sh);
                                if (bones) entry.bones = bones;
                            }
                            esp.push(entry);
                        } catch (_) {}
                    }

                    // Thread-safe Aim Assist: write m_CurrentAimRotation (0x1AA4) directly without calling SetAimRotation off-thread
                    if (CONFIG.AIM_ASSIST && bestAimPos && localPlayer && camPos) {
                        try {
                            const dx = bestAimPos.x - camPos.x;
                            const dy = bestAimPos.y - camPos.y;
                            const dz = bestAimPos.z - camPos.z;
                            const len = Math.sqrt(dx * dx + dy * dy + dz * dz);
                            if (len > 0.1) {
                                fwdVec.writeFloat(dx / len);
                                fwdVec.add(4).writeFloat(dy / len);
                                fwdVec.add(8).writeFloat(dz / len);
                                lookRotationInjected(fwdVec, upVec, quatBuf);
                                const tx = quatBuf.readFloat();
                                const ty = quatBuf.add(4).readFloat();
                                const tz = quatBuf.add(8).readFloat();
                                const tw = quatBuf.add(12).readFloat();

                                const cx = localPlayer.add(0x1AA4).readFloat();
                                const cy = localPlayer.add(0x1AA8).readFloat();
                                const cz = localPlayer.add(0x1AAC).readFloat();
                                const cw = localPlayer.add(0x1AB0).readFloat();
                                const dot = cx * tx + cy * ty + cz * tz + cw * tw;
                                const sign = dot < 0 ? -1 : 1;
                                const sm = Math.max(0.05, Math.min(1.0, CONFIG.AIM_SMOOTH));
                                const rx = cx + (tx * sign - cx) * sm;
                                const ry = cy + (ty * sign - cy) * sm;
                                const rz = cz + (tz * sign - cz) * sm;
                                const rw = cw + (tw * sign - cw) * sm;
                                const qLen = Math.sqrt(rx * rx + ry * ry + rz * rz + rw * rw) || 1;
                                localPlayer.add(0x1AA4).writeFloat(rx / qLen);
                                localPlayer.add(0x1AA8).writeFloat(ry / qLen);
                                localPlayer.add(0x1AAC).writeFloat(rz / qLen);
                                localPlayer.add(0x1AB0).writeFloat(rw / qLen);
                            }
                        } catch (_) {}
                    }

                    const curFov = CONFIG.AIM_ASSIST ? CONFIG.AIM_FOV : 0;
                    const curHud = "FFMax | P:" + playerList.length + " Enemy:" + enemyCount + " | W2S:" + esp.length;
                    let pkt = "";
                    if (curFov !== lastSentFov) {
                        lastSentFov = curFov;
                        pkt += "FOV:" + curFov + "\n";
                    }
                    if (curHud !== lastSentHud) {
                        lastSentHud = curHud;
                        pkt += "HUD:" + curHud + "\n";
                    }
                    pkt += "ESP:" + JSON.stringify(esp) + "\n";
                    sendLine(pkt);

                    if (now - lastCountLog > 2500) {
                        lastCountLog = now;
                        console.log("[FFMax ESP] " + curHud);
                    }
                } catch (e) {
                    const t = Date.now();
                    if (t - lastErrLog > 3000) {
                        lastErrLog = t;
                        console.log("[FFMax ESP ERR] " + (e.stack || e.message));
                    }
                }
            }, 33);
        });
    }
});
