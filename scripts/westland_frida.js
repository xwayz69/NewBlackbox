// Westland Survival - Frida Script (ARM64)
// Generated from /storage/emulated/0/Download/com.heliogames.westland_dump.cs

const CONFIG = {
    GODMODE_PLAYER_ONLY: false,  // Player immortal (enemies remain killable)
    DAMAGE_MULTIPLIER: 25.0,    // 1.0 = normal, 10.0 = 10x player damage
    ALWAYS_CRITICAL: true,      // 100% critical hit for player
    INSTANT_KILL: false,        // true = 1-hit kill for player
    UNLIMITED_DURABILITY: true, // Weapons & armor don't lose durability on hit
    FREE_ENERGY_TRAVEL: true,   // 0 Energy cost for global map Run (client-side; server may validate)
    INSTANT_CRAFT_TIME: true,   // Fast/Instant Craft Timer (resource tetap normal)
    FAST_GATHER_MULTIPLIER: 25.0, // 1.0 = normal, 10.0 = 10x gather speed
    CRITICAL_GATHER: true,      // 100% critical gather hit
    UNLIMITED_TOOL_DURABILITY: true, // Gathering tools (axe/pickaxe) never break
    UNLOCK_INVENTORY_CELLS: false, // Unlock broken/locked backpack & inventory cells (client-side)
    UNLOCK_ALL_BLUEPRINTS: false,  // Unlock all recipes/blueprints in UI (client-side; server may validate craft)
    FAST_LOOT_MULTIPLIER: 25.0,   // 1.0 = normal, 10.0 = 10x chest/loot reveal speed
    ENABLE_QUICK_LOOT: true,      // Force Quick Loot enabled
    FAST_UPGRADE_2SEC: true,      // Building/furniture upgrade construction time = 2s
    NO_BANDIT_RAID: true,         // Bandit anger/duty = 1% & prevent bandit raid
    LOOT_AMOUNT_MULTIPLIER: 25.0,  // Loot & gather drop amount multiplier (3x)
    ALWAYS_BONUS_GATHER_DROP: false, // Always roll bonus gather resource drop
    BACKPACK_PLUS_15_SLOTS: false, // Force +15 additional slots on any backpack (client-side)
    CRAFT_NO_CONSUME: false,       // Do not consume materials when crafting (without 999 stack spoof)
    ESP_OVERLAY: false              // Stream live WorldToScreen ESP & HUD data to APK overlay
};

// CharacterModel.IsPlayer field offset = 0xC8
const OFFSET_IS_PLAYER = 0xC8;

function isPlayerModel(ptr) {
    try {
        return !ptr.isNull() && ptr.add(OFFSET_IS_PLAYER).readU8() === 1;
    } catch (_) {
        return false;
    }
}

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

function patchRetBool(addr, val) {
    Interceptor.replace(addr, new NativeCallback(() => (val ? 1 : 0), "int", []));
}

function patchRetInt(addr, val) {
    Interceptor.replace(addr, new NativeCallback(() => val, "int", []));
}

function patchRetFloat(addr, val) {
    Interceptor.replace(addr, new NativeCallback(() => val, "float", []));
}

function patchRetVoid(addr) {
    Interceptor.replace(addr, new NativeCallback(() => {}, "void", []));
}

waitForModule("libil2cpp.so", (base) => {
    console.log("[Westland] libil2cpp.so base:", base);

    // 1. Godmode (Player Only) via BattleSystemFormulas.EvaluateImmortal(CharacterModel target)
    if (CONFIG.GODMODE_PLAYER_ONLY) {
        const evalImmortalAddr = base.add(0x401D384);
        const origEvalImmortal = new NativeFunction(evalImmortalAddr, "int", ["pointer"]);
        Interceptor.replace(evalImmortalAddr, new NativeCallback((target) => {
            if (isPlayerModel(target)) return 1;
            return origEvalImmortal(target);
        }, "int", ["pointer"]));
        console.log("[Westland] Godmode (Player Only) ON");
    }

    // 2. Player Damage Multiplier via BattleSystemFormulas.CalculateAttackerDamage
    if (CONFIG.DAMAGE_MULTIPLIER > 1.0) {
        const calcDmgAddr = base.add(0x401DC4C);
        const origCalcDmg = new NativeFunction(
            calcDmgAddr,
            "float",
            ["pointer", "pointer", "pointer", "pointer", "float"]
        );
        Interceptor.replace(calcDmgAddr, new NativeCallback((attacker, weaponDesc, weaponStack, dmgForCrit, weaponMaxDmg) => {
            const dmg = origCalcDmg(attacker, weaponDesc, weaponStack, dmgForCrit, weaponMaxDmg);
            return isPlayerModel(attacker) ? (dmg * CONFIG.DAMAGE_MULTIPLIER) : dmg;
        }, "float", ["pointer", "pointer", "pointer", "pointer", "float"]));
        console.log("[Westland] Player Damage x" + CONFIG.DAMAGE_MULTIPLIER + " ON");
    }

    // 3. Always Critical (Player Only) via BattleSystemFormulas.CheckNonStealthCritical
    if (CONFIG.ALWAYS_CRITICAL) {
        const checkCritAddr = base.add(0x40229FC);
        const origCheckCrit = new NativeFunction(checkCritAddr, "int", ["pointer", "pointer", "pointer", "pointer"]);
        Interceptor.replace(checkCritAddr, new NativeCallback((attacker, weaponDesc, weaponStack, player) => {
            if (isPlayerModel(attacker)) return 1;
            return origCheckCrit(attacker, weaponDesc, weaponStack, player);
        }, "int", ["pointer", "pointer", "pointer", "pointer"]));
        console.log("[Westland] Always Critical (Player Only) ON");
    }

    // 4. Instant Kill (Player Only) via BattleSystemFormulas.EvaluateChanceOfInstantKill
    if (CONFIG.INSTANT_KILL) {
        const instKillAddr = base.add(0x401DA80);
        const origInstKill = new NativeFunction(instKillAddr, "int", ["pointer", "pointer", "pointer"]);
        Interceptor.replace(instKillAddr, new NativeCallback((attacker, target, weaponStack) => {
            if (isPlayerModel(attacker)) return 1;
            return origInstKill(attacker, target, weaponStack);
        }, "int", ["pointer", "pointer", "pointer"]));
        console.log("[Westland] Instant Kill (Player Only) ON");
    }

    // 5. Unlimited Weapon & Armor Durability (No Durability Loss)
    if (CONFIG.UNLIMITED_DURABILITY) {
        patchRetVoid(base.add(0x3FA6340)); // WeaponAttackAction.DecreaseDurability
        patchRetVoid(base.add(0x3FB0EB8)); // WeaponAttackAction.ApplyDurabilityDamage (DamageResolution)
        patchRetVoid(base.add(0x3FB176C)); // WeaponAttackAction.ApplyDurabilityDamage (StackDurabilityResolution)
        console.log("[Westland] Unlimited Durability ON");
    }

    // 6. Free Energy Travel (Global Map)
    if (CONFIG.FREE_ENERGY_TRAVEL) {
        patchRetInt(base.add(0x3F0A188), 0); // GetRunEnergyPrice(location)
        patchRetInt(base.add(0x3F0A1B0), 0); // GetRunEnergyPrice(point)
        patchRetInt(base.add(0x3F0A264), 0); // GetEnergyPrice(point)
        patchRetInt(base.add(0x3F08FC0), 0); // GetEnergyPrice(location)
        patchRetVoid(base.add(0x3F0A028));   // SpendEnergy
        console.log("[Westland] Free Energy Travel ON");
    }

    // 7. Craft Time -85% (sisa 15% dari durasi asli, resource tetap normal)
    if (CONFIG.INSTANT_CRAFT_TIME) {
        const KEEP_RATIO = 0.15; // 85% lebih cepat
        function scaleIntRet(off) {
            Interceptor.attach(base.add(off), {
                onLeave(retval) {
                    const v = retval.toInt32();
                    if (v > 1) retval.replace(Math.max(1, Math.round(v * KEEP_RATIO)));
                }
            });
        }
        function scaleFloatStr(off) {
            const addr = base.add(off);
            const orig = new NativeFunction(addr, "float", ["pointer", "pointer"]);
            Interceptor.replace(addr, new NativeCallback((self, arg1) => {
                const v = orig(self, arg1);
                return v > 1.0 ? Math.max(1.0, v * KEEP_RATIO) : v;
            }, "float", ["pointer", "pointer"]));
        }
        scaleIntRet(0x3FD6658);   // get_MinCraftTime
        scaleFloatStr(0x3FD3360); // GetRecipeTime (float)
        scaleFloatStr(0x3FDF100); // GetRecipeTime (float)
        scaleIntRet(0x3FDE69C);   // GetRecipeTime (int)
        scaleIntRet(0x3FE6650);   // GetRecipeTime (int)
        scaleIntRet(0x3FED5F4);   // GetRecipeTime (int)
        scaleIntRet(0x3FDE788);   // GetCraftTime(int tier)
        scaleIntRet(0x3FED638);   // GetCraftTime(string)
        console.log("[Westland] Craft Time -85% ON");
    }

    // 8. Fast Gather (GatheringAction.Update deltaTime multiplier)
    if (CONFIG.FAST_GATHER_MULTIPLIER > 1.0) {
        const gatherUpdateAddr = base.add(0x3FAAA6C);
        const origGatherUpdate = new NativeFunction(gatherUpdateAddr, "void", ["pointer", "double"]);
        Interceptor.replace(gatherUpdateAddr, new NativeCallback((self, deltaTime) => {
            origGatherUpdate(self, deltaTime * CONFIG.FAST_GATHER_MULTIPLIER);
        }, "void", ["pointer", "double"]));
        console.log("[Westland] Fast Gather x" + CONFIG.FAST_GATHER_MULTIPLIER + " ON");
    }

    // 9. Critical Gather (GatheringAction.RollCriticalGather -> true)
    if (CONFIG.CRITICAL_GATHER) {
        patchRetBool(base.add(0x3FAA998), true);
        console.log("[Westland] Critical Gather ON");
    }

    // 10. Unlimited Tool Durability (GatheringToolModel)
    if (CONFIG.UNLIMITED_TOOL_DURABILITY) {
        patchRetVoid(base.add(0x3F398E8));       // GatheringToolModel.Use -> skip durability drain
        patchRetBool(base.add(0x3F39894), false); // GatheringToolModel.IsBroken -> false
        patchRetBool(base.add(0x3F398B8), true);  // GatheringToolModel.IsDurable -> true
        console.log("[Westland] Unlimited Tool Durability ON");
    }

    // 11. Unlock Inventory / Backpack Cells (Client-side; server may reject extra slots on sync)
    if (CONFIG.UNLOCK_INVENTORY_CELLS) {
        patchRetBool(base.add(0x3EF32A8), false); // InventoryCell.get_IsBroken -> false
        patchRetInt(base.add(0x33F6388), 0);      // GetBackpackBrokenCellsCount (stack) -> 0
        patchRetInt(base.add(0x33F6468), 0);      // GetBackpackBrokenCellsCount (durability) -> 0
        patchRetBool(base.add(0x3EF58E8), true);  // BackpackModel.get_HasAdditionalSlots -> true
        console.log("[Westland] Unlock Inventory Cells ON");
    }

    // 12. Unlock All Blueprints / Recipes (RecipesModel)
    if (CONFIG.UNLOCK_ALL_BLUEPRINTS) {
        patchRetBool(base.add(0x3CF1DD8), true); // RecipesModel.IsRecipeLearned(string)
        patchRetBool(base.add(0x3CF24B4), true); // RecipesModel.IsRecipeAvailable(string)
        patchRetBool(base.add(0x3CF2550), true); // RecipesModel.IsRecipeAvailable(RecipeDescription)
        console.log("[Westland] Unlock All Blueprints ON");
    }

    // 13. Fast Loot & Progress Bar (Reveal, Unlock Chest, Consume Item, UnlockDuration)
    if (CONFIG.FAST_LOOT_MULTIPLIER > 1.0) {
        const fastUpdateOffsets = [
            0x3FAE0FC, // RevealLootObjectAction.Update(double)
            0x3FB0540, // UnlockLootObjectAction.Update(double)
            0x3FAFF6C  // UseCellAction.Update(double) (heal/food progress bar)
        ];
        for (const off of fastUpdateOffsets) {
            const addr = base.add(off);
            const origFn = new NativeFunction(addr, "void", ["pointer", "double"]);
            Interceptor.replace(addr, new NativeCallback((self, deltaTime) => {
                origFn(self, deltaTime * CONFIG.FAST_LOOT_MULTIPLIER);
            }, "void", ["pointer", "double"]));
        }
        patchRetFloat(base.add(0x3C08360), 0.2);  // UnlockModel.GetUnlockDuration -> 0.2s
        patchRetFloat(base.add(0x3F961D0), 0.05); // CharacterModel.get_UnlockDurationModifier -> 0.05x
        console.log("[Westland] Fast Loot / Progress Bar x" + CONFIG.FAST_LOOT_MULTIPLIER + " ON");
    }
    if (CONFIG.ENABLE_QUICK_LOOT) {
        patchRetBool(base.add(0x4053FD8), true); // get_QuickLootEnabled
        patchRetBool(base.add(0x4053E8C), true); // CheckQuickLootEnabled
        console.log("[Westland] Quick Loot ON");
    }

    // 14. Building / Furniture Upgrade Time -85% (sisa 15% dari durasi asli)
    if (CONFIG.FAST_UPGRADE_2SEC) {
        const KEEP_UPG = 0.15;
        const c1Addr = base.add(0x400960C);
        const origC1 = new NativeFunction(c1Addr, "float", ["pointer"]);
        Interceptor.replace(c1Addr, new NativeCallback((self) => {
            const v = origC1(self);
            return v > 1.0 ? Math.max(1.0, v * KEEP_UPG) : v;
        }, "float", ["pointer"]));

        const c2Addr = base.add(0x400962C);
        const origC2 = new NativeFunction(c2Addr, "float", ["pointer", "float"]);
        Interceptor.replace(c2Addr, new NativeCallback((self, red) => {
            const v = origC2(self, red);
            return v > 1.0 ? Math.max(1.0, v * KEEP_UPG) : v;
        }, "float", ["pointer", "float"]));

        for (const off of [0x3CB2564, 0x3CB5074]) {
            Interceptor.attach(base.add(off), {
                onLeave(retval) {
                    const v = retval.toInt32();
                    if (v > 1) retval.replace(Math.max(1, Math.round(v * KEEP_UPG)));
                }
            });
        }
        console.log("[Westland] Upgrade Time -85% ON");
    }

    // 15. Kemarahan Bandit Selalu 1% & Anti Raid Base (BanditInvasionModel)
    if (CONFIG.NO_BANDIT_RAID) {
        patchRetFloat(base.add(0x404557C), 0.01); // get_BanditDuty -> 0.01 (1%)
        patchRetVoid(base.add(0x4047F04));        // AddBanditDuty -> skip
        patchRetVoid(base.add(0x4046D58));        // EnableBanditInvasion -> skip
        patchRetBool(base.add(0x40455C4), false); // get_IsEnabled -> false
        console.log("[Westland] Bandit Anger 1% / Anti-Raid ON");
    }

    // 16. Buff Loot & Gather Drop (StackCollectionDescription.EvaluateCount + AddGatherResourceModel)
    if (CONFIG.LOOT_AMOUNT_MULTIPLIER > 1.0) {
        patchRetFloat(base.add(0x3DE4B6C), CONFIG.LOOT_AMOUNT_MULTIPLIER); // LootObjectStackAmountModifierModel.GetModifier

        const evalCountAddr = base.add(0x3EDDFFC); // StackCollectionDescription.EvaluateCount(item, random, allItems)
        const origEvalCount = new NativeFunction(evalCountAddr, "int", ["pointer", "pointer", "int"]);
        const mult = Math.round(CONFIG.LOOT_AMOUNT_MULTIPLIER);
        Interceptor.replace(evalCountAddr, new NativeCallback((item, random, allItems) => {
            const count = origEvalCount(item, random, allItems);
            return count > 0 ? (count * mult) : count;
        }, "int", ["pointer", "pointer", "int"]));

        console.log("[Westland] Loot & Gather Drop x" + mult + " ON");
    }
    if (CONFIG.ALWAYS_BONUS_GATHER_DROP) {
        patchRetBool(base.add(0x3C72428), true); // AddGatherResourceModel.RollAdditionalResourceDropAward
        console.log("[Westland] Always Bonus Gather Drop ON");
    }

    // 17. Tas +15 Slot (BackpackDescription.AdditionalSlotsCount = 15)
    if (CONFIG.BACKPACK_PLUS_15_SLOTS) {
        Interceptor.attach(base.add(0x3EF58D8), { // BackpackModel.get_Description
            onLeave(retval) {
                if (!retval.isNull()) {
                    retval.add(0x30).writeS32(15); // AdditionalSlotsCount = 15
                }
            }
        });
        Interceptor.attach(base.add(0x3EF53A4), { // BackpackDescription..ctor
            onEnter(args) {
                this.self = args[0];
            },
            onLeave() {
                if (this.self && !this.self.isNull()) {
                    this.self.add(0x30).writeS32(15);
                }
            }
        });
        console.log("[Westland] Backpack +15 Slots ON");
    }

    // 18. Craft Tidak Mengurangi Bahan (tanpa spoof 999)
    if (CONFIG.CRAFT_NO_CONSUME) {
        patchRetVoid(base.add(0x3CEFD44)); // RecipeDescription.Pay
        patchRetVoid(base.add(0x3CEFFA8)); // RecipeDescription.PayMultiple
        patchRetVoid(base.add(0x3CF021C)); // RecipeDescription.PayToStash
        patchRetVoid(base.add(0x3FD4604)); // Workbench.PayRecipe
        console.log("[Westland] Craft No Consume ON");
    }

    // 19. Live WorldToScreen ESP & Player HUD -> APK Overlay (127.0.0.1:27052)
    if (CONFIG.ESP_OVERLAY) {
        const trackedUnits = new Map();
        const getMainCam = new NativeFunction(base.add(0x6CA4C9C), "pointer", []);
        const w2sInjected = new NativeFunction(base.add(0x6CA3E7C), "void", ["pointer", "pointer", "int", "pointer"]);
        const getScreenW = new NativeFunction(base.add(0x6CB329C), "int", []);
        const getScreenH = new NativeFunction(base.add(0x6CB32C4), "int", []);
        const getIsDead = new NativeFunction(base.add(0x3F95E18), "int", ["pointer"]);

        const posBuf = Memory.alloc(12);
        const feetBuf = Memory.alloc(12);
        const headBuf = Memory.alloc(12);

        function trackUnit(args) {
            const p = args[0];
            if (!p.isNull() && trackedUnits.size < 48) {
                trackedUnits.set(p.toString(), p);
            }
        }
        Interceptor.attach(base.add(0x3F99560), { onEnter: trackUnit }); // CharacterModel.CallUpdate
        Interceptor.attach(base.add(0x3F95BC4), { onEnter: trackUnit }); // CharacterModel.get_Position

        let bridgeOut = null;
        let connecting = false;
        function ensureBridge() {
            if (bridgeOut || connecting) return;
            connecting = true;
            Socket.connect({ host: "127.0.0.1", port: 27052 }).then((conn) => {
                bridgeOut = conn.output;
                connecting = false;
                console.log("[Westland] ESP Bridge Connected!");
            }).catch((err) => {
                bridgeOut = null;
                connecting = false;
            });
        }
        function sendLine(str) {
            if (!bridgeOut) {
                ensureBridge();
                return;
            }
            const buf = new Uint8Array(str.length);
            for (let i = 0; i < str.length; i++) {
                buf[i] = str.charCodeAt(i) & 0xFF;
            }
            bridgeOut.write(buf.buffer).catch(() => {
                bridgeOut = null;
            });
        }

        ensureBridge();
        setInterval(() => {
            try {
                const cam = getMainCam();
                if (cam.isNull()) {
                    sendLine("HUD:Westland | Menunggu Map/Camera...\n");
                    return;
                }
                const sw = getScreenW();
                const sh = getScreenH();
                if (sw <= 0 || sh <= 0) return;

                const esp = [];
                let px = 0, pz = 0;
                for (const [key, unit] of trackedUnits.entries()) {
                    try {
                        if (getIsDead(unit) !== 0) {
                            trackedUnits.delete(key);
                            continue;
                        }
                        const isPlayer = unit.add(OFFSET_IS_PLAYER).readU8() === 1;
                        const wx = unit.add(0x98).readFloat();
                        const wy = unit.add(0x9C).readFloat();
                        const wz = unit.add(0xA0).readFloat();
                        if (isPlayer) {
                            px = wx;
                            pz = wz;
                        }

                        // Project feet
                        posBuf.writeFloat(wx);
                        posBuf.add(4).writeFloat(wy);
                        posBuf.add(8).writeFloat(wz);
                        w2sInjected(cam, posBuf, 2, feetBuf);

                        // Project head
                        posBuf.add(4).writeFloat(wy + 2.0);
                        w2sInjected(cam, posBuf, 2, headBuf);

                        const fx = feetBuf.readFloat();
                        const fy = feetBuf.add(4).readFloat();
                        const fz = feetBuf.add(8).readFloat();
                        const hy = headBuf.add(4).readFloat();

                        if (fz > 0.1 && fx >= 0 && fx <= sw && fy >= 0 && fy <= sh) {
                            const boxH = Math.max(40, Math.abs(hy - fy));
                            const boxW = boxH * 0.55;
                            const centerY = sh - ((fy + hy) * 0.5);
                            esp.push({
                                norm: true,
                                x: Number((fx / sw).toFixed(4)),
                                y: Number((centerY / sh).toFixed(4)),
                                w: Number((boxW / sw).toFixed(4)),
                                h: Number((boxH / sh).toFixed(4)),
                                label: isPlayer ? "YOU" : "TARGET",
                                color: isPlayer ? "#22C55E" : "#EF4444"
                            });
                        }
                    } catch (_) {
                        trackedUnits.delete(key);
                    }
                }
                sendLine("HUD:Pos(" + px.toFixed(1) + "," + pz.toFixed(1) + ") | Units:" + trackedUnits.size + " | W2S:" + esp.length + "\n");
                sendLine("ESP:" + JSON.stringify(esp) + "\n");
            } catch (_) {}
        }, 100);
        console.log("[Westland] Live ESP + W2S Stream ON");
    }
});
