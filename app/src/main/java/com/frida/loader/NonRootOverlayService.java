package com.frida.loader;

import android.app.ActivityManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class NonRootOverlayService extends Service {

    private static final String CHANNEL_ID = "frida_nonroot_channel";
    private static final String FRDJS_DIR = "/storage/emulated/0/Documents/frdjs";
    private static final int BRIDGE_PORT = 27052;

    private WindowManager wm;
    private EspCanvasView espView;
    private View menuRoot;
    private ImGuiOverlayView imGuiView;
    private WindowManager.LayoutParams menuParams;
    private LinearLayout jsMenuContainer;
    private Button scriptPickBtn;
    private TextView logView;
    private ScrollView logScroll;

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final StringBuilder logBuffer = new StringBuilder();
    private final Map<String, String> jsConfigMap = new LinkedHashMap<>();
    private final List<File> scriptFiles = new ArrayList<>();
    private int scriptIndex = 0;
    private String currentScriptPath = "";
    private volatile boolean bridgeConnected = false;
    private boolean espOn = true;
    private boolean snaplinesOn = true;
    private boolean skeletonOn = true;
    private final Runnable debouncedSaveRunnable = new Runnable() {
        @Override public void run() {
            saveJsConfigToFile();
            if ("NONE".equals(FridaLoaderHook.getTargetPackage())) {
                FridaLoaderHook.clearTargetPackage();
            }
            if (FridaLoaderHook.prepareActiveScript(currentScriptPath)) {
                appendLog("[ImGui] active_loader.js updated");
            }
        }
    };

    private ServerSocket bridgeServer;
    private volatile boolean running = true;
    private long startTimeMs = 0L;
    private boolean sawVirtualProcess = false;
    private final Runnable gameWatchRunnable = new Runnable() {
        @Override public void run() {
            if (!running) return;
            boolean hasVirtual = false;
            boolean virtualForeground = false;
            try {
                ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
                if (am != null) {
                    List<ActivityManager.RunningAppProcessInfo> procs = am.getRunningAppProcesses();
                    if (procs != null) {
                        for (ActivityManager.RunningAppProcessInfo p : procs) {
                            if (p.processName != null && p.processName.contains(":p")) {
                                hasVirtual = true;
                                if (p.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_VISIBLE) {
                                    virtualForeground = true;
                                }
                                break;
                            }
                        }
                    }
                }
            } catch (Throwable ignored) {
            }
            if (hasVirtual) {
                sawVirtualProcess = true;
                int vis = virtualForeground ? View.VISIBLE : View.GONE;
                if (espView != null && espView.getVisibility() != vis) espView.setVisibility(vis);
                if (menuRoot != null && menuRoot.getVisibility() != vis) menuRoot.setVisibility(vis);
            } else if (sawVirtualProcess || (System.currentTimeMillis() - startTimeMs > 15000L)) {
                stopSelf();
                return;
            }
            mainHandler.postDelayed(this, 1500L);
        }
    };

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        stopSelf();
        super.onTaskRemoved(rootIntent);
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        startTimeMs = System.currentTimeMillis();
        startForegroundNotification();
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        setupEspLayer();
        setupMenuLayer();
        startBridgeServer();
        scanScripts();
        mainHandler.postDelayed(gameWatchRunnable, 2000L);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        startTimeMs = System.currentTimeMillis();
        sawVirtualProcess = false;
        bridgeConnected = false;
        if (espView != null) {
            espView.setHudText("[Overlay] Menunggu Hook...");
            espView.setFovRadius(0f);
            espView.setEntities(new java.util.ArrayList<EspCanvasView.EspEntity>());
        }
        if (imGuiView != null) {
            imGuiView.updateLootList("");
        }
        scanScripts();
        return START_NOT_STICKY;
    }

    private void startForegroundNotification() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel ch = new NotificationChannel(
                    CHANNEL_ID, "BlackBox Frida Overlay", NotificationManager.IMPORTANCE_LOW);
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null) nm.createNotificationChannel(ch);
        }
        Notification.Builder nb = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);
        nb.setContentTitle("BlackBox Frida Loader Aktif")
                .setContentText("Non-Root Bridge 127.0.0.1:" + BRIDGE_PORT)
                .setSmallIcon(android.R.drawable.ic_menu_manage);
        startForeground(202, nb.build());
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable roundedBg(int fillColor, int strokeColor, int radiusDp) {
        GradientDrawable gd = new GradientDrawable();
        gd.setColor(fillColor);
        gd.setCornerRadius(dp(radiusDp));
        if (strokeColor != 0) gd.setStroke(dp(1), strokeColor);
        return gd;
    }

    private void setupEspLayer() {
        espView = new EspCanvasView(this);
        int type = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                : WindowManager.LayoutParams.TYPE_PHONE;
        WindowManager.LayoutParams p = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                type,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT
        );
        if (Build.VERSION.SDK_INT >= 28) {
            p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }
        wm.addView(espView, p);
    }

    private void setupMenuLayer() {
        int type = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                : WindowManager.LayoutParams.TYPE_PHONE;

        menuParams = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                type,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE,
                PixelFormat.TRANSLUCENT
        );
        menuParams.gravity = Gravity.TOP | Gravity.LEFT;
        menuParams.x = dp(16);
        menuParams.y = dp(90);

        FrameLayout root = new FrameLayout(this);
        LinearLayout wrapper = new LinearLayout(this);
        wrapper.setOrientation(LinearLayout.VERTICAL);

        Button pillBtn = new Button(this);
        pillBtn.setText("FRIDA");
        pillBtn.setTextColor(Color.parseColor("#38BDF8"));
        pillBtn.setTextSize(12);
        pillBtn.setTypeface(Typeface.DEFAULT_BOLD);
        pillBtn.setBackground(roundedBg(0xE6111827, 0xFF38BDF8, 18));
        pillBtn.setPadding(dp(14), dp(6), dp(14), dp(6));

        final LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackground(roundedBg(0xEB0F172A, 0xFF334155, 10));
        panel.setPadding(dp(12), dp(10), dp(12), dp(10));
        panel.setVisibility(View.GONE);

        TextView title = new TextView(this);
        title.setText("BlackBox Non-Root Loader");
        title.setTextColor(Color.parseColor("#38BDF8"));
        title.setTextSize(14);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        panel.addView(title);

        scriptPickBtn = new Button(this);
        scriptPickBtn.setText("Script: (Tap untuk pilih .js)");
        scriptPickBtn.setTextColor(Color.WHITE);
        scriptPickBtn.setTextSize(11);
        scriptPickBtn.setBackground(roundedBg(0xFF1E293B, 0xFF38BDF8, 6));
        scriptPickBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                cycleScript();
            }
        });
        LinearLayout.LayoutParams splp = new LinearLayout.LayoutParams(dp(260), dp(36));
        splp.topMargin = dp(6);
        splp.bottomMargin = dp(4);
        panel.addView(scriptPickBtn, splp);

        Switch espSwitch = new Switch(this);
        espSwitch.setText("ESP WorldToScreen  ");
        espSwitch.setTextColor(Color.WHITE);
        espSwitch.setChecked(true);
        espSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean isChecked) {
                if (espView != null) espView.setEspEnabled(isChecked);
            }
        });
        panel.addView(espSwitch);

        Switch lineSwitch = new Switch(this);
        lineSwitch.setText("ESP Snaplines  ");
        lineSwitch.setTextColor(Color.WHITE);
        lineSwitch.setChecked(true);
        lineSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean isChecked) {
                if (espView != null) espView.setSnaplinesEnabled(isChecked);
            }
        });
        panel.addView(lineSwitch);

        Switch skelSwitch = new Switch(this);
        skelSwitch.setText("ESP Skeleton  ");
        skelSwitch.setTextColor(Color.WHITE);
        skelSwitch.setChecked(true);
        skelSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean isChecked) {
                if (espView != null) espView.setSkeletonEnabled(isChecked);
            }
        });
        panel.addView(skelSwitch);

        TextView jsHeader = new TextView(this);
        jsHeader.setText("--- Fitur Script JS ---");
        jsHeader.setTextColor(Color.parseColor("#FBBF24"));
        jsHeader.setTextSize(11);
        jsHeader.setPadding(0, dp(4), 0, dp(4));
        panel.addView(jsHeader);

        ScrollView jsScroll = new ScrollView(this);
        jsMenuContainer = new LinearLayout(this);
        jsMenuContainer.setOrientation(LinearLayout.VERTICAL);
        jsScroll.addView(jsMenuContainer);
        panel.addView(jsScroll, new LinearLayout.LayoutParams(dp(260), dp(160)));

        logScroll = new ScrollView(this);
        logView = new TextView(this);
        logView.setTextColor(Color.parseColor("#A7F3D0"));
        logView.setTextSize(10);
        logView.setTypeface(Typeface.MONOSPACE);
        logView.setText("[NonRoot] Bridge 127.0.0.1:" + BRIDGE_PORT + "\n");
        logScroll.setBackground(roundedBg(0xFF020617, 0xFF1E293B, 6));
        logScroll.setPadding(dp(6), dp(6), dp(6), dp(6));
        logScroll.addView(logView);
        LinearLayout.LayoutParams logLp = new LinearLayout.LayoutParams(dp(260), dp(70));
        logLp.topMargin = dp(6);
        panel.addView(logScroll, logLp);

        LinearLayout btnRow = new LinearLayout(this);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);
        btnRow.setPadding(0, dp(8), 0, 0);

        Button applyBtn = new Button(this);
        applyBtn.setText("Apply");
        applyBtn.setTextColor(Color.WHITE);
        applyBtn.setTextSize(11);
        applyBtn.setBackground(roundedBg(0xFF0284C7, 0, 6));
        applyBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                saveJsConfigToFile();
                if ("NONE".equals(FridaLoaderHook.getTargetPackage())) {
                    FridaLoaderHook.clearTargetPackage();
                }
                if (FridaLoaderHook.prepareActiveScript(currentScriptPath)) {
                    appendLog("[Apply] active_loader.js updated (hot-reload)");
                } else {
                    appendLog("[ERR] Gagal update active_loader.js");
                }
            }
        });

        Button testEspBtn = new Button(this);
        testEspBtn.setText("Test ESP");
        testEspBtn.setTextColor(Color.WHITE);
        testEspBtn.setTextSize(11);
        testEspBtn.setBackground(roundedBg(0xFF7C3AED, 0, 6));
        testEspBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (espView != null) {
                    int w = espView.getWidth() > 0 ? espView.getWidth() : 1080;
                    int h = espView.getHeight() > 0 ? espView.getHeight() : 1920;
                    List<EspCanvasView.EspEntity> demo = new ArrayList<>();
                    demo.add(new EspCanvasView.EspEntity(w * 0.5f, h * 0.45f, 110f, 170f, "TEST TARGET", Color.RED));
                    espView.setEntities(demo);
                    espView.setHudText("Non-Root Bridge OK | " + w + "x" + h);
                }
            }
        });

        Button stopBtn = new Button(this);
        stopBtn.setText("Tutup");
        stopBtn.setTextColor(Color.WHITE);
        stopBtn.setTextSize(11);
        stopBtn.setBackground(roundedBg(0xFFDC2626, 0, 6));
        stopBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                stopSelf();
            }
        });

        LinearLayout.LayoutParams lp1 = new LinearLayout.LayoutParams(0, dp(36), 1f);
        lp1.rightMargin = dp(4);
        LinearLayout.LayoutParams lp2 = new LinearLayout.LayoutParams(0, dp(36), 1f);
        lp2.rightMargin = dp(4);
        LinearLayout.LayoutParams lp3 = new LinearLayout.LayoutParams(0, dp(36), 1f);
        btnRow.addView(applyBtn, lp1);
        btnRow.addView(testEspBtn, lp2);
        btnRow.addView(stopBtn, lp3);
        panel.addView(btnRow);

        Button catalogBtn = new Button(this);
        catalogBtn.setText("Buka Katalog Mod");
        catalogBtn.setTextColor(Color.WHITE);
        catalogBtn.setTextSize(11);
        catalogBtn.setBackground(roundedBg(0xFF0F766E, 0, 6));
        catalogBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                Intent i = new Intent(NonRootOverlayService.this, FridaCatalogActivity.class);
                i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                startActivity(i);
                panel.setVisibility(View.GONE);
                pillBtn.setVisibility(View.VISIBLE);
            }
        });
        LinearLayout.LayoutParams catLp = new LinearLayout.LayoutParams(-1, dp(34));
        catLp.topMargin = dp(6);
        panel.addView(catalogBtn, catLp);

        wrapper.addView(pillBtn, new LinearLayout.LayoutParams(-2, -2));
        if (ImGuiOverlayView.isNativeReady()) {
            imGuiView = new ImGuiOverlayView(this);
            imGuiView.setVisibility(View.GONE);
            imGuiView.setEventListener(new ImGuiOverlayView.EventListener() {
                @Override public void onToggle(String id, boolean value) {
                    if ("__esp_enabled".equals(id)) {
                        espOn = value;
                        if (espView != null) espView.setEspEnabled(value);
                    } else if ("__esp_snaplines".equals(id)) {
                        snaplinesOn = value;
                        if (espView != null) espView.setSnaplinesEnabled(value);
                    } else if ("__esp_skeleton".equals(id)) {
                        skeletonOn = value;
                        if (espView != null) espView.setSkeletonEnabled(value);
                    } else {
                        jsConfigMap.put(id, value ? "true" : "false");
                        mainHandler.removeCallbacks(debouncedSaveRunnable);
                        mainHandler.postDelayed(debouncedSaveRunnable, 300L);
                    }
                }

                @Override public void onSlider(String id, float value) {
                    String upper = id.toUpperCase(Locale.US);
                    boolean isFrac = upper.contains("FOV") || upper.contains("SMOOTH") || value <= 1.0f;
                    boolean isDist = !isFrac && upper.contains("DISTANCE");
                    String formatted = isFrac
                            ? String.format(Locale.US, "%.2f", value)
                            : (isDist ? String.valueOf(Math.round(value)) : String.format(Locale.US, "%.1f", value));
                    jsConfigMap.put(id, formatted);
                    if (upper.contains("FOV") && espView != null) {
                        espView.setFovRadius(value);
                    }
                    mainHandler.removeCallbacks(debouncedSaveRunnable);
                    mainHandler.postDelayed(debouncedSaveRunnable, 450L);
                }

                @Override public void onAction(String action) {
                    if ("close".equals(action)) {
                        imGuiView.setVisibility(View.GONE);
                    } else if ("stop".equals(action)) {
                        stopSelf();
                    } else if ("catalog".equals(action)) {
                        Intent i = new Intent(NonRootOverlayService.this, FridaCatalogActivity.class);
                        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                        startActivity(i);
                        imGuiView.setVisibility(View.GONE);
                    } else if (action != null && action.startsWith("tp_coord:")) {
                        String coords = action.substring(9).replace(',', '\t') + "\t" + System.currentTimeMillis() + "\n";
                        try (FileOutputStream fos = new FileOutputStream("/data/user/0/top.niunaijun.blackbox/files/active_tp_cmd.txt", false)) {
                            fos.write(coords.getBytes(StandardCharsets.UTF_8));
                            fos.flush();
                            appendLog("[TP] Mengirim koordinat: " + action.substring(9));
                        } catch (Exception ignored) {}
                    }
                }
            });
            wrapper.addView(imGuiView, new LinearLayout.LayoutParams(dp(310), dp(410)));
        } else {
            wrapper.addView(panel, new LinearLayout.LayoutParams(dp(284), -2));
        }
        root.addView(wrapper);
        menuRoot = root;

        pillBtn.setOnTouchListener(new View.OnTouchListener() {
            private int initX, initY;
            private float startX, startY;
            private boolean moved;

            @Override
            public boolean onTouch(View v, MotionEvent ev) {
                switch (ev.getAction()) {
                    case MotionEvent.ACTION_DOWN:
                        initX = menuParams.x;
                        initY = menuParams.y;
                        startX = ev.getRawX();
                        startY = ev.getRawY();
                        moved = false;
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        float dx = ev.getRawX() - startX;
                        float dy = ev.getRawY() - startY;
                        if (Math.abs(dx) > 10 || Math.abs(dy) > 10) {
                            moved = true;
                            menuParams.x = Math.max(0, Math.round(initX + dx));
                            menuParams.y = Math.max(0, Math.round(initY + dy));
                            wm.updateViewLayout(menuRoot, menuParams);
                        }
                        return true;
                    case MotionEvent.ACTION_UP:
                        if (!moved) {
                            View target = (imGuiView != null) ? imGuiView : panel;
                            target.setVisibility(target.getVisibility() == View.VISIBLE ? View.GONE : View.VISIBLE);
                        }
                        return true;
                }
                return false;
            }
        });

        wm.addView(menuRoot, menuParams);
    }

    private void scanScripts() {
        scriptFiles.clear();
        java.util.Set<String> seen = new java.util.HashSet<>();
        File[] dirs = new File[] { new File(getFilesDir(), "mods"), new File(FRDJS_DIR) };
        for (File dir : dirs) {
            File[] list = dir.listFiles();
            if (list != null) {
                Arrays.sort(list);
                for (File f : list) {
                    String name = f.getName();
                    if (f.isFile() && (name.endsWith(".js") || name.endsWith(".json"))
                            && !"active_loader.js".equals(name)
                            && !"active_native.json".equals(name)
                            && !"catalog.json".equals(name)
                            && seen.add(name)) {
                        scriptFiles.add(f);
                    }
                }
            }
        }
        File activeNative = new File(FridaLoaderHook.ACTIVE_NATIVE_JSON);
        if (activeNative.exists()) {
            selectScript(activeNative);
            return;
        }
        if (!scriptFiles.isEmpty()) {
            if (scriptIndex >= scriptFiles.size()) scriptIndex = 0;
            selectScript(scriptFiles.get(scriptIndex));
        } else {
            mainHandler.post(new Runnable() {
                @Override public void run() {
                    if (scriptPickBtn != null) scriptPickBtn.setText("Script: (Kosong di frdjs/)");
                }
            });
        }
    }

    private void cycleScript() {
        if (scriptFiles.isEmpty()) {
            scanScripts();
            return;
        }
        scriptIndex = (scriptIndex + 1) % scriptFiles.size();
        selectScript(scriptFiles.get(scriptIndex));
    }

    private void selectScript(final File f) {
        currentScriptPath = f.getAbsolutePath();
        FridaLoaderHook.prepareActiveScript(currentScriptPath);
        mainHandler.post(new Runnable() {
            @Override public void run() {
                if (scriptPickBtn != null) scriptPickBtn.setText("Script: " + f.getName());
            }
        });
        loadJsConfigMenu();
        appendLog("[Script] Aktif: " + f.getName());
    }

    private String readFileText(String path) {
        try {
            File f = new File(path);
            byte[] data = new byte[(int) f.length()];
            FileInputStream fis = new FileInputStream(f);
            int n = fis.read(data);
            fis.close();
            return new String(data, 0, Math.max(0, n), StandardCharsets.UTF_8);
        } catch (Exception e) {
            return "";
        }
    }

    private void loadJsConfigMenu() {
        jsConfigMap.clear();
        String content = readFileText(currentScriptPath);
        if (currentScriptPath.endsWith(".json")) {
            try {
                org.json.JSONObject root = new org.json.JSONObject(content);
                org.json.JSONArray arr = root.optJSONArray("patches");
                if (arr != null) {
                    for (int i = 0; i < arr.length(); i++) {
                        org.json.JSONObject o = arr.getJSONObject(i);
                        String id = o.optString("id", "p" + i);
                        String type = o.optString("type", "patch");
                        if ("hook_ret_int".equals(type) || "hook_ret_float".equals(type) || "esp_fov".equals(type)) {
                            if (o.has("slider") && o.optBoolean("slider", false)) {
                                jsConfigMap.put(id, String.valueOf(o.optDouble("value", 1.0)));
                            } else {
                                jsConfigMap.put(id, o.optBoolean("enabled", false) ? "true" : "false");
                            }
                        } else {
                            jsConfigMap.put(id, o.optBoolean("enabled", false) ? "true" : "false");
                        }
                    }
                }
            } catch (Exception ignored) {
            }
        } else {
            Matcher blockM = Pattern.compile("const\\s+CONFIG\\s*=\\s*\\{([\\s\\S]*?)\\};").matcher(content);
            if (blockM.find()) {
                String block = blockM.group(1);
                Matcher itemM = Pattern.compile("([A-Z0-9_]+)\\s*:\\s*(true|false|[0-9]+(?:\\.[0-9]+)?)").matcher(block);
                while (itemM.find()) {
                    jsConfigMap.put(itemM.group(1), itemM.group(2));
                }
            }
        }

        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                if (jsMenuContainer == null) return;
                jsMenuContainer.removeAllViews();
                if (jsConfigMap.isEmpty()) {
                    TextView empty = new TextView(NonRootOverlayService.this);
                    empty.setText("(Tidak ada CONFIG di script ini)");
                    empty.setTextColor(Color.parseColor("#94A3B8"));
                    empty.setTextSize(11);
                    jsMenuContainer.addView(empty);
                    return;
                }

                for (final Map.Entry<String, String> entry : jsConfigMap.entrySet()) {
                    final String key = entry.getKey();
                    final String val = entry.getValue();
                    if ("true".equals(val) || "false".equals(val)) {
                        Switch sw = new Switch(NonRootOverlayService.this);
                        sw.setText(key + "  ");
                        sw.setTextColor(Color.WHITE);
                        sw.setTextSize(11);
                        sw.setChecked("true".equals(val));
                        sw.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                            @Override public void onCheckedChanged(CompoundButton b, boolean isChecked) {
                                jsConfigMap.put(key, isChecked ? "true" : "false");
                            }
                        });
                        jsMenuContainer.addView(sw);
                    } else {
                        final TextView numLabel = new TextView(NonRootOverlayService.this);
                        numLabel.setText(key + ": " + val);
                        numLabel.setTextColor(Color.parseColor("#E2E8F0"));
                        numLabel.setTextSize(11);
                        numLabel.setPadding(0, dp(4), 0, 0);
                        jsMenuContainer.addView(numLabel);

                        double parsed = 1.0;
                        try { parsed = Double.parseDouble(val); } catch (Exception ignored) {}

                        final boolean isFrac = key.contains("FOV") || key.contains("SMOOTH") || parsed <= 1.0;
                        final boolean isDist = !isFrac && key.contains("DISTANCE");
                        final double minVal = isFrac ? 0.05 : (isDist ? 20.0 : 0.5);
                        final double stepVal = isFrac ? 0.01 : (isDist ? 10.0 : 0.5);
                        final int maxSteps = isFrac ? 95 : (isDist ? 48 : 99);

                        int initProg = (int) Math.round((parsed - minVal) / stepVal);
                        if (initProg < 0) initProg = 0;
                        if (initProg > maxSteps) initProg = maxSteps;

                        SeekBar sb = new SeekBar(NonRootOverlayService.this);
                        sb.setMax(maxSteps);
                        sb.setProgress(initProg);
                        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                            @Override
                            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                                double v = minVal + progress * stepVal;
                                String formatted;
                                if (isFrac) {
                                    formatted = String.format(Locale.US, "%.2f", v);
                                } else if (isDist) {
                                    formatted = String.valueOf((int) Math.round(v));
                                } else {
                                    formatted = String.format(Locale.US, "%.1f", v);
                                }
                                jsConfigMap.put(key, formatted);
                                numLabel.setText(key + ": " + formatted);
                                if (fromUser && "AIM_FOV".equals(key) && espView != null) {
                                    espView.setFovRadius((float) v);
                                }
                            }
                            @Override public void onStartTrackingTouch(SeekBar seekBar) {}
                            @Override public void onStopTrackingTouch(SeekBar seekBar) {}
                        });
                        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(-1, dp(26));
                        slp.bottomMargin = dp(4);
                        jsMenuContainer.addView(sb, slp);
                    }
                }
                syncImGuiMenuData();
            }
        });
    }

    private static String resolveMenuTab(String key) {
        if (key == null) return "Mods";
        String lower = key.toLowerCase(Locale.US);
        if (lower.startsWith("esp_") || lower.contains("_esp")) return "ESP";
        if (lower.startsWith("aim_") || lower.contains("_aim")) return "Aim";
        if (lower.startsWith("tp_") || lower.contains("teleport")) return "TP";
        return "Mods";
    }

    private void syncImGuiMenuData() {
        if (imGuiView == null) return;
        boolean hasEsp = false;
        for (String key : jsConfigMap.keySet()) {
            String lower = key.toLowerCase(Locale.US);
            if (lower.startsWith("esp_") || lower.contains("_esp")) {
                hasEsp = true;
                break;
            }
        }
        StringBuilder sb = new StringBuilder();
        if (hasEsp) {
            sb.append("__esp_enabled\tESP WorldToScreen\ttoggle\t").append(espOn ? "1" : "0").append("\tESP\n");
            sb.append("__esp_snaplines\tESP Snaplines\ttoggle\t").append(snaplinesOn ? "1" : "0").append("\tESP\n");
            sb.append("__esp_skeleton\tESP Skeleton\ttoggle\t").append(skeletonOn ? "1" : "0").append("\tESP\n");
        }
        for (Map.Entry<String, String> entry : jsConfigMap.entrySet()) {
            String key = entry.getKey();
            String val = entry.getValue();
            String tab = resolveMenuTab(key);
            if ("true".equals(val) || "false".equals(val)) {
                sb.append(key).append("\t").append(key).append("\ttoggle\t")
                        .append("true".equals(val) ? "1" : "0").append("\t").append(tab).append("\n");
            } else {
                double parsed = 1.0;
                try { parsed = Double.parseDouble(val); } catch (Exception ignored) {}
                String upper = key.toUpperCase(Locale.US);
                boolean isFrac = upper.contains("FOV") || upper.contains("SMOOTH") || parsed <= 1.0;
                boolean isDist = !isFrac && (upper.contains("DISTANCE") || upper.contains("TP_"));
                double minVal = isFrac ? 0.05 : (isDist ? 5.0 : 0.5);
                double stepVal = isFrac ? 0.01 : (isDist ? 1.0 : 0.5);
                double maxVal = isFrac ? 1.0 : (isDist ? 150.0 : 50.0);
                if (upper.contains("FOV") && espView != null) {
                    espView.setFovRadius((float) parsed);
                }
                sb.append(key).append("\t").append(key).append("\tslider\t")
                        .append(val).append("\t").append(minVal).append("\t")
                        .append(maxVal).append("\t").append(stepVal).append("\t").append(tab).append("\n");
            }
        }
        String status = bridgeConnected
                ? "Bridge: Terhubung (" + jsConfigMap.size() + " fitur)"
                : "Bridge: Menunggu Native Mod (" + jsConfigMap.size() + " fitur)";
        imGuiView.updateMenuData(status, bridgeConnected, sb.toString());
    }

    private void saveJsConfigToFile() {
        if (jsConfigMap.isEmpty() || currentScriptPath.isEmpty()) return;
        try {
            String content = readFileText(currentScriptPath);
            if (content.isEmpty()) return;
            if (currentScriptPath.endsWith(".json")) {
                org.json.JSONObject root = new org.json.JSONObject(content);
                org.json.JSONArray arr = root.optJSONArray("patches");
                if (arr != null) {
                    for (int i = 0; i < arr.length(); i++) {
                        org.json.JSONObject o = arr.getJSONObject(i);
                        String id = o.optString("id", "p" + i);
                        String val = jsConfigMap.get(id);
                        if (val == null) continue;
                        if ("true".equals(val) || "false".equals(val)) {
                            o.put("enabled", "true".equals(val));
                        } else {
                            try {
                                o.put("value", Double.parseDouble(val));
                                o.put("enabled", true);
                            } catch (Exception ignored) {}
                        }
                    }
                }
                content = root.toString(2);
                FridaLoaderHook.writeNativeCfgFromJson(content);
            } else {
                for (Map.Entry<String, String> e : jsConfigMap.entrySet()) {
                    content = content.replaceAll(
                            "(" + Pattern.quote(e.getKey()) + "\\s*:\\s*)(true|false|[0-9]+(?:\\.[0-9]+)?)",
                            "$1" + e.getValue()
                    );
                }
            }
            FileOutputStream fos = new FileOutputStream(currentScriptPath, false);
            fos.write(content.getBytes(StandardCharsets.UTF_8));
            fos.flush();
            fos.close();
        } catch (Exception e) {
            appendLog("[ERR] Save config: " + e.getMessage());
        }
    }

    private void appendLog(final String msg) {
        mainHandler.post(new Runnable() {
            @Override public void run() {
                if (logView == null) return;
                if (logBuffer.length() > 3000) logBuffer.delete(0, 1500);
                logBuffer.append(msg).append('\n');
                logView.setText(logBuffer.toString());
                if (logScroll != null) {
                    logScroll.post(new Runnable() {
                        @Override public void run() { logScroll.fullScroll(View.FOCUS_DOWN); }
                    });
                }
            }
        });
    }

    private void startBridgeServer() {
        new Thread(new Runnable() {
            @Override public void run() {
                while (running) {
                    try {
                        bridgeServer = new ServerSocket();
                        bridgeServer.setReuseAddress(true);
                        bridgeServer.bind(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), BRIDGE_PORT), 16);
                        while (running) {
                            final Socket client = bridgeServer.accept();
                            new Thread(new Runnable() {
                                @Override public void run() { handleBridgeClient(client); }
                            }).start();
                        }
                    } catch (Exception e) {
                        appendLog("[Bridge] Bind retry: " + e.getMessage());
                        try { if (bridgeServer != null) bridgeServer.close(); } catch (Exception ignored) {}
                        try { Thread.sleep(500); } catch (InterruptedException ignored) {}
                    }
                }
            }
        }).start();
    }

    private void applyEspJson(String jsonStr) {
        try {
            JSONArray arr = new JSONArray(jsonStr);
            int vw = (espView != null && espView.getWidth() > 0) ? espView.getWidth() : 1080;
            int vh = (espView != null && espView.getHeight() > 0) ? espView.getHeight() : 1920;
            List<EspCanvasView.EspEntity> list = new ArrayList<>();
            for (int i = 0; i < arr.length(); i++) {
                JSONObject o = arr.getJSONObject(i);
                boolean norm = o.optBoolean("norm", false);
                float x = (float) o.optDouble("x", 0) * (norm ? vw : 1f);
                float y = (float) o.optDouble("y", 0) * (norm ? vh : 1f);
                float w = (float) o.optDouble("w", norm ? 0.05 : 60) * (norm ? vw : 1f);
                float h = (float) o.optDouble("h", norm ? 0.10 : 90) * (norm ? vh : 1f);
                String label = o.optString("label", "");
                int color = Color.RED;
                try { color = Color.parseColor(o.optString("color", "#EF4444")); } catch (Exception ignored) {}
                float[] bones = null;
                JSONArray bonesArr = o.optJSONArray("bones");
                if (bonesArr != null && bonesArr.length() >= 4) {
                    int len = bonesArr.length() - (bonesArr.length() % 4);
                    bones = new float[len];
                    for (int b = 0; b < len; b += 4) {
                        bones[b] = (float) bonesArr.optDouble(b, 0) * (norm ? vw : 1f);
                        bones[b + 1] = (float) bonesArr.optDouble(b + 1, 0) * (norm ? vh : 1f);
                        bones[b + 2] = (float) bonesArr.optDouble(b + 2, 0) * (norm ? vw : 1f);
                        bones[b + 3] = (float) bonesArr.optDouble(b + 3, 0) * (norm ? vh : 1f);
                    }
                }
                list.add(new EspCanvasView.EspEntity(x, y, w, h, label, color, bones));
            }
            if (espView != null) espView.setEntities(list);
        } catch (Exception ignored) {}
    }

    private void handleBridgeClient(Socket client) {
        try {
            BufferedReader br = new BufferedReader(new InputStreamReader(client.getInputStream()));
            String reqLine = br.readLine();
            if (reqLine == null) {
                client.close();
                return;
            }
            if (reqLine.startsWith("ESP:") || reqLine.startsWith("HUD:") || reqLine.startsWith("FOV:") || reqLine.startsWith("LOG:") || reqLine.startsWith("LOOTS:")) {
                bridgeConnected = true;
                mainHandler.post(new Runnable() {
                    @Override public void run() { syncImGuiMenuData(); }
                });
                appendLog("[Bridge] Script JS terhubung!");
                String line = reqLine;
                do {
                    if (line.startsWith("ESP:")) applyEspJson(line.substring(4));
                    else if (line.startsWith("LOOTS:") && imGuiView != null) {
                        imGuiView.updateLootList(line.substring(6).replace(';', '\n').replace('|', '\t'));
                    }
                    else if (line.startsWith("HUD:") && espView != null) espView.setHudText(line.substring(4));
                    else if (line.startsWith("FOV:") && espView != null) {
                        try { espView.setFovRadius(Float.parseFloat(line.substring(4).trim())); } catch (Exception ignored) {}
                    } else if (line.startsWith("LOG:")) appendLog(line.substring(4));
                } while (running && (line = br.readLine()) != null);
                client.close();
                return;
            }
            OutputStream os = client.getOutputStream();
            os.write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK".getBytes());
            os.flush();
            client.close();
        } catch (Exception ignored) {}
    }

    @Override
    public void onDestroy() {
        running = false;
        mainHandler.removeCallbacks(gameWatchRunnable);
        try { if (bridgeServer != null) bridgeServer.close(); } catch (Exception ignored) {}
        try { if (imGuiView != null) imGuiView.releaseImGui(); } catch (Exception ignored) {}
        try { if (espView != null) wm.removeView(espView); } catch (Exception ignored) {}
        try { if (menuRoot != null) wm.removeView(menuRoot); } catch (Exception ignored) {}
        super.onDestroy();
    }
}
