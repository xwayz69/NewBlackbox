package com.frida.loader;

import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;

public class FridaLoaderHook {
    private static final String TAG = "BlackBoxFridaLoader";
    public static final String ACTIVE_SCRIPT_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_loader.js";
    public static final String FALLBACK_SCRIPT_PATH = "/storage/emulated/0/Documents/frdjs/active_loader.js";
    public static final String TARGET_PKG_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_target.txt";
    private static volatile boolean loaded = false;

    private static void sendHookLog(final String msg) {
        new Thread(new Runnable() {
            @Override
            public void run() {
                try (Socket s = new Socket()) {
                    s.connect(new InetSocketAddress("127.0.0.1", 27052), 800);
                    OutputStream os = s.getOutputStream();
                    os.write(("LOG:" + msg + "\n").getBytes(StandardCharsets.UTF_8));
                    os.flush();
                } catch (Throwable ignored) {
                }
            }
        }).start();
    }

    public static void setTargetPackage(String pkg) {
        try (FileOutputStream fos = new FileOutputStream(TARGET_PKG_PATH, false)) {
            fos.write((pkg == null ? "" : pkg.trim()).getBytes(StandardCharsets.UTF_8));
            fos.flush();
        } catch (Exception ignored) {
        }
    }

    public static void clearTargetPackage() {
        try {
            File f = new File(TARGET_PKG_PATH);
            if (f.exists()) f.delete();
        } catch (Exception ignored) {
        }
    }

    public static void clearActiveScript() {
        clearTargetPackage();
        try {
            File f = new File(ACTIVE_SCRIPT_PATH);
            if (f.exists()) f.delete();
        } catch (Exception ignored) {
        }
    }

    public static String getTargetPackage() {
        try {
            File f = new File(TARGET_PKG_PATH);
            if (!f.exists()) return "";
            try (BufferedReader br = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8))) {
                String line = br.readLine();
                return line == null ? "" : line.trim();
            }
        } catch (Exception e) {
            return "";
        }
    }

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
        loadFridaGadget(null);
    }

    public static synchronized void loadFridaGadget(String packageName) {
        if (loaded) return;
        String targetPkg = getTargetPackage();
        if ("NONE".equals(targetPkg)) {
            sendHookLog("[Hook] Mode Standar aktif, skip mod.");
            return;
        }
        if (packageName != null && !targetPkg.isEmpty() && !targetPkg.equals(packageName)) {
            Log.i(TAG, "Skip gadget untuk " + packageName + " (target: " + targetPkg + ")");
            return;
        }
        File active = new File(ACTIVE_SCRIPT_PATH);
        if (!active.exists()) {
            File fallback = new File(FALLBACK_SCRIPT_PATH);
            if (!fallback.exists()) {
                Log.i(TAG, "active_loader.js tidak ditemukan, skip gadget.");
                sendHookLog("[Hook] active_loader.js TIDAK ADA, skip gadget!");
                return;
            }
        }
        try {
            sendHookLog("[Hook] Memuat libloader_rt.so...");
            System.loadLibrary("loader_rt");
            loaded = true;
            Log.i(TAG, "loader_rt berhasil dimuat.");
            sendHookLog("[Hook] libloader_rt.so BERHASIL dimuat!");
        } catch (Throwable t) {
            Log.e(TAG, "Gagal memuat loader_rt: " + t.getMessage());
            sendHookLog("[Hook ERR] " + t.getClass().getSimpleName() + ": " + t.getMessage());
        }
    }
}
