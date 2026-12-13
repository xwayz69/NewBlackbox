// Monster Hunter Now v132.0 - Frida Script (ARM64)
// Generated from com.nianticlabs.monsterhunter_132.0.cs
// Only hooks real gameplay methods (BattleDebugData flags removed as they are disabled in release builds)

const CONFIG = {
    DAMAGE_MULTIPLIER: 10.0, // 1.0 = normal, 10.0 = 10x damage
    GODMODE_INVINCIBLE: true,
    INSTANT_PART_BREAK: true,
    SP_UNLIMITED: true,
    STAMINA_UNLIMITED: true, // Dual Blades: clamp negative AddStamina to 0
    NO_KNOCKBACK: true,      // BattleHunterLogic.SetDamageReaction -> skip
    UNLIMITED_RANGE_AIM: true, // Ranged (Bow/Bowgun): no Out-of-Range + force NEAR range level
    BYPASS_SPEED_LOCK: true,
    ALWAYS_WEAK_POINT: false,
    EXTEND_RADIUS: false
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
    console.log("[MHNow] libil2cpp.so base:", base);

    // 1. Damage Multiplier via BattleEnemyDamageData.MulMul
    if (CONFIG.DAMAGE_MULTIPLIER > 1.0) {
        const mulMul = new NativeFunction(base.add(0x5A204B0), "void", ["pointer", "float"]);
        Interceptor.attach(base.add(0x5A1D9CC), {
            onEnter(args) {
                const damageData = args[1];
                if (!damageData.isNull()) {
                    mulMul(damageData, CONFIG.DAMAGE_MULTIPLIER);
                }
            }
        });
        console.log("[MHNow] Damage Multiplier x" + CONFIG.DAMAGE_MULTIPLIER + " ON");
    }

    // 2. Godmode (BattleHunterLogic.get_IsInvincible)
    if (CONFIG.GODMODE_INVINCIBLE) {
        patchRetBool(base.add(0x5E01CB4), true);
        console.log("[MHNow] Godmode ON");
    }

    // 3. Instant Part Break (CalculatePartDamage)
    if (CONFIG.INSTANT_PART_BREAK) {
        patchRetInt(base.add(0x5A19CFC), 9999);
        console.log("[MHNow] Instant Part Break ON");
    }

    // 4. SP Unlimited (BattleSpecialGaugeLogic.Reset & Penalize)
    if (CONFIG.SP_UNLIMITED) {
        patchRetVoid(base.add(0x5FEE078));
        patchRetVoid(base.add(0x5FEE2B4));
        console.log("[MHNow] SP Unlimited ON");
    }

    // 5. Stamina Unlimited (Dual Blades OnUpdateDemonMode=RET + AddStamina + Kinsect)
    if (CONFIG.STAMINA_UNLIMITED) {
        patchRetVoid(base.add(0x4BC019C)); // BattleDualBladesLogic.OnUpdateDemonMode -> RET
        patchRetInt(base.add(0x4F437A4), 9999); // BattleKinsectLogic.get_BaseStaminaMaxValue -> 9999
        patchRetBool(base.add(0x4B8EB74), true);

        const addStaminaAddr = base.add(0x4BBDF68);
        const origAddStamina = new NativeFunction(addStaminaAddr, "void", ["pointer", "float"]);
        Interceptor.replace(addStaminaAddr, new NativeCallback((self, value) => {
            if (value < 0.0) return;
            origAddStamina(self, value);
        }, "void", ["pointer", "float"]));

        const setNoStaminaAddr = base.add(0x4BC2C44);
        const origSetNoStamina = new NativeFunction(setNoStaminaAddr, "void", ["pointer", "int"]);
        Interceptor.replace(setNoStaminaAddr, new NativeCallback((self, _val) => {
            origSetNoStamina(self, 0);
        }, "void", ["pointer", "int"]));

        console.log("[MHNow] Stamina Unlimited (OnUpdateDemonMode RET + Kinsect) ON");
    }

    // 6. No Knockback (BattleHunterLogic.SetDamageReaction)
    if (CONFIG.NO_KNOCKBACK) {
        patchRetVoid(base.add(0x5DEF458));
        console.log("[MHNow] No Knockback ON");
    }

    // 7. Ranged Aim / No Out-Of-Range + Force NEAR Range Level
    if (CONFIG.UNLIMITED_RANGE_AIM) {
        patchRetFloat(base.add(0x5DFC4EC), 9999.0); // get_OutOfRangeThreshold
        patchRetInt(base.add(0x5FE4980), 0);         // BattleHunterRangeInfo.GetRangeLevel -> NEAR (0)
        console.log("[MHNow] Unlimited Range Aim ON");
    }

    // 8. Bypass Speed Lock
    if (CONFIG.BYPASS_SPEED_LOCK) {
        patchRetBool(base.add(0x5D270B0), false);
        patchRetBool(base.add(0x5D26144), false);
        console.log("[MHNow] Bypass Speed Lock ON");
    }

    // Optional
    if (CONFIG.ALWAYS_WEAK_POINT) {
        patchRetBool(base.add(0x59D0AA8), true);
    }
    if (CONFIG.EXTEND_RADIUS) {
        patchRetBool(base.add(0x556D5F4), true);
    }
});
