package com.frida.loader;

import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;

public class FridaLoaderHook {
    private static final String TAG = "BlackBoxFridaLoader";
    public static final String ACTIVE_SCRIPT_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_loader.js";
    public static final String FALLBACK_SCRIPT_PATH = "/storage/emulated/0/Documents/frdjs/active_loader.js";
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
            File fallback = new File(FALLBACK_SCRIPT_PATH);
            if (!fallback.exists()) {
                Log.i(TAG, "active_loader.js tidak ditemukan, skip gadget.");
                sendHookLog("[Hook] active_loader.js TIDAK ADA, skip gadget!");
                return;
            }
        }
        try {
            sendHookLog("[Hook] Memuat libfrida-gadget.so...");
            System.loadLibrary("frida-gadget");
            loaded = true;
            Log.i(TAG, "frida-gadget berhasil dimuat.");
            sendHookLog("[Hook] libfrida-gadget.so BERHASIL dimuat!");
        } catch (Throwable t) {
            Log.e(TAG, "Gagal memuat frida-gadget: " + t.getMessage());
            sendHookLog("[Hook ERR] " + t.getClass().getSimpleName() + ": " + t.getMessage());
        }
    }
}
