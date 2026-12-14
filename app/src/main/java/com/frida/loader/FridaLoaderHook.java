package com.frida.loader;

import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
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
    public static final String ACTIVE_NATIVE_JSON = "/data/user/0/top.niunaijun.blackbox/files/active_native.json";
    public static final String ACTIVE_NATIVE_CFG = "/data/user/0/top.niunaijun.blackbox/files/active_native.cfg";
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
            File f1 = new File(ACTIVE_SCRIPT_PATH);
            if (f1.exists()) f1.delete();
            File f2 = new File(ACTIVE_NATIVE_JSON);
            if (f2.exists()) f2.delete();
            File f3 = new File(ACTIVE_NATIVE_CFG);
            if (f3.exists()) f3.delete();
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

    public static boolean writeNativeCfgFromJson(String jsonStr) {
        try {
            JSONObject root = new JSONObject(jsonStr);
            String defaultLib = root.optString("lib", "libil2cpp.so");
            JSONArray arr = root.optJSONArray("patches");
            if (arr == null) return false;
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < arr.length(); i++) {
                JSONObject o = arr.getJSONObject(i);
                String id = o.optString("id", "p" + i).replace('\t', ' ');
                String label = o.optString("label", id).replace('\t', ' ');
                String type = o.optString("type", "patch");
                String lib = o.optString("lib", defaultLib);
                String offset = o.optString("offset", "0x0");
                String hex = o.optString("hex", "");
                double val = o.optDouble("value", 0.0);
                boolean enabled = o.optBoolean("enabled", false);
                sb.append(id).append('\t')
                        .append(label).append('\t')
                        .append(type).append('\t')
                        .append(lib).append('\t')
                        .append(offset).append('\t')
                        .append(hex).append('\t')
                        .append(val).append('\t')
                        .append(enabled ? "1" : "0").append('\n');
            }
            File cfg = new File(ACTIVE_NATIVE_CFG);
            if (cfg.getParentFile() != null) cfg.getParentFile().mkdirs();
            try (FileOutputStream fos = new FileOutputStream(cfg, false)) {
                fos.write(sb.toString().getBytes(StandardCharsets.UTF_8));
                fos.flush();
            }
            return true;
        } catch (Exception e) {
            Log.e(TAG, "Gagal parse native json: " + e.getMessage());
            return false;
        }
    }

    public static boolean prepareActiveScript(String sourcePath) {
        if (sourcePath == null || sourcePath.isEmpty()) return false;
        File src = new File(sourcePath);
        if (!src.exists()) return false;

        if (sourcePath.endsWith(".json")) {
            try {
                ByteArrayOutputStream bos = new ByteArrayOutputStream();
                try (FileInputStream fis = new FileInputStream(src)) {
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = fis.read(buf)) > 0) bos.write(buf, 0, n);
                }
                String jsonStr = new String(bos.toByteArray(), StandardCharsets.UTF_8);
                File dstJson = new File(ACTIVE_NATIVE_JSON);
                if (dstJson.getParentFile() != null) dstJson.getParentFile().mkdirs();
                try (FileOutputStream fos = new FileOutputStream(dstJson, false)) {
                    fos.write(jsonStr.getBytes(StandardCharsets.UTF_8));
                    fos.flush();
                }
                File oldJs = new File(ACTIVE_SCRIPT_PATH);
                if (oldJs.exists()) oldJs.delete();
                return writeNativeCfgFromJson(jsonStr);
            } catch (Exception e) {
                Log.e(TAG, "Gagal menyalin native json: " + e.getMessage());
                return false;
            }
        }

        File oldJson = new File(ACTIVE_NATIVE_JSON);
        if (oldJson.exists()) oldJson.delete();
        File oldCfg = new File(ACTIVE_NATIVE_CFG);
        if (oldCfg.exists()) oldCfg.delete();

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
            Log.i(TAG, "Skip mod untuk " + packageName + " (target: " + targetPkg + ")");
            return;
        }
        File nativeCfg = new File(ACTIVE_NATIVE_CFG);
        if (nativeCfg.exists()) {
            try {
                sendHookLog("[Hook] Memuat libnative_mod.so (Kitty+Dobby)...");
                System.loadLibrary("native_mod");
                loaded = true;
                Log.i(TAG, "native_mod berhasil dimuat.");
                sendHookLog("[Hook] libnative_mod.so BERHASIL dimuat!");
            } catch (Throwable t) {
                Log.e(TAG, "Gagal memuat native_mod: " + t.getMessage());
                sendHookLog("[Hook ERR] " + t.getClass().getSimpleName() + ": " + t.getMessage());
            }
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
