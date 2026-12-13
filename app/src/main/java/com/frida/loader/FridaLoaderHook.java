package com.frida.loader;

import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

/**
 * Helper untuk dipakai di dalam BlackBox (Non-Root Loader):
 * 1. Copy script .js pilihan user ke /storage/emulated/0/Documents/frdjs/active_loader.js
 *    sebelum BlackBoxCore.get().launchApk(pkg, userId) dipanggil.
 * 2. Panggil loadFridaGadgetIfConfigured() di hook proses virtual (BActivityThread / BaseInstrumentationDelegate)
 *    tepat sebelum Application.onCreate() game virtual dijalankan.
 */
public class FridaLoaderHook {
    private static final String TAG = "BlackBoxFridaLoader";
    public static final String ACTIVE_SCRIPT_PATH = "/storage/emulated/0/Documents/frdjs/active_loader.js";
    private static volatile boolean loaded = false;

    public static boolean prepareActiveScript(String sourceJsPath) {
        if (sourceJsPath == null || sourceJsPath.isEmpty()) return false;
        File src = new File(sourceJsPath);
        if (!src.exists()) return false;
        File dst = new File(ACTIVE_SCRIPT_PATH);
        if (dst.getParentFile() != null) dst.getParentFile().mkdirs();
        try (FileInputStream fis = new FileInputStream(src);
             FileOutputStream fos = new FileOutputStream(dst, false)) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = fis.read(buf)) > 0) {
                fos.write(buf, 0, n);
            }
            fos.flush();
            return true;
        } catch (Exception e) {
            Log.e(TAG, "Gagal menyalin script: " + e.getMessage());
            return false;
        }
    }

    public static synchronized void loadFridaGadget() {
        if (loaded) return;
        File active = new File(ACTIVE_SCRIPT_PATH);
        if (!active.exists()) {
            Log.i(TAG, "active_loader.js tidak ditemukan, skip gadget.");
            return;
        }
        try {
            System.loadLibrary("frida-gadget");
            loaded = true;
            Log.i(TAG, "frida-gadget berhasil dimuat untuk: " + ACTIVE_SCRIPT_PATH);
        } catch (Throwable t) {
            Log.e(TAG, "Gagal memuat frida-gadget: " + t.getMessage());
        }
    }
}
