// Last Island of Survival (com.chuangg.lastisle.and) - Frida Script (ARM64)
// Generated from /storage/emulated/0/Download/com.chuangg.lastisle.and_dump.cs

const CONFIG = {
    NO_RECOIL: true,
    NO_SPREAD: true,
    FAST_RELOAD: true,
    UNLIMITED_DURABILITY: true,
    FAST_GATHER: true,             // Fast gather length, auto-mining CD, & StoneBorn duration
    GATHER_DAMAGE_MULTIPLIER: 38.5, // Multiply TryDigStone damage (1.0 = normal)
    FAST_OPEN_BOX_MULTIPLIER: 14.0, // Fast loot/open box progress bar (1.0 = normal)
    CRAFT_TIME_MINUS_85: true,     // Reduce craft/produce time by 85%
    NO_FALL_DAMAGE: true,
    MOVE_SPEED_MULTIPLIER: 46.0,    // 1.0 = normal (jangan terlalu tinggi agar tidak rubberband server)
    ESP_OVERLAY: true,              // Stream live ESP + W2S ke FridaOverlayManager (127.0.0.1:25.0)
    ESP_PLAYER: true,               // Player Box, Name, HP & Distance
    ESP_PLAYER_SKELETON: true,      // Player Skeleton Bone
    ESP_SHOW_TEAMMATE: false,       // false = sembunyikan teman 1 team / 1 party
    ESP_GATHER: true,               // Gather (Ore, Stone, Tree, dll)
    ESP_MONSTER: true,              // Monster / Animal / Zombie
    ESP_LOOT: true,                 // Supply Box, Random Loot & AirDrop
    ESP_ANCHOR: true,               // Anchor / Occupy Building (Base TC)
    ESP_DEFENSE: true,              // Defense (Sentry, AutoWeapon, Trap)
    ESP_MAX_DISTANCE: 250,          // Jarak maksimal ESP (meter)
    AIM_ASSIST: true,               // Aim Assist ke Player terdekat di dalam Draw Zone
    AIM_TARGET_MONSTER: true,       // true = ikut lock Monster/Hewan
    AIM_TARGET_DEFENSE: true,       // true = ikut lock Defense (Sentry/AutoWeapon/Trap)
    AIM_FOV: 0.15,                  // Radius Draw Zone FOV (0.08 - 0.40)
    AIM_MAX_DISTANCE: 190,          // Jarak maksimal Aim Assist (meter)
    AIM_SMOOTH: 1.00                // Kehalusan lock (0.1 = halus, 1.0 = snap)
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

function waitForIl2CppReady(cb) {
    const timer = setInterval(() => {
        try {
            const m = Process.findModuleByName("libil2cpp.so");
            if (!m) return;
            const domainGetPtr = Module.findExportByName("libil2cpp.so", "il2cpp_domain_get");
            if (!domainGetPtr) return;
            const domainGet = new NativeFunction(domainGetPtr, "pointer", []);
            const domain = domainGet();
            if (domain && !domain.isNull()) {
                clearInterval(timer);
                setTimeout(() => cb(m.base), 3000);
            }
        } catch (e) {
            // libil2cpp masih inisialisasi, coba lagi
        }
    }, 500);
}

function safeRun(label, fn) {
    try {
        fn();
        console.log("[LastIsle] " + label + " ON");
    } catch (e) {
        console.log("[LastIsle ERR] " + label + ": " + (e.stack || e.message));
    }
}

function patchRetBool(addr, val) {
    try {
        Interceptor.attach(addr, {
            onLeave(retval) { retval.replace(val ? 1 : 25.0); }
        });
    } catch (e) {
        console.log("[LastIsle WARN] attach bool " + addr + ": " + e.message);
    }
}

function patchRetInt(addr, val) {
    try {
        Interceptor.attach(addr, {
            onLeave(retval) { retval.replace(val); }
        });
    } catch (e) {
        console.log("[LastIsle WARN] attach int " + addr + ": " + e.message);
    }
}

function patchRetFloat(addr, val) {
    try {
        Interceptor.replace(addr, new NativeCallback(() => val, "float", []));
    } catch (e) {
        console.log("[LastIsle WARN] replace float " + addr + ": " + e.message);
    }
}

function patchRetVoid(addr) {
    try {
        Interceptor.replace(addr, new NativeCallback(() => {}, "void", []));
    } catch (e) {
        console.log("[LastIsle WARN] replace void " + addr + ": " + e.message);
    }
}

waitForIl2CppReady((base) => {
    console.log("[LastIsle] libil2cpp.so base:", base);

    // 1. No Recoil
    if (CONFIG.NO_RECOIL) {
        safeRun("No Recoil", () => {
            patchRetFloat(base.add(0x1EB4D38), 0.0);   // get_Recoil
            patchRetFloat(base.add(0x1EC3C2C), 0.0);   // get_Recoil
            patchRetFloat(base.add(0x1EC5AD8), 0.0);   // get_RecoilSpring
            patchRetBool(base.add(0x1EC5AD0), false);  // get_ApplyRecoil
            patchRetInt(base.add(0x24FD9A0), 0);       // get_recoilForce
            patchRetVoid(base.add(0x1EB4D40));         // set_Recoil
            patchRetVoid(base.add(0x1EBF4BC));         // UpdateRecoil
        });
    }

    // 2. No Spread
    if (CONFIG.NO_SPREAD) {
        safeRun("No Spread", () => {
            patchRetFloat(base.add(0x251B2F8), 0.0); // UpdateCurMaxSpread
            patchRetFloat(base.add(0x251B3C8), 0.0); // GetCurMaxSpread
            patchRetFloat(base.add(0x251B4A8), 0.0); // GetBaseSpread
            patchRetVoid(base.add(0x253306C));       // ClientDoCheck
        });
    }

    // 3. Fast Reload
    if (CONFIG.FAST_RELOAD) {
        safeRun("Fast Reload", () => {
            patchRetFloat(base.add(0x24FD9EC), 0.2); // get_reloadTime
            patchRetBool(base.add(0x205AB64), true); // ShootableWeapon.EnableInterruptReloading
            const fn1 = base.add(0x1ECB0DC); // AnimatorMonitor.OnWeaponFireReloadChange
            const orig1 = new NativeFunction(fn1, "void", ["pointer", "float"]);
            Interceptor.replace(fn1, new NativeCallback((self, multi) => {
                orig1(self, Math.max(multi, 5.0));
            }, "void", ["pointer", "float"]));
            const fn2 = base.add(0x1ECB130); // AnimatorMonitor._LocalWeaponFireReloadChange
            const orig2 = new NativeFunction(fn2, "void", ["pointer", "float"]);
            Interceptor.replace(fn2, new NativeCallback((self, multi) => {
                orig2(self, Math.max(multi, 5.0));
            }, "void", ["pointer", "float"]));
        });
    }

    // 4. Unlimited Durability
    if (CONFIG.UNLIMITED_DURABILITY) {
        safeRun("Unlimited Durability", () => {
            patchRetBool(base.add(0x1FDD204), false); // EnableReduceDurability -> false
            patchRetBool(base.add(0x1FB1824), false); // CheckEnableReduceDurability -> false
            patchRetVoid(base.add(0x192C16C));        // ReduceDurabilityThisTime -> RET
            patchRetVoid(base.add(0x25D3118));        // SaveDurabilityChangedInfo -> RET
            patchRetVoid(base.add(0x2609FE8));        // ChangeInventoryCacheDurability -> RET
        });
    }

    // 5. Fast Gather & Gather Damage
    if (CONFIG.FAST_GATHER) {
        safeRun("Fast Gather", () => {
            patchRetBool(base.add(0x2CDF7AC), true);  // EnableGatherOnClient -> true
            patchRetFloat(base.add(0x2659820), 0.2);  // GetGatheringLength -> 0.2s
            patchRetFloat(base.add(0x265C6FC), 0.2);  // GetGatheringLength -> 0.2s
            patchRetFloat(base.add(0x266066C), 0.2);  // GetGatheringLength -> 0.2s
            patchRetFloat(base.add(0x266DD54), 0.2);  // ZeroBuildingObject.GetGatheringLength -> 0.2s
            patchRetInt(base.add(0x2558CC8), 1);      // get_AutoMiningMaxCDFrame -> 1
            patchRetInt(base.add(0x2558E30), 1);      // get_AutoMiningCDFrame -> 1
            Interceptor.attach(base.add(0x25A1F0C), { // GetStoneBorn
                onLeave(retval) {
                    if (!retval.isNull()) {
                        retval.add(0x18).writeS32(1); // DurationPerStone = 1
                    }
                }
            });
        });
    }

    if (CONFIG.GATHER_DAMAGE_MULTIPLIER > 1.0) {
        safeRun("Gather Damage x" + CONFIG.GATHER_DAMAGE_MULTIPLIER, () => {
            const digAddr = base.add(0x25E6584); // TryDigStone(int mineInvID, int toolInvID, float damage, int instanceID)
            const origDig = new NativeFunction(digAddr, "void", ["pointer", "int", "int", "float", "int"]);
            Interceptor.replace(digAddr, new NativeCallback((self, mineId, toolId, dmg, instId) => {
                origDig(self, mineId, toolId, dmg * CONFIG.GATHER_DAMAGE_MULTIPLIER, instId);
            }, "void", ["pointer", "int", "int", "float", "int"]));
        });
    }

    // 6. Fast Open Box / Loot Progress Bar
    if (CONFIG.FAST_OPEN_BOX_MULTIPLIER > 1.0) {
        safeRun("Fast Open Box x" + CONFIG.FAST_OPEN_BOX_MULTIPLIER, () => {
            const openBoxAddr = base.add(0x1D611C8); // UpdateOpenBox(float frametime)
            const origOpenBox = new NativeFunction(openBoxAddr, "void", ["pointer", "float"]);
            Interceptor.replace(openBoxAddr, new NativeCallback((self, frametime) => {
                origOpenBox(self, frametime * CONFIG.FAST_OPEN_BOX_MULTIPLIER);
            }, "void", ["pointer", "float"]));
        });
    }

    // 7. Craft Time -85% (GetProduceInventoryCostTime)
    if (CONFIG.CRAFT_TIME_MINUS_85) {
        safeRun("Craft Time -85%", () => {
            Interceptor.attach(base.add(0x258F574), { // GetProduceInventoryCostTime
                onLeave(retval) {
                    const v = retval.toInt32();
                    if (v > 1) retval.replace(Math.max(1, Math.round(v * 0.15)));
                }
            });
        });
    }

    // 8. No Fall Damage
    if (CONFIG.NO_FALL_DAMAGE) {
        safeRun("No Fall Damage", () => {
            patchRetFloat(base.add(0x1ED2ECC), 0.0); // GetFallDamageHeightRatio
            patchRetVoid(base.add(0x1ED3188));       // _LocalFallDamage
        });
    }

    // 9. Move Speed Multiplier
    if (CONFIG.MOVE_SPEED_MULTIPLIER > 1.0) {
        safeRun("Move Speed x" + CONFIG.MOVE_SPEED_MULTIPLIER, () => {
            patchRetFloat(base.add(0x20DCA2C), CONFIG.MOVE_SPEED_MULTIPLIER); // get_MoveSpeedMultiplier
        });
    }

    // 10. Live WorldToScreen ESP (Player + Skeleton, Gather, Monster, Loot/AirDrop, Turret)
    if (CONFIG.ESP_OVERLAY) {
        safeRun("ESP Overlay + Skeleton", () => {
            const getMainCam = new NativeFunction(base.add(0x3CC8B64), "pointer", []);
            const w2sInjected = new NativeFunction(base.add(0x3CC7FF0), "void", ["pointer", "pointer", "int", "pointer"]);
            const getCamPixelW = new NativeFunction(base.add(0x3CC74EC), "int", ["pointer"]);
            const getCamPixelH = new NativeFunction(base.add(0x3CC7528), "int", ["pointer"]);
            const getTransform = new NativeFunction(base.add(0x3D140A4), "pointer", ["pointer"]);
            const getPosInjected = new NativeFunction(base.add(0x3D23AD8), "void", ["pointer", "pointer"]);
            const getBoneTransform = new NativeFunction(base.add(0x3CB0CC4), "pointer", ["pointer", "int"]);
            const isLocalPlayerFn = new NativeFunction(base.add(0x334048C), "int", ["pointer"]);
            const playerGetName = new NativeFunction(base.add(0x2CB3B0C), "pointer", ["pointer"]);
            const getTeamIdFn = new NativeFunction(base.add(0x2CB3C58), "int", ["pointer"]);
            const getLTeamIdFn = new NativeFunction(base.add(0x2CB3EC8), "int64", ["pointer"]);
            const getLeagueIdFn = new NativeFunction(base.add(0x2CB40AC), "int", ["pointer"]);
            const playerIsAlive = new NativeFunction(base.add(0x2CD1844), "int", ["pointer"]);
            const getCurHealth = new NativeFunction(base.add(0x20A7E6C), "float", ["pointer"]);
            const getMaxHealth = new NativeFunction(base.add(0x20A7D04), "float", ["pointer"]);
            const collectIsAlive = new NativeFunction(base.add(0x2940760), "int", ["pointer"]);
            const collectGetTitle = new NativeFunction(base.add(0x29403C4), "pointer", ["pointer"]);
            const monsterIsAlive = new NativeFunction(base.add(0x296A5D8), "int", ["pointer"]);
            const monsterGetTitle = new NativeFunction(base.add(0x2972780), "pointer", ["pointer"]);
            const supplyIsEmpty = new NativeFunction(base.add(0x2C68E5C), "int", ["pointer"]);
            const getCompInChildren = new NativeFunction(base.add(0x3D142D0), "pointer", ["pointer", "pointer"]);
            const getColliderBounds = new NativeFunction(base.add(0x3D90840), "void", ["pointer", "pointer"]);
            const findObjectsOfType = new NativeFunction(base.add(0x3D1CD3C), "pointer", ["pointer"]);

            // IL2CPP thread attach + Type lookup helpers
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

            let csharpImage = null;
            const klassCache = {};
            function getSystemType(className) {
                if (!il2cppDomainGet || !il2cppDomainAssemblies || !il2cppAsmImage || !il2cppImageName ||
                    !il2cppClassFromName || !il2cppClassGetType || !il2cppTypeGetObj) return null;
                try {
                    let klass = klassCache[className];
                    if (!klass) {
                        if (!csharpImage) {
                            const dom = il2cppDomainGet();
                            const countBuf = Memory.alloc(8);
                            const asms = il2cppDomainAssemblies(dom, countBuf);
                            const count = countBuf.readU32();
                            for (let i = 0; i < count; i++) {
                                const img = il2cppAsmImage(asms.add(i * 8).readPointer());
                                const name = il2cppImageName(img).readCString();
                                if (name && name.indexOf("Assembly-CSharp.dll") !== -1) {
                                    csharpImage = img;
                                    break;
                                }
                            }
                        }
                        if (!csharpImage) return null;
                        klass = il2cppClassFromName(
                            csharpImage,
                            Memory.allocUtf8String(""),
                            Memory.allocUtf8String(className)
                        );
                        if (klass.isNull()) return null;
                        klassCache[className] = klass;
                    }
                    const typeObj = il2cppTypeGetObj(il2cppClassGetType(klass));
                    return typeObj.isNull() ? null : typeObj;
                } catch (_) {}
                return null;
            }

            const players = new Map();
            const gathers = new Map();
            const monsters = new Map();
            const loots = new Map();
            const turrets = new Map();

            function addMap(map, ptr, kind, maxSize) {
                if (ptr.isNull()) return;
                if (map.size >= maxSize && !map.has(ptr.toString())) return;
                map.set(ptr.toString(), { ptr: ptr, kind: kind });
            }
            function delMap(map, ptr) {
                if (!ptr.isNull()) map.delete(ptr.toString());
            }

            // Lifecycle hooks for instant tracking & cleanup
            Interceptor.attach(base.add(0x28B4AF0), { onEnter(a) { addMap(players, a[0], "player", 64); } }); // ClientPlayerCtrl.Awake
            Interceptor.attach(base.add(0x28B4D28), { onEnter(a) { addMap(players, a[0], "player", 64); } }); // ClientPlayerCtrl.OnEnable
            Interceptor.attach(base.add(0x28B4DE0), { onEnter(a) { delMap(players, a[0]); } }); // ClientPlayerCtrl.OnDisable
            Interceptor.attach(base.add(0x28B4C44), { onEnter(a) { delMap(players, a[0]); } }); // ClientPlayerCtrl.OnDestroy

            Interceptor.attach(base.add(0x2939910), { onEnter(a) { addMap(gathers, a[0], "gather", 120); } }); // CollectObject.OnEnable
            Interceptor.attach(base.add(0x2939E50), { onEnter(a) { delMap(gathers, a[0]); } }); // CollectObject.OnDisable
            Interceptor.attach(base.add(0x293F304), { onEnter(a) { delMap(gathers, a[0]); } }); // CollectObject.OnDestroy

            Interceptor.attach(base.add(0x29529BC), { onEnter(a) { addMap(monsters, a[0], "monster", 80); } }); // Monster.Awake
            Interceptor.attach(base.add(0x2972170), { onEnter(a) { addMap(monsters, a[0], "monster", 80); } }); // Monster.ClientUpdate
            Interceptor.attach(base.add(0x2968FE0), { onEnter(a) { delMap(monsters, a[0]); } }); // Monster.OnDestroy

            Interceptor.attach(base.add(0x288962C), { onEnter(a) { addMap(loots, a[0], "airdrop", 80); } }); // AirDropBox.OnEnable
            Interceptor.attach(base.add(0x288969C), { onEnter(a) { delMap(loots, a[0]); } }); // AirDropBox.OnDisable
            Interceptor.attach(base.add(0x2C68F70), { onEnter(a) { addMap(loots, a[0], "supply", 80); } }); // SupplyBoxCtrl.Awake
            Interceptor.attach(base.add(0x2C69E5C), { onEnter(a) { delMap(loots, a[0]); } }); // SupplyBoxCtrl.OnDisable
            Interceptor.attach(base.add(0x2C6B45C), { onEnter(a) { delMap(loots, a[0]); } }); // SupplyBoxCtrl.OnDestroy
            Interceptor.attach(base.add(0x2681AFC), { onEnter(a) { addMap(loots, a[0], "randombox", 80); } }); // RandomItemBoxCtrl.Awake
            Interceptor.attach(base.add(0x2681C78), { onEnter(a) { delMap(loots, a[0]); } }); // RandomItemBoxCtrl.OnDestroy

            const anchors = new Map();

            Interceptor.attach(base.add(0x2DAA4D4), { onEnter(a) { addMap(turrets, a[0], "sentry", 40); } }); // SentryGunsLogic.Awake
            Interceptor.attach(base.add(0x2DAB5D0), { onEnter(a) { delMap(turrets, a[0]); } }); // SentryGunsLogic.OnDisable
            Interceptor.attach(base.add(0x2DAA860), { onEnter(a) { delMap(turrets, a[0]); } }); // SentryGunsLogic.OnDestroy

            Interceptor.attach(base.add(0x26395F8), { onEnter(a) { addMap(turrets, a[0], "autoweapon", 60); } }); // AutoWeaponLogic.Awake
            Interceptor.attach(base.add(0x263A340), { onEnter(a) { delMap(turrets, a[0]); } }); // AutoWeaponLogic.OnDestroy

            Interceptor.attach(base.add(0x26182A0), { onEnter(a) { addMap(turrets, a[0], "trap", 60); } }); // AutoTrapLogic.Awake
            Interceptor.attach(base.add(0x261862C), { onEnter(a) { delMap(turrets, a[0]); } }); // AutoTrapLogic.OnDestroy

            Interceptor.attach(base.add(0x26601C4), { onEnter(a) { addMap(anchors, a[0], "anchor", 32); } }); // OccupyBuildingObject.Awake
            Interceptor.attach(base.add(0x2660474), { onEnter(a) { delMap(anchors, a[0]); } }); // OccupyBuildingObject.OnDestroy

            function scanTypeIntoMap(className, map, kind, maxSize) {
                const sysType = getSystemType(className);
                if (!sysType) return;
                const arr = findObjectsOfType(sysType);
                if (arr.isNull()) return;
                const len = Math.min(arr.add(0x18).readU32(), maxSize);
                for (let i = 0; i < len; i++) {
                    const obj = arr.add(0x20 + i * 8).readPointer();
                    if (!obj.isNull()) addMap(map, obj, kind, maxSize);
                }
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

            const tmpVec = Memory.alloc(12);
            const scrVec = Memory.alloc(12);
            const headVec = Memory.alloc(12);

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

            const BONE_IDS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18];
            const BONE_PAIRS = [
                [10, 9], [9, 8], [8, 7], [7, 0],
                [9, 11], [11, 13], [13, 15], [15, 17],
                [9, 12], [12, 14], [14, 16], [16, 18],
                [0, 1], [1, 3], [3, 5],
                [0, 2], [2, 4], [4, 6]
            ];

            function getPlayerSkeletonBones(playerInfo, cam, sw, sh) {
                try {
                    const replaceMode = playerInfo.add(0x1F0).readPointer();
                    if (replaceMode.isNull()) return null;
                    let anim = replaceMode.add(0x98).readPointer(); // ReplaceModel.m_animator
                    if (anim.isNull()) {
                        const animMon = replaceMode.add(0xA0).readPointer();
                        if (!animMon.isNull()) anim = animMon.add(0x1E8).readPointer(); // AnimatorMonitor.m_Animator
                    }
                    if (anim.isNull()) return null;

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
                    console.log("[LastIsle] ESP Bridge Connected!");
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
                    console.log("[LastIsle WARN] Bridge write err: " + e.message);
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

            function r4(v) {
                return Math.round(v * 10000) / 10000;
            }

            let colliderKlass = null;
            function getColliderType() {
                if (!il2cppDomainGet || !il2cppDomainAssemblies || !il2cppAsmImage || !il2cppImageName ||
                    !il2cppClassFromName || !il2cppClassGetType || !il2cppTypeGetObj) return null;
                try {
                    if (!colliderKlass) {
                        const dom = il2cppDomainGet();
                        const countBuf = Memory.alloc(8);
                        const asms = il2cppDomainAssemblies(dom, countBuf);
                        const count = countBuf.readU32();
                        for (let i = 0; i < count; i++) {
                            const img = il2cppAsmImage(asms.add(i * 8).readPointer());
                            const name = il2cppImageName(img).readCString();
                            if (name && name.indexOf("UnityEngine.PhysicsModule.dll") !== -1) {
                                colliderKlass = il2cppClassFromName(
                                    img,
                                    Memory.allocUtf8String("UnityEngine"),
                                    Memory.allocUtf8String("Collider")
                                );
                                break;
                            }
                        }
                    }
                    if (!colliderKlass || colliderKlass.isNull()) return null;
                    const typeObj = il2cppTypeGetObj(il2cppClassGetType(colliderKlass));
                    return typeObj.isNull() ? null : typeObj;
                } catch (_) {}
                return null;
            }

            const boundsBuf = Memory.alloc(24);
            const monsterSizeCache = new Map();
            function getMonsterSize(m, low, isAnimal) {
                const key = m.toString();
                if (monsterSizeCache.has(key)) return monsterSizeCache.get(key);
                let size = null;
                try {
                    const colType = getColliderType();
                    if (colType) {
                        const col = getCompInChildren(m, colType);
                        if (!col.isNull()) {
                            getColliderBounds(col, boundsBuf);
                            const ex = boundsBuf.add(12).readFloat();
                            const ey = boundsBuf.add(16).readFloat();
                            const ez = boundsBuf.add(20).readFloat();
                            if (ey > 0.15 && ey < 8.0) {
                                const h = ey * 2.0;
                                const w = Math.max(ex, ez) * 2.0;
                                size = { h: h, wRatio: Math.max(0.45, Math.min(1.2, w / h)) };
                            }
                        }
                    }
                } catch (_) {}
                if (!size) {
                    if (low.indexOf("boss") !== -1 || low.indexOf("titan") !== -1 || low.indexOf("big") !== -1) {
                        size = { h: 2.6, wRatio: 0.55 };
                    } else if (low.indexOf("bear") !== -1 || low.indexOf("beruang") !== -1) {
                        size = { h: 1.4, wRatio: 0.85 };
                    } else if (low.indexOf("rabbit") !== -1 || low.indexOf("chicken") !== -1 || low.indexOf("kelinci") !== -1 || low.indexOf("ayam") !== -1) {
                        size = { h: 0.5, wRatio: 0.9 };
                    } else if (isAnimal || low.indexOf("spider") !== -1) {
                        size = { h: 0.85, wRatio: 0.85 };
                    } else {
                        size = { h: 1.85, wRatio: 0.52 }; // Zombie / Humanoid Monster
                    }
                }
                monsterSizeCache.set(key, size);
                return size;
            }

            let bestAimTarget = null;
            let bestAimTime = 0;
            let lastScan = 0;
            let scanStep = 0;
            let lastCamKey = "";
            let lastSentFov = -1;
            let lastSentHud = "";

            function clearAllTracked() {
                players.clear();
                gathers.clear();
                monsters.clear();
                loots.clear();
                turrets.clear();
                anchors.clear();
                monsterSizeCache.clear();
                bestAimTarget = null;
                scanStep = 0;
                lastSentFov = -1;
                lastSentHud = "";
            }

            Interceptor.attach(base.add(0x1EBC254), { // CameraController.UpdateInput(float frameTime) - Unity Main Thread
                onEnter(args) {
                    this.camCtrl = args[0];
                    try {
                        if (scanStep < 10) {
                            const now = Date.now();
                            if (now - lastScan > 600) {
                                lastScan = now;
                                const step = scanStep++;
                                if (step === 0 && (CONFIG.ESP_PLAYER || CONFIG.AIM_ASSIST)) scanTypeIntoMap("ClientPlayerCtrl", players, "player", 64);
                                else if (step === 1 && CONFIG.ESP_GATHER) scanTypeIntoMap("CollectObject", gathers, "gather", 100);
                                else if (step === 2 && (CONFIG.ESP_MONSTER || CONFIG.AIM_TARGET_MONSTER)) scanTypeIntoMap("Monster", monsters, "monster", 64);
                                else if (step === 3 && CONFIG.ESP_LOOT) scanTypeIntoMap("AirDropBox", loots, "airdrop", 32);
                                else if (step === 4 && CONFIG.ESP_LOOT) scanTypeIntoMap("SupplyBoxCtrl", loots, "supply", 64);
                                else if (step === 5 && CONFIG.ESP_LOOT) scanTypeIntoMap("RandomItemBoxCtrl", loots, "randombox", 64);
                                else if (step === 6 && CONFIG.ESP_DEFENSE) scanTypeIntoMap("SentryGunsLogic", turrets, "sentry", 32);
                                else if (step === 7 && CONFIG.ESP_DEFENSE) scanTypeIntoMap("AutoWeaponLogic", turrets, "autoweapon", 48);
                                else if (step === 8 && CONFIG.ESP_DEFENSE) scanTypeIntoMap("AutoTrapLogic", turrets, "trap", 48);
                                else if (step === 9 && CONFIG.ESP_ANCHOR) scanTypeIntoMap("OccupyBuildingObject", anchors, "anchor", 32);
                            }
                        }
                    } catch (_) {}
                },
                onLeave() {
                    if (!CONFIG.AIM_ASSIST || !bestAimTarget) return;
                    if (Date.now() - bestAimTime > 150) return;
                    try {
                        const cc = this.camCtrl;
                        if (!cc || cc.isNull()) return;
                        const curPitch = cc.add(0x154).readFloat();
                        const curYaw = cc.add(0x158).readFloat();
                        let dYaw = bestAimTarget.yaw - curYaw;
                        while (dYaw > 180) dYaw -= 360;
                        while (dYaw < -180) dYaw += 360;
                        const dPitch = bestAimTarget.pitch - curPitch;
                        const sm = Math.max(0.05, Math.min(1.0, CONFIG.AIM_SMOOTH));
                        cc.add(0x154).writeFloat(curPitch + dPitch * sm);
                        cc.add(0x158).writeFloat(curYaw + dYaw * sm);
                    } catch (_) {}
                }
            });

            ensureBridge();
            let lastErrLog = 0;
            let lastCountLog = 0;
            setInterval(() => {
                try {
                    ensureIl2cppThread();
                    const now = Date.now();
                    const cam = getMainCam();
                    if (cam.isNull()) {
                        if (lastCamKey !== "") {
                            lastCamKey = "";
                            clearAllTracked();
                        }
                        sendLine("HUD:Loading Map...\nFOV:0\nESP:[]\n");
                        return;
                    }
                    const camKey = cam.toString();
                    if (camKey !== lastCamKey) {
                        lastCamKey = camKey;
                        clearAllTracked();
                    }
                    const sw = getCamPixelW(cam);
                    const sh = getCamPixelH(cam);
                    if (sw <= 0 || sh <= 0) return;

                    let localPos = null;
                    let localTeamId = 0;
                    let localLTeamId = 0;
                    let localLeagueId = 0;
                    if (players.size > 0) {
                        for (const [k, item] of players.entries()) {
                            try {
                                const info = item.ptr.add(0x20).readPointer();
                                if (!info.isNull() && isLocalPlayerFn(info) !== 0) {
                                    localPos = getWorldPos(item.ptr);
                                    localTeamId = getTeamIdFn(info);
                                    localLTeamId = getLTeamIdFn(info).toNumber();
                                    localLeagueId = getLeagueIdFn(info);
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
                    let bestIsPlayer = false;
                    let frameBestAim = null;

                    function considerAimTarget(tx, ty, tz, scrX, scrY, dist, isPlayer) {
                        if (!CONFIG.AIM_ASSIST || !camPos) return;
                        if (dist >= 0 && dist > CONFIG.AIM_MAX_DISTANCE) return;
                        const sd = Math.hypot(scrX - sw * 0.5, scrY - sh * 0.5);
                        if (sd > fovPx) return;
                        if (bestIsPlayer && !isPlayer) return; // Player selalu prioritas di atas Monster
                        const wDist = dist >= 0 ? dist : 9999;
                        if ((!bestIsPlayer && isPlayer) || wDist < bestWorldDist) {
                            bestWorldDist = wDist;
                            if (isPlayer) bestIsPlayer = true;
                            const dx = tx - camPos.x;
                            const dy = ty - camPos.y;
                            const dz = tz - camPos.z;
                            const hDist = Math.sqrt(dx * dx + dz * dz);
                            if (hDist > 0.01) {
                                frameBestAim = {
                                    yaw: Math.atan2(dx, dz) * 57.2957795,
                                    pitch: -Math.atan2(dy, hDist) * 57.2957795
                                };
                            }
                        }
                    }

                    const esp = [];
                    let playerCount = 0;

                    if (CONFIG.ESP_PLAYER || CONFIG.AIM_ASSIST) {
                        for (const [k, item] of players.entries()) {
                            try {
                                const ctrl = item.ptr;
                                const info = ctrl.add(0x20).readPointer();
                                if (info.isNull()) continue;
                                if (isLocalPlayerFn(info) !== 0) continue;
                                if (playerIsAlive(info) === 0) continue;

                                let isMate = false;
                                try {
                                    const tId = getTeamIdFn(info);
                                    const ltId = getLTeamIdFn(info).toNumber();
                                    const lgId = getLeagueIdFn(info);
                                    if ((localTeamId > 0 && tId === localTeamId) ||
                                        (localLTeamId > 0 && ltId === localLTeamId) ||
                                        (localLeagueId > 0 && lgId === localLeagueId)) {
                                        isMate = true;
                                    }
                                } catch (_) {}
                                if (isMate && !CONFIG.ESP_SHOW_TEAMMATE) continue;

                                const pos = getWorldPos(ctrl);
                                if (!pos) continue;
                                const dist = distToLocal(pos);

                                let aimX = pos.x, aimY = pos.y + 1.05, aimZ = pos.z;
                                if (!isMate && CONFIG.AIM_ASSIST) {
                                    try {
                                        const rm = info.add(0x1F0).readPointer();
                                        if (!rm.isNull()) {
                                            let am = rm.add(0x98).readPointer();
                                            if (am.isNull()) {
                                                const mon = rm.add(0xA0).readPointer();
                                                if (!mon.isNull()) am = mon.add(0x1E8).readPointer();
                                            }
                                            if (!am.isNull()) {
                                                const bTr = getBoneTransform(am, 8); // Chest / Body
                                                if (!bTr.isNull()) {
                                                    getPosInjected(bTr, tmpVec);
                                                    aimX = tmpVec.readFloat();
                                                    aimY = tmpVec.add(4).readFloat();
                                                    aimZ = tmpVec.add(8).readFloat();
                                                }
                                            }
                                        }
                                    } catch (_) {}

                                    const aimScr = w2s(cam, aimX, aimY, aimZ, sw, sh);
                                    if (aimScr) considerAimTarget(aimX, aimY, aimZ, aimScr.x, aimScr.y, dist, true);
                                }

                                if (!CONFIG.ESP_PLAYER || dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                if (!isMate) playerCount++;

                                const feet = w2s(cam, pos.x, pos.y, pos.z, sw, sh);
                                const head = w2s(cam, pos.x, pos.y + 1.85, pos.z, sw, sh);
                                if (!feet || !head) continue;

                                const boxH = Math.max(24, Math.abs(feet.y - head.y));
                                const boxW = boxH * 0.52;
                                const cx = (feet.x + head.x) * 0.5;
                                const cy = (feet.y + head.y) * 0.5;

                                let hpStr = "";
                                const hpPtr = ctrl.add(0x28).readPointer();
                                if (!hpPtr.isNull()) {
                                    const hp = Math.round(getCurHealth(hpPtr));
                                    const mhp = Math.round(getMaxHealth(hpPtr));
                                    if (mhp > 0) hpStr = " " + hp + "/" + mhp;
                                }
                                let pName = readIl2cppStr(playerGetName(info));
                                if (!pName) pName = isMate ? "Team" : "Player";
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";

                                const entry = {
                                    norm: true,
                                    x: r4(cx / sw),
                                    y: r4(cy / sh),
                                    w: r4(boxW / sw),
                                    h: r4(boxH / sh),
                                    label: pName + hpStr + dStr,
                                    color: isMate ? "#22C55E" : "#EF4444"
                                };
                                if (CONFIG.ESP_PLAYER_SKELETON) {
                                    const bones = getPlayerSkeletonBones(info, cam, sw, sh);
                                    if (bones) entry.bones = bones;
                                }
                                esp.push(entry);
                            } catch (_) {
                                players.delete(k);
                            }
                        }
                    }

                    if (CONFIG.ESP_GATHER) {
                        for (const [k, item] of gathers.entries()) {
                            try {
                                const obj = item.ptr;
                                if (collectIsAlive(obj) === 0) continue;
                                const pos = getWorldPos(obj);
                                if (!pos) continue;
                                const dist = distToLocal(pos);
                                if (dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                const feet = w2s(cam, pos.x, pos.y, pos.z, sw, sh);
                                const top = w2s(cam, pos.x, pos.y + 1.1, pos.z, sw, sh);
                                if (!feet || !top) continue;
                                const bh = Math.max(18, Math.abs(feet.y - top.y));
                                const bw = bh * 0.85;
                                let name = readIl2cppStr(collectGetTitle(obj));
                                const prefab = readIl2cppStr(obj.add(0x98).readPointer());
                                if (!name) name = prefab;
                                if (!name) name = "Gather";
                                let isMine = false;
                                try { isMine = obj.add(0x100).readU8() === 1; } catch (_) {}
                                const low = (name + " " + prefab).toLowerCase();
                                if (!isMine && (low.indexOf("stone") !== -1 || low.indexOf("iron") !== -1 || low.indexOf("sulfur") !== -1 ||
                                    low.indexOf("ore") !== -1 || low.indexOf("mine") !== -1 || low.indexOf("batu") !== -1 ||
                                    low.indexOf("besi") !== -1 || low.indexOf("belerang") !== -1 || low.indexOf("crystal") !== -1 ||
                                    low.indexOf("titanium") !== -1)) {
                                    isMine = true;
                                }
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";
                                esp.push({
                                    norm: true,
                                    x: r4(((feet.x + top.x) * 0.5) / sw),
                                    y: r4(((feet.y + top.y) * 0.5) / sh),
                                    w: r4(bw / sw),
                                    h: r4(bh / sh),
                                    label: name + dStr,
                                    color: isMine ? "#06B6D4" : "#22C55E"
                                });
                            } catch (_) {
                                gathers.delete(k);
                            }
                        }
                    }

                    if (CONFIG.ESP_MONSTER || CONFIG.AIM_TARGET_MONSTER) {
                        for (const [k, item] of monsters.entries()) {
                            try {
                                const m = item.ptr;
                                if (monsterIsAlive(m) === 0) continue;
                                let name = readIl2cppStr(monsterGetTitle(m));
                                const prefab = readIl2cppStr(m.add(0xE0).readPointer());
                                if (!name) name = prefab;
                                if (!name) name = "Monster";
                                const low = (name + " " + prefab).toLowerCase();
                                if (low.indexOf("npc") !== -1 || low.indexOf("guide") !== -1 || low.indexOf("trader") !== -1 ||
                                    low.indexOf("merchant") !== -1 || low.indexOf("target") !== -1) {
                                    continue;
                                }
                                const isAnimal = (low.indexOf("rabbit") !== -1 || low.indexOf("boar") !== -1 || low.indexOf("wolf") !== -1 ||
                                    low.indexOf("bear") !== -1 || low.indexOf("chicken") !== -1 || low.indexOf("deer") !== -1 ||
                                    low.indexOf("pig") !== -1 || low.indexOf("sheep") !== -1 || low.indexOf("fox") !== -1 ||
                                    low.indexOf("horse") !== -1 || low.indexOf("kelinci") !== -1 || low.indexOf("babi") !== -1 ||
                                    low.indexOf("serigala") !== -1 || low.indexOf("beruang") !== -1 || low.indexOf("ayam") !== -1 ||
                                    low.indexOf("rusa") !== -1);
                                const mSize = getMonsterSize(m, low, isAnimal);
                                const pos = getWorldPos(m);
                                if (!pos) continue;
                                const dist = distToLocal(pos);
                                const aimY = pos.y + mSize.h * 0.55;
                                const aimScr = w2s(cam, pos.x, aimY, pos.z, sw, sh);
                                if (aimScr && CONFIG.AIM_TARGET_MONSTER) {
                                    considerAimTarget(pos.x, aimY, pos.z, aimScr.x, aimScr.y, dist, false);
                                }
                                if (!CONFIG.ESP_MONSTER || dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                const feet = w2s(cam, pos.x, pos.y, pos.z, sw, sh);
                                const top = w2s(cam, pos.x, pos.y + mSize.h, pos.z, sw, sh);
                                if (!feet || !top) continue;
                                const bh = Math.max(20, Math.abs(feet.y - top.y));
                                const bw = bh * mSize.wRatio;
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";
                                esp.push({
                                    norm: true,
                                    x: r4(((feet.x + top.x) * 0.5) / sw),
                                    y: r4(((feet.y + top.y) * 0.5) / sh),
                                    w: r4(bw / sw),
                                    h: r4(bh / sh),
                                    label: name + dStr,
                                    color: isAnimal ? "#FACC15" : "#F97316"
                                });
                            } catch (_) {
                                monsters.delete(k);
                            }
                        }
                    }

                    if (CONFIG.ESP_LOOT && esp.length < 35) {
                        for (const [k, item] of loots.entries()) {
                            if (esp.length >= 35) break;
                            try {
                                let label = "LOOT";
                                const isDrop = item.kind === "airdrop";
                                if (isDrop) {
                                    label = "AIRDROP";
                                } else if (item.kind === "supply") {
                                    if (supplyIsEmpty(item.ptr) !== 0) continue;
                                    const boxType = readIl2cppStr(item.ptr.add(0xD8).readPointer());
                                    const prefab = readIl2cppStr(item.ptr.add(0x1A8).readPointer());
                                    const low = (boxType + " " + prefab).toLowerCase();
                                    if (low.indexOf("npc") !== -1 || low.indexOf("fish") !== -1 || low.indexOf("mancing") !== -1 ||
                                        low.indexOf("shop") !== -1 || low.indexOf("vending") !== -1 || low.indexOf("trader") !== -1 ||
                                        low.indexOf("merchant") !== -1 || low.indexOf("quest") !== -1 || low.indexOf("portal") !== -1 ||
                                        low.indexOf("teleport") !== -1 || low.indexOf("door") !== -1 || low.indexOf("bed") !== -1 ||
                                        low.indexOf("sign") !== -1 || low.indexOf("board") !== -1 || low.indexOf("workbench") !== -1 ||
                                        low.indexOf("furnace") !== -1 || low.indexOf("repair") !== -1) {
                                        continue;
                                    }
                                    label = boxType || prefab || "SUPPLY";
                                }
                                const pos = getWorldPos(item.ptr);
                                if (!pos) continue;
                                const dist = distToLocal(pos);
                                if (dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                const scr = w2s(cam, pos.x, pos.y + 0.6, pos.z, sw, sh);
                                if (!scr) continue;
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";
                                esp.push({
                                    norm: true,
                                    x: r4(scr.x / sw),
                                    y: r4(scr.y / sh),
                                    w: isDrop ? 0.045 : 0.028,
                                    h: isDrop ? 0.06 : 0.035,
                                    label: label + dStr,
                                    color: isDrop ? "#A855F7" : "#38BDF8"
                                });
                            } catch (_) {
                                loots.delete(k);
                            }
                        }
                    }

                    if (CONFIG.ESP_ANCHOR && esp.length < 35) {
                        for (const [k, item] of anchors.entries()) {
                            if (esp.length >= 35) break;
                            try {
                                if (item.ptr.add(0x9C).readU8() === 1) continue; // m_HasHide
                                const pos = getWorldPos(item.ptr);
                                if (!pos) continue;
                                const dist = distToLocal(pos);
                                if (dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                const scr = w2s(cam, pos.x, pos.y + 0.9, pos.z, sw, sh);
                                if (!scr) continue;
                                let ownerTeam = 0;
                                try { ownerTeam = item.ptr.add(0x90).readS32(); } catch (_) {}
                                const isOwn = (localTeamId > 0 && ownerTeam === localTeamId);
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";
                                esp.push({
                                    norm: true,
                                    x: r4(scr.x / sw),
                                    y: r4(scr.y / sh),
                                    w: 0.04,
                                    h: 0.055,
                                    label: (isOwn ? "ANCHOR (Team)" : "ANCHOR") + dStr,
                                    color: isOwn ? "#22C55E" : "#EC4899"
                                });
                            } catch (_) {
                                anchors.delete(k);
                            }
                        }
                    }

                    if (CONFIG.ESP_DEFENSE || CONFIG.AIM_TARGET_DEFENSE) {
                        for (const [k, item] of turrets.entries()) {
                            try {
                                const pos = getWorldPos(item.ptr);
                                if (!pos) continue;
                                const dist = distToLocal(pos);
                                const scr = w2s(cam, pos.x, pos.y + 0.9, pos.z, sw, sh);
                                if (!scr) continue;
                                if (CONFIG.AIM_TARGET_DEFENSE) {
                                    let defTeam = 0;
                                    try {
                                        if (item.kind === "sentry") defTeam = item.ptr.add(0x1B8).readS32();
                                        else if (item.kind === "autoweapon") defTeam = item.ptr.add(0x1BC).readS32();
                                        else if (item.kind === "trap") defTeam = item.ptr.add(0xA8).readS32();
                                    } catch (_) {}
                                    if (!(localTeamId > 0 && defTeam === localTeamId)) {
                                        considerAimTarget(pos.x, pos.y + 0.9, pos.z, scr.x, scr.y, dist, false);
                                    }
                                }
                                if (!CONFIG.ESP_DEFENSE || esp.length >= 35 || dist > CONFIG.ESP_MAX_DISTANCE) continue;
                                const dStr = dist >= 0 ? " [" + Math.round(dist) + "m]" : "";
                                const lbl = item.kind === "trap" ? "TRAP" : (item.kind === "autoweapon" ? "DEFENSE" : "SENTRY");
                                const clr = item.kind === "trap" ? "#F43F5E" : "#EAB308";
                                esp.push({
                                    norm: true,
                                    x: r4(scr.x / sw),
                                    y: r4(scr.y / sh),
                                    w: 0.035,
                                    h: 0.05,
                                    label: lbl + dStr,
                                    color: clr
                                });
                            } catch (_) {
                                turrets.delete(k);
                            }
                        }
                    }

                    bestAimTarget = frameBestAim;
                    if (frameBestAim) bestAimTime = now;

                    const curFov = CONFIG.AIM_ASSIST ? CONFIG.AIM_FOV : 0.15;
                    const curHud = "P:" + players.size + " G:" + gathers.size + " M:" + monsters.size + " L:" + loots.size + " A:" + anchors.size + " D:" + turrets.size + " | W2S:" + esp.length;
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
                        console.log("[LastIsle ESP] " + curHud);
                    }
                } catch (e) {
                    const t = Date.now();
                    if (t - lastErrLog > 3000) {
                        lastErrLog = t;
                        console.log("[LastIsle ESP ERR] " + (e.stack || e.message));
                    }
                }
            }, 45);
        });
    }
});
