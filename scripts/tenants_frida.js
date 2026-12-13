// Rent Please! Landlord Sim (com.shimmergames.tenants.gp) - Frida Script (ARM64)
// Generated from /storage/emulated/0/Documents/tenants_dump.cs

const CONFIG = {
    SPEED_BOOST_MULTIPLIER: 10.0,  // Game TimeScale speed boost (1.0 = normal, 3.0 / 5.0 / 10.0)
    DOUBLE_SPEED_ALWAYS_FULL: true, // DoubleAddSpeed bar always 100% full
    UNLIMITED_SPEEDUP_COUNT: true,  // AddSpeedUI count = 99 & reset daily limit
    UNLIMITED_DIAMOND: true,
    UNLIMITED_COIN: true,
    REMOVE_ADS_VIP: true,
    INCOME_MULTIPLIER: 25.0,
    FREE_THANK_SHOP: true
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
    console.log("[Tenants] libil2cpp.so base:", base);

    // 1. Speed Up Boost via UnityEngine.Time.set_timeScale (0x415553c)
    if (CONFIG.SPEED_BOOST_MULTIPLIER > 1.0) {
        const setTsAddr = base.add(0x415553c);
        const origSetTs = new NativeFunction(setTsAddr, "void", ["float"]);
        Interceptor.replace(setTsAddr, new NativeCallback((scale) => {
            origSetTs(scale > 0.0 ? CONFIG.SPEED_BOOST_MULTIPLIER : scale);
        }, "void", ["float"]));
        try {
            origSetTs(CONFIG.SPEED_BOOST_MULTIPLIER);
        } catch (_) {}
        console.log("[Tenants] Speed Boost x" + CONFIG.SPEED_BOOST_MULTIPLIER + " ON");
    }

    // 2. Double Speed Bar Always 100% Full (DoubleAddSpeed)
    if (CONFIG.DOUBLE_SPEED_ALWAYS_FULL) {
        patchRetFloat(base.add(0x212bdb4), 1.0); // DoubleAddSpeed.get_ProgressFillAmount
        const setFillAddr = base.add(0x212cb18);
        const origSetFill = new NativeFunction(setFillAddr, "void", ["pointer", "float"]);
        Interceptor.replace(setFillAddr, new NativeCallback((self, _val) => {
            origSetFill(self, 1.0);
        }, "void", ["pointer", "float"]));
        console.log("[Tenants] Double Speed Always Full ON");
    }

    // 3. Unlimited SpeedUp Boost Count (AddSpeedUI + GameDataManager)
    if (CONFIG.UNLIMITED_SPEEDUP_COUNT) {
        patchRetInt(base.add(0x20b216c), 99); // AddSpeedUI.GetAddSpeedCount
        patchRetInt(base.add(0x1edc134), 0);  // GameDataManager.get_SpeedupTodayCount
        patchRetVoid(base.add(0x1ee364c));    // GameDataManager.AddSpeedupTodayCount
        console.log("[Tenants] Unlimited SpeedUp Count ON");
    }

    // 4. Unlimited Diamond (GameDataManager.get_Diamond & set_Diamond)
    if (CONFIG.UNLIMITED_DIAMOND) {
        patchRetInt(base.add(0x1ed9994), 999999);
        patchRetVoid(base.add(0x1ed99dc));
        console.log("[Tenants] Unlimited Diamond ON");
    }

    // 5. Unlimited Coin / Money (GameDataManager.GetCoin & SetCoin)
    if (CONFIG.UNLIMITED_COIN) {
        patchRetFloat(base.add(0x1edc87c), 999999999.0);
        patchRetVoid(base.add(0x1edc9a8));
        console.log("[Tenants] Unlimited Coin ON");
    }

    // 6. Remove Ads & SVIP (GameDataManager)
    if (CONFIG.REMOVE_ADS_VIP) {
        patchRetBool(base.add(0x1eda87c), true);       // get_IsRemoveAdsLeft
        patchRetInt(base.add(0x1ed9b50), 2147483647);  // get_RemoveAdsExpireClock
        patchRetBool(base.add(0x1fad374), true);       // get_CanShowSVIP
        console.log("[Tenants] Remove Ads & SVIP ON");
    }

    // 7. Income Multiplier
    if (CONFIG.INCOME_MULTIPLIER > 1.0) {
        const mult = Math.round(CONFIG.INCOME_MULTIPLIER);
        for (const off of [0x1eda564, 0x1ed9900]) {
            Interceptor.attach(base.add(off), {
                onLeave(retval) {
                    const v = retval.toInt32();
                    if (v > 0) retval.replace(v * mult);
                }
            });
        }
        console.log("[Tenants] Income x" + mult + " ON");
    }

    // 8. Free ThankVal Shop Price
    if (CONFIG.FREE_THANK_SHOP) {
        patchRetInt(base.add(0x1edd2a8), 0); // GetThankValShopPrice
        console.log("[Tenants] Free Thank Shop ON");
    }
});
