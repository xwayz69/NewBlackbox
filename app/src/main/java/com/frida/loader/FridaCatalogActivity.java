package com.frida.loader;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.text.Editable;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import top.niunaijun.blackbox.BlackBoxCore;
import top.niunaijun.blackbox.core.env.BEnvironment;
import top.niunaijun.blackbox.entity.pm.InstallResult;

public class FridaCatalogActivity extends Activity {

    private static final String CATALOG_URL =
            "https://raw.githubusercontent.com/xwayz69/NewBlackbox/main/scripts/catalog.json";
    private static final String FRDJS_DIR = "/storage/emulated/0/Documents/frdjs";
    private static final String PREFS_NAME = "frida_catalog_prefs";
    private static final String KEY_FAVORITES = "favorite_files";
    private static final String KEY_AUTO_REFRESH = "auto_refresh";

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final List<ScriptEntry> catalogEntries = new ArrayList<>();
    private LinearLayout rootContainer;
    private TextView toastBanner;
    private FrameLayout progressOverlay;
    private TextView progressTitleTv;
    private TextView progressDescTv;
    private ProgressBar progressBar;
    private TextView progressDetailTv;
    private FrameLayout drawerOverlay;
    private Button fabRefresh;
    private boolean searchOpen = false;
    private String searchQuery = "";
    private final Runnable hideToastRunnable = new Runnable() {
        @Override public void run() {
            if (toastBanner != null) toastBanner.setVisibility(View.GONE);
        }
    };
    private String statusBanner = "Memuat katalog online...";

    private static class ScriptEntry {
        String title;
        String pkg;
        String version = "";
        String fileName;
        String downloadUrl = "";
        File localFallback;
        List<String> features = new ArrayList<>();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        FrameLayout outer = new FrameLayout(this);
        rootContainer = new LinearLayout(this);
        rootContainer.setOrientation(LinearLayout.VERTICAL);
        rootContainer.setBackgroundColor(Color.parseColor("#0B1120"));
        outer.addView(rootContainer, new FrameLayout.LayoutParams(-1, -1));

        fabRefresh = new Button(this);
        fabRefresh.setText("↻");
        fabRefresh.setTextColor(Color.WHITE);
        fabRefresh.setTextSize(20);
        fabRefresh.setBackground(cardBg(Color.parseColor("#991B1B"), Color.parseColor("#EF4444"), 16));
        fabRefresh.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { loadCatalogAsync(); }
        });
        FrameLayout.LayoutParams fabLp = new FrameLayout.LayoutParams(dp(52), dp(52), Gravity.BOTTOM | Gravity.END);
        fabLp.rightMargin = dp(18);
        fabLp.bottomMargin = dp(20);
        outer.addView(fabRefresh, fabLp);

        drawerOverlay = buildDrawerOverlay();
        drawerOverlay.setVisibility(View.GONE);
        outer.addView(drawerOverlay, new FrameLayout.LayoutParams(-1, -1));

        progressOverlay = new FrameLayout(this);
        progressOverlay.setBackgroundColor(Color.parseColor("#B3000000"));
        progressOverlay.setClickable(true);
        progressOverlay.setFocusable(true);
        progressOverlay.setVisibility(View.GONE);

        LinearLayout pCard = new LinearLayout(this);
        pCard.setOrientation(LinearLayout.VERTICAL);
        pCard.setBackground(cardBg(Color.parseColor("#162032"), Color.parseColor("#38BDF8"), 16));
        pCard.setPadding(dp(20), dp(18), dp(20), dp(18));

        progressTitleTv = new TextView(this);
        progressTitleTv.setTextColor(Color.WHITE);
        progressTitleTv.setTextSize(16);
        progressTitleTv.setTypeface(Typeface.DEFAULT_BOLD);
        pCard.addView(progressTitleTv);

        progressDescTv = new TextView(this);
        progressDescTv.setTextColor(Color.parseColor("#CBD5E1"));
        progressDescTv.setTextSize(13);
        progressDescTv.setPadding(0, dp(6), 0, dp(12));
        pCard.addView(progressDescTv);

        progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setMax(100);
        LinearLayout.LayoutParams pblp = new LinearLayout.LayoutParams(-1, dp(10));
        pCard.addView(progressBar, pblp);

        progressDetailTv = new TextView(this);
        progressDetailTv.setTextColor(Color.parseColor("#93C5FD"));
        progressDetailTv.setTextSize(12);
        progressDetailTv.setPadding(0, dp(8), 0, 0);
        pCard.addView(progressDetailTv);

        FrameLayout.LayoutParams pclp = new FrameLayout.LayoutParams(-1, -2, Gravity.CENTER);
        pclp.leftMargin = dp(24);
        pclp.rightMargin = dp(24);
        progressOverlay.addView(pCard, pclp);
        outer.addView(progressOverlay, new FrameLayout.LayoutParams(-1, -1));

        toastBanner = new TextView(this);
        toastBanner.setTextColor(Color.parseColor("#F8FAFC"));
        toastBanner.setTextSize(13);
        toastBanner.setTypeface(Typeface.DEFAULT_BOLD);
        toastBanner.setPadding(dp(16), dp(10), dp(16), dp(10));
        toastBanner.setBackground(cardBg(Color.parseColor("#0F172A"), Color.parseColor("#38BDF8"), 20));
        toastBanner.setVisibility(View.GONE);
        FrameLayout.LayoutParams tlp = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        tlp.bottomMargin = dp(24);
        tlp.leftMargin = dp(16);
        tlp.rightMargin = dp(16);
        outer.addView(toastBanner, tlp);

        setContentView(outer);
        backupMicroGToSharedAsync();
        if (!areAllSetupReady()) {
            showSetupWizard();
        } else {
            enterMainCatalog();
        }
    }

    private boolean inSetupScreen = false;

    private void enterMainCatalog() {
        inSetupScreen = false;
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        if (prefs.getBoolean(KEY_AUTO_REFRESH, true)) {
            loadCatalogAsync();
        } else {
            showCatalog();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (inSetupScreen) {
            showSetupWizard();
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (inSetupScreen) {
            showSetupWizard();
        }
    }

    private void showProgress(final String title, final String desc, final int percent, final String detail) {
        mainHandler.post(new Runnable() {
            @Override public void run() {
                if (progressOverlay == null) return;
                progressOverlay.setVisibility(View.VISIBLE);
                progressTitleTv.setText(title != null ? title : "Memproses...");
                progressDescTv.setText(desc != null ? desc : "");
                if (percent < 0) {
                    progressBar.setIndeterminate(true);
                } else {
                    progressBar.setIndeterminate(false);
                    progressBar.setProgress(Math.max(0, Math.min(100, percent)));
                }
                progressDetailTv.setText(detail != null ? detail : "");
            }
        });
    }

    private void hideProgress() {
        mainHandler.post(new Runnable() {
            @Override public void run() {
                if (progressOverlay != null) progressOverlay.setVisibility(View.GONE);
            }
        });
    }

    private void showToast(final String msg, final int duration) {
        if (msg == null) return;
        mainHandler.post(new Runnable() {
            @Override public void run() {
                if (toastBanner != null) {
                    mainHandler.removeCallbacks(hideToastRunnable);
                    toastBanner.setText(msg);
                    toastBanner.setVisibility(View.VISIBLE);
                    long delay = (duration == Toast.LENGTH_LONG) ? 3800L : 2200L;
                    mainHandler.postDelayed(hideToastRunnable, delay);
                }
            }
        });
    }

    private boolean hasOverlayPermission() {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.M || Settings.canDrawOverlays(this);
    }

    private boolean hasNotificationPermission() {
        if (Build.VERSION.SDK_INT < 33) return true;
        return checkSelfPermission("android.permission.POST_NOTIFICATIONS") == PackageManager.PERMISSION_GRANTED;
    }

    private boolean hasStoragePermission() {
        if (Build.VERSION.SDK_INT >= 30) {
            return Environment.isExternalStorageManager();
        }
        if (Build.VERSION.SDK_INT >= 23) {
            return checkSelfPermission("android.permission.WRITE_EXTERNAL_STORAGE") == PackageManager.PERMISSION_GRANTED;
        }
        return true;
    }

    private static final String KEY_MICROG_VERIFIED = "microg_verified_v2";

    private boolean isMicrogVerified() {
        return getSharedPreferences(PREFS_NAME, MODE_PRIVATE).getBoolean(KEY_MICROG_VERIFIED, false);
    }

    private void setMicrogVerified(boolean verified) {
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putBoolean(KEY_MICROG_VERIFIED, verified).apply();
    }

    private boolean areAllSetupReady() {
        return hasNotificationPermission()
                && hasOverlayPermission()
                && hasStoragePermission()
                && isMicrogVerified()
                && isPkgInstalledInVm("com.google.android.gms")
                && isPkgInstalledInVm("com.android.vending");
    }

    private void showSetupWizard() {
        inSetupScreen = true;
        if (fabRefresh != null) fabRefresh.setVisibility(View.GONE);
        rootContainer.removeAllViews();

        ScrollView sv = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setGravity(Gravity.CENTER_HORIZONTAL);
        body.setPadding(dp(20), dp(36), dp(20), dp(24));

        ImageView logo = new ImageView(this);
        try {
            logo.setImageDrawable(getPackageManager().getApplicationIcon(getPackageName()));
        } catch (Throwable ignored) {
        }
        LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(dp(76), dp(76));
        llp.bottomMargin = dp(14);
        body.addView(logo, llp);

        TextView title = new TextView(this);
        title.setText("Selamat datang di Frida-Injektor");
        title.setTextColor(Color.WHITE);
        title.setTextSize(20);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        body.addView(title);

        TextView sub = new TextView(this);
        sub.setText("Lengkapi semua izin wajib & komponen microG di bawah ini agar deteksi game, overlay, dan mod berjalan lancar tanpa error.");
        sub.setTextColor(Color.parseColor("#94A3B8"));
        sub.setTextSize(13);
        sub.setGravity(Gravity.CENTER);
        sub.setPadding(dp(8), dp(8), dp(8), dp(20));
        body.addView(sub);

        final boolean notifOk = hasNotificationPermission();
        final boolean overlayOk = hasOverlayPermission();
        final boolean storageOk = hasStoragePermission();
        final boolean gmsOk = isMicrogVerified()
                && isPkgInstalledInVm("com.google.android.gms")
                && isPkgInstalledInVm("com.android.vending");

        body.addView(setupItemCard(
                "1. Pemberitahuan (Notifikasi)",
                "Menampilkan status overlay & progres unduhan.",
                notifOk,
                new Runnable() {
                    @Override public void run() {
                        if (Build.VERSION.SDK_INT >= 33) {
                            SharedPreferences p = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
                            boolean askedBefore = p.getBoolean("notif_asked_once", false);
                            if (askedBefore && !shouldShowRequestPermissionRationale("android.permission.POST_NOTIFICATIONS")) {
                                try {
                                    Intent i = new Intent("android.settings.APP_NOTIFICATION_SETTINGS");
                                    i.putExtra("android.provider.extra.APP_PACKAGE", getPackageName());
                                    startActivity(i);
                                    return;
                                } catch (Exception ignored) {
                                }
                            }
                            p.edit().putBoolean("notif_asked_once", true).apply();
                            requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, 101);
                        }
                    }
                }
        ), settingsCardLp());

        body.addView(setupItemCard(
                "2. Izin Overlay (Tampil di Atas App)",
                "Wajib aktif agar menu ImGui & ESP muncul di dalam game.",
                overlayOk,
                new Runnable() {
                    @Override public void run() {
                        try {
                            startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                                    Uri.parse("package:" + getPackageName())));
                        } catch (Exception ignored) {
                        }
                    }
                }
        ), settingsCardLp());

        body.addView(setupItemCard(
                "3. Akses Semua File (Berkas)",
                "Menyimpan cache microG & script di /Documents/frdjs/ agar tidak download ulang.",
                storageOk,
                new Runnable() {
                    @Override public void run() {
                        if (Build.VERSION.SDK_INT >= 30) {
                            try {
                                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                        Uri.parse("package:" + getPackageName())));
                            } catch (Exception ex) {
                                try {
                                    startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                                } catch (Exception ignored) {
                                }
                            }
                        } else if (Build.VERSION.SDK_INT >= 23) {
                            requestPermissions(new String[] {
                                    "android.permission.READ_EXTERNAL_STORAGE",
                                    "android.permission.WRITE_EXTERNAL_STORAGE"
                            }, 102);
                        }
                    }
                }
        ), settingsCardLp());

        body.addView(setupItemCard(
                "4. Google Services (GMS)",
                "Pilih Google GMS Asli (dari HP) atau microG agar game online & Google Play berjalan.",
                gmsOk,
                new Runnable() {
                    @Override public void run() {
                        new AlertDialog.Builder(FridaCatalogActivity.this)
                                .setTitle("Pilih Google Services (GMS)")
                                .setItems(new CharSequence[] {
                                        "Google GMS Asli (Dari HP - Rekomendasi)",
                                        "microG (Ringan)"
                                }, new DialogInterface.OnClickListener() {
                                    @Override public void onClick(DialogInterface dialog, int which) {
                                        final boolean useOriginal = (which == 0);
                                        showProgress("Menyiapkan Google Services",
                                                useOriginal ? "Menyalin Google GMS Asli dari HP..." : "Memeriksa komponen microG...",
                                                -1, "");
                                        new Thread(new Runnable() {
                                            @Override public void run() {
                                                final boolean ok = useOriginal
                                                        ? installOriginalGoogleGmsSync()
                                                        : ensureMicroGInstalledSync();
                                                hideProgress();
                                                showToast(ok
                                                        ? (useOriginal ? "Google GMS Asli aktif di VM!" : "microG aktif di VM!")
                                                        : "Gagal memasang GMS", Toast.LENGTH_LONG);
                                                mainHandler.post(new Runnable() {
                                                    @Override public void run() { showSetupWizard(); }
                                                });
                                            }
                                        }).start();
                                    }
                                })
                                .show();
                    }
                }
        ), settingsCardLp());

        sv.addView(body);
        rootContainer.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1f));

        LinearLayout bottom = new LinearLayout(this);
        bottom.setOrientation(LinearLayout.VERTICAL);
        bottom.setBackgroundColor(Color.parseColor("#111827"));
        bottom.setPadding(dp(16), dp(12), dp(16), dp(16));

        final boolean allReady = notifOk && overlayOk && storageOk && gmsOk;
        Button startBtn = new Button(this);
        startBtn.setText(allReady ? "Mulailah — Masuk ke Katalog" : "Periksa Lagi (Lengkapi Izin di Atas)");
        startBtn.setAllCaps(false);
        startBtn.setTextColor(Color.WHITE);
        startBtn.setTextSize(14);
        startBtn.setTypeface(Typeface.DEFAULT_BOLD);
        startBtn.setBackground(cardBg(Color.parseColor(allReady ? "#0F766E" : "#DC2626"), 0, 24));
        startBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (areAllSetupReady()) {
                    enterMainCatalog();
                } else {
                    showToast("Aktifkan semua izin & microG yang belum centang hijau dulu!", Toast.LENGTH_LONG);
                    showSetupWizard();
                }
            }
        });
        bottom.addView(startBtn, new LinearLayout.LayoutParams(-1, dp(46)));
        rootContainer.addView(bottom);
    }

    private LinearLayout setupItemCard(String title, String desc, boolean ok, final Runnable onFix) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setBackground(cardBg(Color.parseColor("#161B26"), Color.parseColor(ok ? "#0F766E" : "#7F1D1D"), 14));
        card.setPadding(dp(14), dp(12), dp(14), dp(12));

        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        TextView tvT = new TextView(this);
        tvT.setText(title);
        tvT.setTextColor(Color.WHITE);
        tvT.setTextSize(14);
        tvT.setTypeface(Typeface.DEFAULT_BOLD);
        col.addView(tvT);

        TextView tvD = new TextView(this);
        tvD.setText(desc);
        tvD.setTextColor(Color.parseColor("#94A3B8"));
        tvD.setTextSize(11);
        tvD.setPadding(0, dp(2), 0, 0);
        col.addView(tvD);
        card.addView(col, new LinearLayout.LayoutParams(0, -2, 1f));

        TextView statusBtn = new TextView(this);
        statusBtn.setText(ok ? "✓" : "Aktifkan");
        statusBtn.setTextColor(Color.WHITE);
        statusBtn.setTextSize(ok ? 16 : 12);
        statusBtn.setTypeface(Typeface.DEFAULT_BOLD);
        statusBtn.setGravity(Gravity.CENTER);
        statusBtn.setPadding(dp(12), dp(6), dp(12), dp(6));
        statusBtn.setBackground(cardBg(Color.parseColor(ok ? "#16A34A" : "#DC2626"), 0, 18));
        if (!ok && onFix != null) {
            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { onFix.run(); }
            });
            statusBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { onFix.run(); }
            });
        }
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(-2, -2);
        blp.leftMargin = dp(10);
        card.addView(statusBtn, blp);
        return card;
    }

    private void ensureOverlayStarted() {
        if (!hasOverlayPermission()) return;
        try {
            Intent intent = new Intent(this, NonRootOverlayService.class);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                startForegroundService(intent);
            } else {
                startService(intent);
            }
        } catch (Exception ignored) {
        }
    }

    private void stopOverlayService() {
        try {
            stopService(new Intent(this, NonRootOverlayService.class));
        } catch (Exception ignored) {
        }
    }

    private File getModCacheFile(String fileName) {
        File dir = new File(getFilesDir(), "mods");
        if (!dir.exists()) dir.mkdirs();
        return new File(dir, fileName);
    }

    private File resolveScriptFile(ScriptEntry e) {
        File cached = getModCacheFile(e.fileName);
        if (cached.exists() && cached.length() > 0) return cached;
        if (e.localFallback != null && e.localFallback.exists()) return e.localFallback;
        return null;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable cardBg(int fill, int stroke, int radiusDp) {
        GradientDrawable gd = new GradientDrawable();
        gd.setColor(fill);
        gd.setCornerRadius(dp(radiusDp));
        if (stroke != 0) gd.setStroke(dp(1), stroke);
        return gd;
    }

    private TextView badge(String text, int bgColor, int textColor) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextColor(textColor);
        tv.setTextSize(11);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setPadding(dp(10), dp(4), dp(10), dp(4));
        tv.setBackground(cardBg(bgColor, 0, 12));
        return tv;
    }

    private String httpGet(String urlStr) throws Exception {
        HttpURLConnection conn = (HttpURLConnection) new URL(urlStr).openConnection();
        conn.setConnectTimeout(7000);
        conn.setReadTimeout(10000);
        conn.setRequestProperty("Cache-Control", "no-cache");
        int code = conn.getResponseCode();
        if (code < 200 || code >= 300) throw new Exception("HTTP " + code);
        try (InputStream is = conn.getInputStream();
             ByteArrayOutputStream bos = new ByteArrayOutputStream()) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
            return new String(bos.toByteArray(), StandardCharsets.UTF_8);
        }
    }

    private String readHead(File f) {
        try (FileInputStream fis = new FileInputStream(f)) {
            byte[] buf = new byte[(int) Math.min(f.length(), 6144)];
            int n = fis.read(buf);
            return n > 0 ? new String(buf, 0, n, StandardCharsets.UTF_8) : "";
        } catch (Exception e) {
            return "";
        }
    }

    private void loadCatalogAsync() {
        statusBanner = "Mengambil katalog online...";
        showCatalog();
        new Thread(new Runnable() {
            @Override
            public void run() {
                final Map<String, ScriptEntry> merged = new LinkedHashMap<>();
                String banner = "Katalog Online Aktif";
                try {
                    String sep = CATALOG_URL.contains("?") ? "&" : "?";
                    String json = httpGet(CATALOG_URL + sep + "t=" + System.currentTimeMillis());
                    JSONObject root = new JSONObject(json);
                    JSONArray mods = root.optJSONArray("mods");
                    if (mods != null) {
                        for (int i = 0; i < mods.length(); i++) {
                            JSONObject o = mods.getJSONObject(i);
                            ScriptEntry e = new ScriptEntry();
                            e.title = o.optString("title", "Mod");
                            e.pkg = o.optString("package", "");
                            e.version = o.optString("version", "");
                            e.fileName = o.optString("file", "");
                            e.downloadUrl = o.optString("url", "");
                            JSONArray feats = o.optJSONArray("features");
                            if (feats != null) {
                                for (int j = 0; j < feats.length(); j++) {
                                    e.features.add(feats.getString(j));
                                }
                            }
                            if (!e.fileName.isEmpty()) merged.put(e.fileName, e);
                        }
                    }
                } catch (Exception ex) {
                    banner = "Mode Offline (pakai script lokal/cache)";
                }

                // Merge local /Documents/frdjs/*.js as offline fallback
                File dir = new File(FRDJS_DIR);
                File[] files = dir.listFiles();
                if (files != null) {
                    Arrays.sort(files);
                    Pattern pkgPat = Pattern.compile("(com\\.[a-zA-Z0-9_]+(?:\\.[a-zA-Z0-9_]+)+)");
                    Pattern cfgPat = Pattern.compile("([A-Z0-9_]{3,})\\s*:\\s*(true|false|[0-9]+(?:\\.[0-9]+)?)");
                    for (File f : files) {
                        if (!f.isFile() || !f.getName().endsWith(".js") || "active_loader.js".equals(f.getName())) continue;
                        ScriptEntry existing = merged.get(f.getName());
                        if (existing != null) {
                            existing.localFallback = f;
                            continue;
                        }
                        ScriptEntry e = new ScriptEntry();
                        e.fileName = f.getName();
                        e.localFallback = f;
                        String head = readHead(f);
                        String[] lines = head.split("\n", 6);
                        if (lines.length > 0 && lines[0].trim().startsWith("//")) {
                            e.title = lines[0].trim().substring(2).trim();
                            int paren = e.title.indexOf('(');
                            if (paren > 2) e.title = e.title.substring(0, paren).trim();
                        } else {
                            e.title = f.getName().replace(".js", "");
                        }
                        Matcher pm = pkgPat.matcher(head);
                        e.pkg = pm.find() ? pm.group(1) : "";
                        int cfgIdx = head.indexOf("CONFIG");
                        if (cfgIdx >= 0) {
                            int endIdx = head.indexOf("};", cfgIdx);
                            if (endIdx > cfgIdx) {
                                Matcher cm = cfgPat.matcher(head.substring(cfgIdx, endIdx));
                                while (cm.find()) {
                                    e.features.add(cm.group(1).replace('_', ' '));
                                }
                            }
                        }
                        merged.put(f.getName(), e);
                    }
                }

                final String finalBanner = banner;
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        catalogEntries.clear();
                        catalogEntries.addAll(merged.values());
                        statusBanner = finalBanner;
                        showCatalog();
                    }
                });
            }
        }).start();
    }

    private Set<String> getFavorites() {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        return new HashSet<>(prefs.getStringSet(KEY_FAVORITES, new HashSet<String>()));
    }

    private void toggleFavorite(String fileName) {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        Set<String> favs = new HashSet<>(prefs.getStringSet(KEY_FAVORITES, new HashSet<String>()));
        if (favs.contains(fileName)) favs.remove(fileName);
        else favs.add(fileName);
        prefs.edit().putStringSet(KEY_FAVORITES, favs).apply();
    }

    private View buildGameIconView(ScriptEntry e) {
        int size = dp(58);
        FrameLayout box = new FrameLayout(this);
        box.setLayoutParams(new LinearLayout.LayoutParams(size, size));
        Drawable appIcon = null;
        if (e.pkg != null && !e.pkg.isEmpty()) {
            try {
                appIcon = getPackageManager().getApplicationIcon(e.pkg);
            } catch (Throwable ignored) {
            }
        }
        if (appIcon != null) {
            ImageView iv = new ImageView(this);
            iv.setImageDrawable(appIcon);
            iv.setScaleType(ImageView.ScaleType.CENTER_CROP);
            iv.setBackground(cardBg(Color.parseColor("#1E293B"), Color.parseColor("#334155"), 12));
            iv.setPadding(dp(2), dp(2), dp(2), dp(2));
            box.addView(iv, new FrameLayout.LayoutParams(-1, -1));
        } else {
            String initials = "MD";
            if (e.title != null && !e.title.trim().isEmpty()) {
                String[] parts = e.title.trim().split("\\s+");
                if (parts.length >= 2) {
                    initials = ("" + parts[0].charAt(0) + parts[1].charAt(0)).toUpperCase(Locale.US);
                } else {
                    initials = e.title.trim().substring(0, Math.min(2, e.title.trim().length())).toUpperCase(Locale.US);
                }
            }
            TextView tv = new TextView(this);
            tv.setText(initials);
            tv.setTextColor(Color.WHITE);
            tv.setTextSize(18);
            tv.setTypeface(Typeface.DEFAULT_BOLD);
            tv.setGravity(Gravity.CENTER);
            int[] palette = new int[] {
                    Color.parseColor("#7F1D1D"),
                    Color.parseColor("#1E3A8A"),
                    Color.parseColor("#0F766E"),
                    Color.parseColor("#581C87")
            };
            int idx = Math.abs((e.title != null ? e.title.hashCode() : 0)) % palette.length;
            tv.setBackground(cardBg(palette[idx], Color.parseColor("#475569"), 12));
            box.addView(tv, new FrameLayout.LayoutParams(-1, -1));
        }
        return box;
    }

    private FrameLayout buildDrawerOverlay() {
        FrameLayout wrap = new FrameLayout(this);
        wrap.setBackgroundColor(Color.parseColor("#99000000"));
        wrap.setClickable(true);
        wrap.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { closeDrawer(); }
        });

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.parseColor("#14151B"));
        panel.setClickable(true);

        LinearLayout dHeader = new LinearLayout(this);
        dHeader.setOrientation(LinearLayout.VERTICAL);
        dHeader.setGravity(Gravity.CENTER_HORIZONTAL);
        GradientDrawable hdrGrad = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] { Color.parseColor("#450A0A"), Color.parseColor("#1E1622") }
        );
        dHeader.setBackground(hdrGrad);
        dHeader.setPadding(dp(18), dp(28), dp(18), dp(20));

        ImageView logo = new ImageView(this);
        try {
            logo.setImageDrawable(getPackageManager().getApplicationIcon(getPackageName()));
        } catch (Throwable ignored) {
        }
        LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(dp(64), dp(64));
        llp.bottomMargin = dp(10);
        dHeader.addView(logo, llp);

        TextView dTitle = new TextView(this);
        dTitle.setText("Frida-Injektor");
        dTitle.setTextColor(Color.WHITE);
        dTitle.setTextSize(18);
        dTitle.setTypeface(Typeface.DEFAULT_BOLD);
        dHeader.addView(dTitle);

        TextView dSub = new TextView(this);
        dSub.setText("Non-Root VM • ARM64 & ARMv7");
        dSub.setTextColor(Color.parseColor("#CBD5E1"));
        dSub.setTextSize(11);
        dSub.setPadding(0, dp(3), 0, 0);
        dHeader.addView(dSub);
        panel.addView(dHeader);

        LinearLayout menuBody = new LinearLayout(this);
        menuBody.setOrientation(LinearLayout.VERTICAL);
        menuBody.setPadding(dp(12), dp(12), dp(12), dp(16));

        menuBody.addView(drawerItem("⊞  Katalog", true, new Runnable() {
            @Override public void run() { closeDrawer(); showCatalog(); }
        }));
        boolean gmsOk = isPkgInstalledInVm("com.google.android.gms");
        menuBody.addView(drawerItem(gmsOk ? "✓  Google Services (microG Aktif)" : "⚙  Install Google Services (microG)", false, new Runnable() {
            @Override public void run() {
                closeDrawer();
                showProgress("Menyiapkan Google Services", "Memeriksa komponen microG...", -1, "");
                new Thread(new Runnable() {
                    @Override public void run() {
                        final boolean ok = ensureMicroGInstalledSync();
                        hideProgress();
                        mainHandler.post(new Runnable() {
                            @Override public void run() {
                                showToast(ok ? "microG (Google Services) aktif di VM!" : "Gagal install microG", Toast.LENGTH_LONG);
                                showCatalog();
                            }
                        });
                    }
                }).start();
            }
        }));
        menuBody.addView(drawerItem("◫  Virtual Sandbox (BlackBox)", false, new Runnable() {
            @Override public void run() {
                closeDrawer();
                try {
                    Intent i = new Intent();
                    i.setClassName(FridaCatalogActivity.this, "top.niunaijun.blackboxa.view.main.MainActivity");
                    startActivity(i);
                } catch (Exception ex) {
                    showToast("Gagal buka VM: " + ex.getMessage(), Toast.LENGTH_SHORT);
                }
            }
        }));

        View div = new View(this);
        div.setBackgroundColor(Color.parseColor("#27272A"));
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(-1, dp(1));
        dlp.topMargin = dp(8);
        dlp.bottomMargin = dp(8);
        menuBody.addView(div, dlp);

        TextView secLabel = new TextView(this);
        secLabel.setText("Peralatan");
        secLabel.setTextColor(Color.parseColor("#94A3B8"));
        secLabel.setTextSize(11);
        secLabel.setPadding(dp(12), dp(4), dp(12), dp(6));
        menuBody.addView(secLabel);

        menuBody.addView(drawerItem("⚙  Pengaturan", false, new Runnable() {
            @Override public void run() { closeDrawer(); showSettings(); }
        }));
        menuBody.addView(drawerItem("ℹ  Tentang", false, new Runnable() {
            @Override public void run() {
                closeDrawer();
                showToast("Frida-Injektor • BlackBox Non-Root Loader", Toast.LENGTH_LONG);
            }
        }));

        panel.addView(menuBody);
        wrap.addView(panel, new FrameLayout.LayoutParams(dp(280), -1, Gravity.START));
        return wrap;
    }

    private TextView drawerItem(String label, boolean selected, final Runnable action) {
        TextView tv = new TextView(this);
        tv.setText(label);
        tv.setTextColor(selected ? Color.WHITE : Color.parseColor("#CBD5E1"));
        tv.setTextSize(14);
        tv.setTypeface(selected ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        tv.setPadding(dp(14), dp(12), dp(14), dp(12));
        if (selected) {
            tv.setBackground(cardBg(Color.parseColor("#5C1D24"), 0, 24));
        }
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.bottomMargin = dp(4);
        tv.setLayoutParams(lp);
        tv.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { if (action != null) action.run(); }
        });
        return tv;
    }

    private void openDrawer() {
        if (drawerOverlay != null) drawerOverlay.setVisibility(View.VISIBLE);
    }

    private void closeDrawer() {
        if (drawerOverlay != null) drawerOverlay.setVisibility(View.GONE);
    }

    private void showSettings() {
        if (fabRefresh != null) fabRefresh.setVisibility(View.GONE);
        rootContainer.removeAllViews();

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackgroundColor(Color.parseColor("#111827"));
        header.setPadding(dp(12), dp(10), dp(12), dp(10));

        Button backBtn = new Button(this);
        backBtn.setText("←");
        backBtn.setTextColor(Color.WHITE);
        backBtn.setTextSize(18);
        backBtn.setBackgroundColor(Color.TRANSPARENT);
        backBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showCatalog(); }
        });
        header.addView(backBtn, new LinearLayout.LayoutParams(dp(44), dp(40)));

        TextView hTitle = new TextView(this);
        hTitle.setText("Pengaturan");
        hTitle.setTextColor(Color.WHITE);
        hTitle.setTextSize(18);
        hTitle.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(hTitle);
        rootContainer.addView(header);

        ScrollView sv = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(14), dp(14), dp(14), dp(28));

        // Card 1: Overlay Permission
        LinearLayout ovCard = settingsCard();
        ovCard.addView(settingsTitle("Izin Overlay (Floating Menu)"));
        ovCard.addView(settingsDesc(hasOverlayPermission()
                ? "Status: Aktif — Menu mod siap muncul saat menjalankan game."
                : "Status: Belum aktif — Wajib diaktifkan agar menu overlay muncul di dalam game."));
        Button ovBtn = settingsActionBtn("Buka Pengaturan Izin Overlay", "#EF4444");
        ovBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName())));
                } catch (Exception ignored) {
                }
            }
        });
        ovCard.addView(ovBtn);
        body.addView(ovCard, settingsCardLp());

        // Card 2: Google Services (microG)
        LinearLayout gmsCard = settingsCard();
        gmsCard.addView(settingsTitle("Google Services (microG)"));
        boolean gmsOk = isPkgInstalledInVm("com.google.android.gms");
        gmsCard.addView(settingsDesc(gmsOk
                ? "Status: Terpasang di VM — Game yang membutuhkan Google Play Services siap berjalan."
                : "Status: Belum terpasang — Tekan tombol di bawah untuk mengunduh & memasang microG ke VM."));
        Button gmsInstallBtn = settingsActionBtn(gmsOk ? "Perbarui / Install Ulang microG" : "Install microG ke VM", "#38BDF8");
        gmsInstallBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                showProgress("Menyiapkan Google Services", "Memeriksa komponen microG...", -1, "");
                new Thread(new Runnable() {
                    @Override public void run() {
                        final boolean ok = ensureMicroGInstalledSync();
                        hideProgress();
                        showToast(ok ? "microG aktif di VM!" : "Gagal memasang microG", Toast.LENGTH_LONG);
                        mainHandler.post(new Runnable() {
                            @Override public void run() { showSettings(); }
                        });
                    }
                }).start();
            }
        });
        gmsCard.addView(gmsInstallBtn);

        Button gmsOrigBtn = settingsActionBtn("Install Google GMS Asli (Dari HP)", "#0F766E");
        LinearLayout.LayoutParams oglp = new LinearLayout.LayoutParams(-1, dp(42));
        oglp.topMargin = dp(8);
        gmsOrigBtn.setLayoutParams(oglp);
        gmsOrigBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                showProgress("Menyiapkan Google GMS Asli", "Menyalin Google Play Services asli dari HP ke VM...", -1, "Mungkin butuh beberapa detik...");
                new Thread(new Runnable() {
                    @Override public void run() {
                        final boolean ok = installOriginalGoogleGmsSync();
                        hideProgress();
                        showToast(ok ? "Google GMS Asli aktif di VM!" : "Gagal memasang Google GMS Asli (cek apakah Play Services terpasang di HP)", Toast.LENGTH_LONG);
                        mainHandler.post(new Runnable() {
                            @Override public void run() { showSettings(); }
                        });
                    }
                }).start();
            }
        });
        gmsCard.addView(gmsOrigBtn);

        boolean auroraReady = isPkgInstalledInVm("com.aurora.store");
        Button auroraBtn = settingsActionBtn(auroraReady ? "Buka Play Store (Aurora)" : "Install & Buka Play Store (Aurora)", "#22C55E");
        LinearLayout.LayoutParams alp = new LinearLayout.LayoutParams(-1, dp(42));
        alp.topMargin = dp(8);
        auroraBtn.setLayoutParams(alp);
        auroraBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                installAndLaunchAuroraStore();
            }
        });
        gmsCard.addView(auroraBtn);
        if (gmsOk) {
            Button gmsRemoveBtn = settingsActionBtn("Hapus GMS dari VM (Jika Game FC)", "#EF4444");
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-1, dp(42));
            rlp.topMargin = dp(8);
            gmsRemoveBtn.setLayoutParams(rlp);
            gmsRemoveBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    new Thread(new Runnable() {
                        @Override public void run() {
                            try { BlackBoxCore.get().uninstallGms(0); } catch (Throwable ignored) {}
                            showToast("GMS dihapus dari VM", Toast.LENGTH_SHORT);
                            mainHandler.post(new Runnable() {
                                @Override public void run() { showSettings(); }
                            });
                        }
                    }).start();
                }
            });
            gmsCard.addView(gmsRemoveBtn);
        }
        body.addView(gmsCard, settingsCardLp());

        // Card 3: Tembolok aplikasi
        LinearLayout cacheCard = settingsCard();
        cacheCard.addView(settingsTitle("Tembolok Aplikasi"));
        cacheCard.addView(settingsDesc("Menghapus script mod (.js) dan cache APK microG yang diunduh aplikasi ini. Tidak menghapus game kloning atau data sandbox VM."));
        Button clearBtn = settingsActionBtn("Hapus Cache Aplikasi", "#EF4444");
        clearBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                FridaLoaderHook.clearActiveScript();
                deleteDirFiles(new File(getFilesDir(), "mods"));
                deleteDirFiles(new File(getFilesDir(), "microg"));
                showToast("Cache mod & microG berhasil dibersihkan", Toast.LENGTH_SHORT);
            }
        });
        cacheCard.addView(clearBtn);
        body.addView(cacheCard, settingsCardLp());

        // Card 4: Perpustakaan Mod
        LinearLayout libCard = settingsCard();
        libCard.addView(settingsTitle("Perpustakaan Mod"));
        libCard.addView(settingsDesc("Perbarui daftar katalog online secara otomatis saat aplikasi dibuka."));
        final SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        LinearLayout swRow = new LinearLayout(this);
        swRow.setOrientation(LinearLayout.HORIZONTAL);
        swRow.setGravity(Gravity.CENTER_VERTICAL);
        TextView swLabel = new TextView(this);
        swLabel.setText("Perbarui katalog otomatis saat startup");
        swLabel.setTextColor(Color.WHITE);
        swLabel.setTextSize(13);
        swRow.addView(swLabel, new LinearLayout.LayoutParams(0, -2, 1f));
        Switch sw = new Switch(this);
        sw.setChecked(prefs.getBoolean(KEY_AUTO_REFRESH, true));
        sw.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton buttonView, boolean isChecked) {
                prefs.edit().putBoolean(KEY_AUTO_REFRESH, isChecked).apply();
            }
        });
        swRow.addView(sw);
        libCard.addView(swRow);
        body.addView(libCard, settingsCardLp());

        sv.addView(body);
        rootContainer.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1f));
    }

    private void deleteDirFiles(File dir) {
        if (dir == null || !dir.exists()) return;
        File[] files = dir.listFiles();
        if (files != null) {
            for (File f : files) {
                if (f.isDirectory()) deleteDirFiles(f);
                else f.delete();
            }
        }
    }

    private LinearLayout settingsCard() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setBackground(cardBg(Color.parseColor("#181920"), Color.parseColor("#5C232A"), 14));
        c.setPadding(dp(16), dp(14), dp(16), dp(14));
        return c;
    }

    private LinearLayout.LayoutParams settingsCardLp() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.bottomMargin = dp(12);
        return lp;
    }

    private TextView settingsTitle(String text) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextColor(Color.WHITE);
        tv.setTextSize(15);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setPadding(0, 0, 0, dp(4));
        return tv;
    }

    private TextView settingsDesc(String text) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextColor(Color.parseColor("#94A3B8"));
        tv.setTextSize(12);
        tv.setPadding(0, 0, 0, dp(10));
        return tv;
    }

    private Button settingsActionBtn(String text, String textColorHex) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.parseColor(textColorHex));
        b.setTextSize(13);
        b.setBackground(cardBg(Color.parseColor("#121318"), Color.parseColor("#334155"), 20));
        b.setLayoutParams(new LinearLayout.LayoutParams(-1, dp(42)));
        return b;
    }

    private void showCatalog() {
        if (fabRefresh != null) fabRefresh.setVisibility(View.VISIBLE);
        rootContainer.removeAllViews();

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackgroundColor(Color.parseColor("#111827"));
        header.setPadding(dp(10), dp(10), dp(12), dp(10));

        Button menuBtn = new Button(this);
        menuBtn.setText("☰");
        menuBtn.setTextColor(Color.WHITE);
        menuBtn.setTextSize(18);
        menuBtn.setBackgroundColor(Color.TRANSPARENT);
        menuBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { openDrawer(); }
        });
        header.addView(menuBtn, new LinearLayout.LayoutParams(dp(42), dp(40)));

        LinearLayout titleCol = new LinearLayout(this);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        TextView hTitle = new TextView(this);
        hTitle.setText("Frida-Injektor");
        hTitle.setTextColor(Color.WHITE);
        hTitle.setTextSize(17);
        hTitle.setTypeface(Typeface.DEFAULT_BOLD);
        TextView hSub = new TextView(this);
        hSub.setText(statusBanner);
        hSub.setTextColor(Color.parseColor("#94A3B8"));
        hSub.setTextSize(11);
        titleCol.addView(hTitle);
        titleCol.addView(hSub);
        header.addView(titleCol, new LinearLayout.LayoutParams(0, -2, 1f));

        Button searchToggle = new Button(this);
        searchToggle.setText(searchOpen ? "✕" : "CARI");
        searchToggle.setTextColor(Color.parseColor("#CBD5E1"));
        searchToggle.setTextSize(11);
        searchToggle.setBackground(cardBg(Color.parseColor("#1E293B"), 0, 8));
        searchToggle.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                searchOpen = !searchOpen;
                if (!searchOpen) searchQuery = "";
                showCatalog();
            }
        });
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(-2, dp(34));
        slp.rightMargin = dp(6);
        header.addView(searchToggle, slp);

        final Button gmsBtn = new Button(this);
        boolean gmsReady = isPkgInstalledInVm("com.google.android.gms");
        gmsBtn.setText(gmsReady ? "GMS ✓" : "GMS");
        gmsBtn.setTextColor(Color.WHITE);
        gmsBtn.setTextSize(11);
        gmsBtn.setBackground(cardBg(Color.parseColor(gmsReady ? "#0F766E" : "#1D4ED8"), 0, 8));
        gmsBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                new AlertDialog.Builder(FridaCatalogActivity.this)
                        .setTitle("Pilih Google Services (GMS)")
                        .setItems(new CharSequence[] {
                                "Google GMS Asli (Dari HP - Rekomendasi untuk game online)",
                                "microG (Ringan)"
                        }, new DialogInterface.OnClickListener() {
                            @Override public void onClick(DialogInterface dialog, int which) {
                                final boolean useOriginal = (which == 0);
                                gmsBtn.setEnabled(false);
                                gmsBtn.setText("GMS...");
                                showProgress("Menyiapkan Google Services",
                                        useOriginal ? "Menyalin Google GMS Asli dari HP..." : "Memeriksa komponen microG...",
                                        -1, "");
                                new Thread(new Runnable() {
                                    @Override public void run() {
                                        final boolean ok = useOriginal
                                                ? installOriginalGoogleGmsSync()
                                                : ensureMicroGInstalledSync();
                                        hideProgress();
                                        mainHandler.post(new Runnable() {
                                            @Override public void run() {
                                                gmsBtn.setEnabled(true);
                                                if (ok) {
                                                    gmsBtn.setText("GMS ✓");
                                                    gmsBtn.setBackground(cardBg(Color.parseColor("#0F766E"), 0, 8));
                                                    showToast(useOriginal
                                                            ? "Google GMS Asli aktif di VM!"
                                                            : "microG (Google Services) aktif di VM!", Toast.LENGTH_LONG);
                                                } else {
                                                    gmsBtn.setText("GMS");
                                                    showToast("Gagal install GMS, tahan tombol GMS untuk GMS Manager", Toast.LENGTH_LONG);
                                                }
                                            }
                                        });
                                    }
                                }).start();
                            }
                        })
                        .show();
            }
        });
        gmsBtn.setOnLongClickListener(new View.OnLongClickListener() {
            @Override public boolean onLongClick(View v) {
                try {
                    Intent i = new Intent();
                    i.setClassName(FridaCatalogActivity.this, "top.niunaijun.blackboxa.view.gms.GmsManagerActivity");
                    startActivity(i);
                } catch (Exception ex) {
                    showToast("Buka Settings -> GMS Manager di BlackBox", Toast.LENGTH_SHORT);
                }
                return true;
            }
        });
        header.addView(gmsBtn, new LinearLayout.LayoutParams(-2, dp(34)));
        rootContainer.addView(header);

        if (searchOpen) {
            LinearLayout searchWrap = new LinearLayout(this);
            searchWrap.setBackgroundColor(Color.parseColor("#0F172A"));
            searchWrap.setPadding(dp(12), dp(8), dp(12), dp(8));
            final EditText et = new EditText(this);
            et.setHint("Cari nama game atau package...");
            et.setHintTextColor(Color.parseColor("#64748B"));
            et.setTextColor(Color.WHITE);
            et.setTextSize(13);
            et.setSingleLine(true);
            et.setText(searchQuery);
            et.setSelection(searchQuery.length());
            et.setBackground(cardBg(Color.parseColor("#1E293B"), Color.parseColor("#334155"), 10));
            et.setPadding(dp(12), dp(8), dp(12), dp(8));
            et.addTextChangedListener(new TextWatcher() {
                @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
                @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
                @Override public void afterTextChanged(Editable s) {
                    searchQuery = s.toString().trim().toLowerCase(Locale.US);
                    showCatalog();
                }
            });
            searchWrap.addView(et, new LinearLayout.LayoutParams(-1, -2));
            rootContainer.addView(searchWrap);
        }

        ScrollView sv = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(12), dp(12), dp(12), dp(84));

        if (!hasOverlayPermission()) {
            Button permBtn = new Button(this);
            permBtn.setText("Izin Overlay belum aktif — Tap untuk Aktifkan");
            permBtn.setTextColor(Color.WHITE);
            permBtn.setTextSize(12);
            permBtn.setBackground(cardBg(Color.parseColor("#B91C1C"), 0, 10));
            permBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    try {
                        startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                                Uri.parse("package:" + getPackageName())));
                    } catch (Exception ignored) {
                    }
                }
            });
            LinearLayout.LayoutParams pblp = new LinearLayout.LayoutParams(-1, dp(42));
            pblp.bottomMargin = dp(12);
            body.addView(permBtn, pblp);
        }

        final Set<String> favs = getFavorites();
        List<ScriptEntry> filtered = new ArrayList<>();
        for (ScriptEntry e : catalogEntries) {
            if (searchQuery.isEmpty()
                    || (e.title != null && e.title.toLowerCase(Locale.US).contains(searchQuery))
                    || (e.pkg != null && e.pkg.toLowerCase(Locale.US).contains(searchQuery))) {
                filtered.add(e);
            }
        }
        Collections.sort(filtered, new Comparator<ScriptEntry>() {
            @Override public int compare(ScriptEntry a, ScriptEntry b) {
                boolean fa = favs.contains(a.fileName);
                boolean fb = favs.contains(b.fileName);
                if (fa != fb) return fa ? -1 : 1;
                return 0;
            }
        });

        if (filtered.isEmpty()) {
            TextView empty = new TextView(this);
            empty.setText(catalogEntries.isEmpty()
                    ? "Belum ada mod di katalog online maupun lokal.\nCek koneksi internet atau isi folder /Documents/frdjs/."
                    : "Tidak ada game yang cocok dengan pencarian.");
            empty.setTextColor(Color.parseColor("#94A3B8"));
            empty.setTextSize(13);
            empty.setPadding(dp(8), dp(20), dp(8), dp(20));
            body.addView(empty);
        }

        for (final ScriptEntry e : filtered) {
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.HORIZONTAL);
            card.setGravity(Gravity.CENTER_VERTICAL);
            card.setBackground(cardBg(Color.parseColor("#161B26"), Color.parseColor("#2A3244"), 14));
            card.setPadding(dp(12), dp(12), dp(12), dp(12));
            LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-1, -2);
            clp.bottomMargin = dp(10);

            card.addView(buildGameIconView(e));

            LinearLayout infoCol = new LinearLayout(this);
            infoCol.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(0, -2, 1f);
            ilp.leftMargin = dp(12);
            ilp.rightMargin = dp(6);

            TextView t = new TextView(this);
            t.setText(e.title);
            t.setTextColor(Color.WHITE);
            t.setTextSize(15);
            t.setTypeface(Typeface.DEFAULT_BOLD);
            t.setSingleLine(true);
            t.setEllipsize(TextUtils.TruncateAt.END);
            infoCol.addView(t);

            TextView sub = new TextView(this);
            sub.setText((e.pkg.isEmpty() ? e.fileName : e.pkg) + (e.version.isEmpty() ? "" : " • v" + e.version));
            sub.setTextColor(Color.parseColor("#94A3B8"));
            sub.setTextSize(11);
            sub.setSingleLine(true);
            sub.setEllipsize(TextUtils.TruncateAt.END);
            sub.setPadding(0, dp(2), 0, dp(4));
            infoCol.addView(sub);

            if (!e.features.isEmpty()) {
                TextView feat = new TextView(this);
                feat.setText("• " + e.features.get(0));
                feat.setTextColor(Color.parseColor("#CBD5E1"));
                feat.setTextSize(11);
                feat.setSingleLine(true);
                feat.setEllipsize(TextUtils.TruncateAt.END);
                feat.setPadding(0, 0, 0, dp(6));
                infoCol.addView(feat);
            }

            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            boolean downloaded = resolveScriptFile(e) != null;
            TextView b1 = badge(downloaded ? "Terunduh" : "Belum diunduh",
                    downloaded ? Color.parseColor("#064E3B") : Color.parseColor("#451A1A"),
                    downloaded ? Color.parseColor("#6EE7B7") : Color.parseColor("#FCA5A5"));
            row.addView(b1);

            boolean inVm = !e.pkg.isEmpty() && isPkgInstalledInVm(e.pkg);
            boolean onHost = !e.pkg.isEmpty() && isPkgInstalledOnHost(e.pkg);
            String vmTxt = inVm ? "Aktif di VM" : (onHost ? "Terdeteksi di HP" : "Belum di HP");
            int vmBg = inVm ? Color.parseColor("#1E3A8A") : (onHost ? Color.parseColor("#134E4A") : Color.parseColor("#1E293B"));
            int vmFg = inVm ? Color.parseColor("#93C5FD") : (onHost ? Color.parseColor("#5EEAD4") : Color.parseColor("#94A3B8"));
            TextView b2 = badge(vmTxt, vmBg, vmFg);
            LinearLayout.LayoutParams b2lp = new LinearLayout.LayoutParams(-2, -2);
            b2lp.leftMargin = dp(6);
            row.addView(b2, b2lp);
            infoCol.addView(row);
            card.addView(infoCol, ilp);

            final boolean isFav = favs.contains(e.fileName);
            TextView starBtn = new TextView(this);
            starBtn.setText(isFav ? "★" : "☆");
            starBtn.setTextColor(Color.parseColor(isFav ? "#FBBF24" : "#64748B"));
            starBtn.setTextSize(20);
            starBtn.setPadding(dp(6), dp(6), dp(6), dp(6));
            starBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    toggleFavorite(e.fileName);
                    showCatalog();
                }
            });
            card.addView(starBtn);

            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { showDetail(e); }
            });
            body.addView(card, clp);
        }

        sv.addView(body);
        rootContainer.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1f));
    }

    @Override
    public void onBackPressed() {
        if (drawerOverlay != null && drawerOverlay.getVisibility() == View.VISIBLE) {
            closeDrawer();
            return;
        }
        if (!inSetupScreen && fabRefresh != null && fabRefresh.getVisibility() != View.VISIBLE) {
            showCatalog();
            return;
        }
        super.onBackPressed();
    }

    private boolean isOriginalGmsEnabled(String pkg) {
        if (pkg == null || pkg.isEmpty()) return false;
        boolean defVal = "com.hayagames.luvplace".equals(pkg);
        return getSharedPreferences(PREFS_NAME, MODE_PRIVATE).getBoolean("use_orig_gms_" + pkg, defVal);
    }

    private void setOriginalGmsEnabled(String pkg, boolean enabled) {
        if (pkg == null || pkg.isEmpty()) return;
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putBoolean("use_orig_gms_" + pkg, enabled).apply();
    }

    private int getVmUserId(String pkg) {
        return isOriginalGmsEnabled(pkg) ? 1 : 0;
    }

    private boolean isPkgInstalledInVm(String pkg) {
        return isPkgInstalledInVm(pkg, 0);
    }

    private boolean isPkgInstalledInVm(String pkg, int userId) {
        try {
            return BlackBoxCore.get().isInstalled(pkg, userId);
        } catch (Throwable t) {
            return false;
        }
    }

    private boolean isGameAddedToVm(String pkg) {
        if (pkg == null || pkg.isEmpty()) return false;
        int uid = getVmUserId(pkg);
        return getSharedPreferences(PREFS_NAME, MODE_PRIVATE).getBoolean("vm_added_" + pkg + "_u" + uid, false)
                && isPkgInstalledInVm(pkg, uid);
    }

    private void markGameAddedToVm(String pkg, int userId) {
        if (pkg == null || pkg.isEmpty()) return;
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putBoolean("vm_added_" + pkg + "_u" + userId, true).apply();
    }

    private boolean isPkgInstalledOnHost(String pkg) {
        try {
            getPackageManager().getPackageInfo(pkg, 0);
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    private String formatMb(long bytes) {
        return String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    private boolean downloadBinaryTo(String urlStr, File out, String title, String desc) {
        HttpURLConnection conn = null;
        try {
            conn = (HttpURLConnection) new URL(urlStr).openConnection();
            conn.setInstanceFollowRedirects(true);
            conn.setConnectTimeout(15000);
            conn.setReadTimeout(30000);
            if (conn.getResponseCode() < 200 || conn.getResponseCode() >= 300) return false;
            long total = conn.getContentLength();
            File tmp = new File(out.getAbsolutePath() + ".tmp");
            long downloaded = 0;
            long lastUi = 0;
            try (InputStream is = conn.getInputStream();
                 FileOutputStream fos = new FileOutputStream(tmp, false)) {
                byte[] buf = new byte[16384];
                int n;
                while ((n = is.read(buf)) > 0) {
                    fos.write(buf, 0, n);
                    downloaded += n;
                    long now = System.currentTimeMillis();
                    if (now - lastUi >= 150) {
                        lastUi = now;
                        if (total > 0) {
                            int pct = (int) ((downloaded * 100L) / total);
                            showProgress(title, desc, pct, formatMb(downloaded) + " / " + formatMb(total) + " (" + pct + "%)");
                        } else {
                            showProgress(title, desc, -1, formatMb(downloaded) + " terunduh...");
                        }
                    }
                }
                fos.flush();
            }
            if (total > 0) {
                showProgress(title, desc, 100, formatMb(downloaded) + " / " + formatMb(total) + " (100%)");
            }
            if (out.exists()) out.delete();
            return tmp.renameTo(out);
        } catch (Throwable t) {
            return false;
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private void installAndLaunchAuroraStore() {
        if (isPkgInstalledInVm("com.aurora.store")) {
            BlackBoxCore.get().launchApk("com.aurora.store", 0);
            return;
        }
        showProgress("Menyiapkan Play Store (Aurora)", "Memeriksa Aurora Store...", -1, "Menginstall ke dalam ruang virtual...");
        new Thread(new Runnable() {
            @Override public void run() {
                boolean ok = false;
                try {
                    if (isPkgInstalledOnHost("com.aurora.store")) {
                        InstallResult res = BlackBoxCore.get().installPackageAsUser("com.aurora.store", 0);
                        ok = res != null && res.success;
                    }
                    if (!ok) {
                        File dir = new File(getFilesDir(), "store");
                        if (!dir.exists()) dir.mkdirs();
                        File apk = new File(dir, "AuroraStore.apk");
                        if (!apk.exists() || apk.length() < 1000000) {
                            showProgress("Menyiapkan Play Store (Aurora)", "Mengunduh Aurora Store v4.8.6...", 0, "Download APK resmi dari F-Droid...");
                            downloadBinaryTo("https://f-droid.org/repo/com.aurora.store_78.apk", apk, "Menyiapkan Play Store (Aurora)", "Mengunduh Aurora Store v4.8.6...");
                        }
                        if (apk.exists() && apk.length() > 1000000) {
                            showProgress("Menyiapkan Play Store (Aurora)", "Menginstall ke BlackBox VM...", -1, "Memasang Aurora Store...");
                            InstallResult res = BlackBoxCore.get().installPackageAsUser(apk, 0);
                            ok = (res != null && res.success) || isPkgInstalledInVm("com.aurora.store");
                        }
                    }
                } catch (Throwable ignored) {}
                final boolean success = ok || isPkgInstalledInVm("com.aurora.store");
                hideProgress();
                if (success) {
                    showToast("Aurora Store siap! Membuka...", Toast.LENGTH_SHORT);
                    mainHandler.post(new Runnable() {
                        @Override public void run() {
                            BlackBoxCore.get().launchApk("com.aurora.store", 0);
                        }
                    });
                } else {
                    showToast("Gagal menyiapkan Aurora Store (cek koneksi internet)", Toast.LENGTH_LONG);
                }
            }
        }).start();
    }

    private boolean installOriginalGoogleGmsSync() {
        try {
            if (!isPkgInstalledOnHost("com.google.android.gms")) {
                return false;
            }
            try { BlackBoxCore.get().uninstallGms(0); } catch (Throwable ignored) {}
            InstallResult res = BlackBoxCore.get().installGms(0);
            boolean ok = (res != null && res.success) || isPkgInstalledInVm("com.google.android.gms");
            if (ok) {
                setMicrogVerified(true);
            }
            return ok;
        } catch (Throwable t) {
            return false;
        }
    }

    private boolean ensureMicroGInstalledSync() {
        String[][] apks = new String[][] {
                { "GsfProxy.apk", "https://github.com/microg/GsfProxy/releases/download/v0.1.0/GsfProxy.apk" },
                { "FakeStore.apk", "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.android.vending-84022636.apk" },
                { "GmsCore.apk", "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.google.android.gms-252432036.apk" }
        };
        File sharedDir = new File(FRDJS_DIR, "microg");
        if (!sharedDir.exists()) sharedDir.mkdirs();
        File internalDir = new File(getFilesDir(), "microg");
        if (!internalDir.exists()) internalDir.mkdirs();
        File cacheDir = (sharedDir.exists() && sharedDir.canWrite()) ? sharedDir : internalDir;

        for (int i = 0; i < apks.length; i++) {
            String name = apks[i][0];
            String url = apks[i][1];
            String stepLabel = "(" + (i + 1) + "/" + apks.length + ")";
            File sharedFile = new File(sharedDir, name);
            File internalFile = new File(internalDir, name);
            File out = new File(cacheDir, name);
            if (sharedFile.exists() && sharedFile.length() > 0) {
                out = sharedFile;
            } else if (internalFile.exists() && internalFile.length() > 0) {
                out = internalFile;
                if (sharedDir.exists() && sharedDir.canWrite()) {
                    try (FileInputStream fis = new FileInputStream(internalFile);
                         FileOutputStream fos = new FileOutputStream(sharedFile, false)) {
                        byte[] buf = new byte[16384];
                        int n;
                        while ((n = fis.read(buf)) > 0) fos.write(buf, 0, n);
                        fos.flush();
                        out = sharedFile;
                    } catch (Throwable ignored) {
                    }
                }
            } else if (!out.exists() || out.length() == 0) {
                showProgress("Menyiapkan microG (GMS)", "Mengunduh " + name + " " + stepLabel + "...", 0, "Disimpan ke " + cacheDir.getAbsolutePath());
                downloadBinaryTo(url, out, "Menyiapkan microG (GMS)", "Mengunduh " + name + " " + stepLabel + "...");
            }
            if (out.exists() && out.length() > 0) {
                showProgress("Menyiapkan microG (GMS)", "Menginstall " + name + " ke VM " + stepLabel + "...", -1, "Memasang dari cache lokal ke ruang virtual...");
                try {
                    BlackBoxCore.get().installPackageAsUser(out, 0);
                } catch (Throwable ignored) {
                }
            }
        }
        for (int i = 0; i < 8; i++) {
            if (isPkgInstalledInVm("com.google.android.gms") && isPkgInstalledInVm("com.android.vending")) {
                setMicrogVerified(true);
                return true;
            }
            try { Thread.sleep(250); } catch (InterruptedException ignored) {}
        }
        boolean ok = isPkgInstalledInVm("com.google.android.gms") && isPkgInstalledInVm("com.android.vending");
        setMicrogVerified(ok);
        return ok;
    }

    private void backupMicroGToSharedAsync() {
        new Thread(new Runnable() {
            @Override public void run() {
                File internalDir = new File(getFilesDir(), "microg");
                File sharedDir = new File(FRDJS_DIR, "microg");
                if (!internalDir.exists()) return;
                if (!sharedDir.exists()) sharedDir.mkdirs();
                if (!sharedDir.exists() || !sharedDir.canWrite()) return;
                String[] names = new String[] { "GsfProxy.apk", "FakeStore.apk", "GmsCore.apk" };
                for (String name : names) {
                    File src = new File(internalDir, name);
                    File dst = new File(sharedDir, name);
                    if (src.exists() && src.length() > 0 && (!dst.exists() || dst.length() == 0)) {
                        try (FileInputStream fis = new FileInputStream(src);
                             FileOutputStream fos = new FileOutputStream(dst, false)) {
                            byte[] buf = new byte[16384];
                            int n;
                            while ((n = fis.read(buf)) > 0) fos.write(buf, 0, n);
                            fos.flush();
                        } catch (Throwable ignored) {
                        }
                    }
                }
            }
        }).start();
    }

    private void ensureInstalledAndLaunch(final String pkg, final Button btn, final String originalText, final boolean withMod) {
        if (pkg == null || pkg.isEmpty()) {
            showToast("Package game tidak ditemukan di script", Toast.LENGTH_SHORT);
            return;
        }
        final int vmUserId = getVmUserId(pkg);
        final boolean gameReady = isPkgInstalledInVm(pkg, vmUserId);
        if (gameReady) {
            SharedPreferences vmPrefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
            String prevPkg = vmPrefs.getString("last_launched_pkg", "");
            int prevUid = vmPrefs.getInt("last_launched_uid", 0);
            if (!prevPkg.isEmpty() && (!prevPkg.equals(pkg) || prevUid != vmUserId)) {
                try {
                    BlackBoxCore.get().stopPackage(prevPkg, prevUid);
                } catch (Throwable ignored) {}
            }
            vmPrefs.edit().putString("last_launched_pkg", pkg).putInt("last_launched_uid", vmUserId).apply();
            if (withMod) ensureOverlayStarted();
            else stopOverlayService();
            BlackBoxCore.get().launchApk(pkg, vmUserId);
            return;
        }
        if (!isPkgInstalledOnHost(pkg)) {
            showToast("Game " + pkg + " belum terpasang di HP kamu", Toast.LENGTH_LONG);
            return;
        }
        btn.setEnabled(false);
        btn.setText("Menyiapkan VM...");
        showProgress("Menyiapkan Game di VM", "Menginstall " + pkg + " ke VM otomatis...", -1, "Menyalin APK dari HP ke ruang virtual...");
        new Thread(new Runnable() {
            @Override
            public void run() {
                InstallResult res = null;
                String err = null;
                boolean installed = isPkgInstalledInVm(pkg, vmUserId);
                if (!installed) {
                    try {
                        if (vmUserId == 1) {
                            try { BlackBoxCore.get().createUser(1); } catch (Throwable ignored) {}
                            if (!isPkgInstalledInVm("com.google.android.gms", 1)) {
                                BlackBoxCore.get().installGms(1);
                            }
                        }
                        res = BlackBoxCore.get().installPackageAsUser(pkg, vmUserId);
                        if (res != null && res.success) {
                            showProgress("Memverifikasi VM", "Memastikan " + pkg + " terdeteksi di VM...", -1, "Sinkronisasi paket VM...");
                            for (int i = 0; i < 12; i++) {
                                if (isPkgInstalledInVm(pkg, vmUserId)) {
                                    installed = true;
                                    break;
                                }
                                try { Thread.sleep(250); } catch (InterruptedException ignored) {}
                            }
                            if (!installed) installed = true;
                        }
                    } catch (Throwable t) {
                        err = t.getMessage();
                    }
                }
                hideProgress();
                final boolean finalOk = installed;
                final InstallResult finalRes = res;
                final String finalErr = err;
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        btn.setEnabled(true);
                        btn.setText(originalText);
                        if (finalOk) {
                            if (withMod) ensureOverlayStarted();
                            else stopOverlayService();
                            BlackBoxCore.get().launchApk(pkg, vmUserId);
                        } else {
                            String msg = finalErr != null ? finalErr : (finalRes != null ? finalRes.msg : "Unknown error");
                            showToast("Gagal auto-install VM: " + msg, Toast.LENGTH_LONG);
                        }
                    }
                });
            }
        }).start();
    }

    private static final int REQ_SAF_DATA_TREE = 2001;
    private ScriptEntry pendingSafEntry;

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_SAF_DATA_TREE && resultCode == RESULT_OK && data != null && data.getData() != null) {
            final Uri treeUri = data.getData();
            final ScriptEntry entry = pendingSafEntry;
            pendingSafEntry = null;
            if (entry != null) {
                try {
                    getContentResolver().takePersistableUriPermission(treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (Throwable ignored) {}
                copyDataViaSafAsync(entry, treeUri);
            }
        }
    }

    private static void collectFileStats(File dir, long[] outBytesAndCount) {
        if (dir == null || !dir.exists()) return;
        if (dir.isFile()) {
            outBytesAndCount[0] += dir.length();
            outBytesAndCount[1] += 1;
            return;
        }
        File[] children = dir.listFiles();
        if (children == null) return;
        for (File f : children) {
            collectFileStats(f, outBytesAndCount);
        }
    }

    private void copyDirWithProgress(File src, File dst, final String title,
                                     long[] state /* [copiedBytes, totalBytes, copiedFiles, totalFiles, lastUiMs, skippedFiles] */) {
        if (src == null || !src.exists()) return;
        if (src.isDirectory()) {
            if (!dst.exists()) dst.mkdirs();
            File[] children = src.listFiles();
            if (children == null) return;
            for (File f : children) {
                copyDirWithProgress(f, new File(dst, f.getName()), title, state);
            }
            return;
        }
        if (dst.getParentFile() != null && !dst.getParentFile().exists()) {
            dst.getParentFile().mkdirs();
        }
        if (dst.exists() && dst.length() == src.length()) {
            state[0] += src.length();
            state[2] += 1;
            return;
        }
        byte[] buf = new byte[65536];
        try (InputStream is = new FileInputStream(src);
             FileOutputStream os = new FileOutputStream(dst, false)) {
            int n;
            while ((n = is.read(buf)) > 0) {
                os.write(buf, 0, n);
                state[0] += n;
                long now = System.currentTimeMillis();
                if (now - state[4] >= 250) {
                    state[4] = now;
                    int pct = state[1] > 0 ? (int) (10 + (state[0] * 90L / state[1])) : 50;
                    String detail = String.format(Locale.US, "%.1f MB / %.1f MB (%d/%d file) • %s",
                            state[0] / (1024.0 * 1024.0),
                            state[1] / (1024.0 * 1024.0),
                            state[2], state[3], src.getName());
                    showProgress("Instalasi Data Game",
                            "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                            Math.min(99, pct), detail);
                }
            }
            os.flush();
            state[2] += 1;
        } catch (Throwable t) {
            state[5] += 1;
            if (dst.exists() && dst.length() == 0) {
                //noinspection ResultOfMethodCallIgnored
                dst.delete();
            }
        }
    }

    private void promptSafDataCopy(final ScriptEntry e) {
        new AlertDialog.Builder(this)
                .setTitle("Izin Folder Android/data")
                .setMessage("Android memblokir akses file langsung ke Android/data/" + e.pkg
                        + ".\n\nKlik 'Pilih Folder' lalu tap 'Gunakan Folder Ini' (Use this folder) untuk menyalin data game secara offline.")
                .setPositiveButton("Pilih Folder", new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface dialog, int which) {
                        pendingSafEntry = e;
                        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                        if (Build.VERSION.SDK_INT >= 26) {
                            String docId = "primary:Android/data/" + e.pkg;
                            Uri initialUri = DocumentsContract.buildDocumentUri(
                                    "com.android.externalstorage.documents", docId);
                            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, initialUri);
                        }
                        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                        try {
                            startActivityForResult(intent, REQ_SAF_DATA_TREE);
                        } catch (Exception ex) {
                            showToast("Gagal membuka pemilih folder: " + ex.getMessage(), Toast.LENGTH_LONG);
                        }
                    }
                })
                .setNegativeButton("Batal", null)
                .show();
    }

    private void collectSafStats(Uri treeUri, String docId, long[] outBytesAndCount) {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, docId);
        String[] proj = new String[] {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_MIME_TYPE,
                DocumentsContract.Document.COLUMN_SIZE
        };
        try (Cursor c = getContentResolver().query(childrenUri, proj, null, null, null)) {
            if (c == null) return;
            while (c.moveToNext()) {
                String cid = c.getString(0);
                String mime = c.getString(1);
                long sz = c.getLong(2);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    collectSafStats(treeUri, cid, outBytesAndCount);
                } else {
                    outBytesAndCount[0] += Math.max(0L, sz);
                    outBytesAndCount[1] += 1;
                }
            }
        } catch (Throwable ignored) {}
    }

    private void copySafTreeRecursive(Uri treeUri, String docId, File dstDir, String title, long[] state) {
        if (!dstDir.exists()) dstDir.mkdirs();
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, docId);
        String[] proj = new String[] {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE,
                DocumentsContract.Document.COLUMN_SIZE
        };
        try (Cursor c = getContentResolver().query(childrenUri, proj, null, null, null)) {
            if (c == null) return;
            byte[] buf = new byte[65536];
            while (c.moveToNext()) {
                String cid = c.getString(0);
                String name = c.getString(1);
                String mime = c.getString(2);
                long sz = c.getLong(3);
                if (name == null || name.isEmpty()) continue;
                File target = new File(dstDir, name);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    copySafTreeRecursive(treeUri, cid, target, title, state);
                } else {
                    if (target.exists() && sz > 0 && target.length() == sz) {
                        state[0] += sz;
                        state[2] += 1;
                        continue;
                    }
                    Uri fileUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, cid);
                    try (InputStream is = getContentResolver().openInputStream(fileUri);
                         FileOutputStream os = new FileOutputStream(target, false)) {
                        if (is != null) {
                            int n;
                            while ((n = is.read(buf)) > 0) {
                                os.write(buf, 0, n);
                                state[0] += n;
                                long now = System.currentTimeMillis();
                                if (now - state[4] >= 250) {
                                    state[4] = now;
                                    int pct = state[1] > 0 ? (int) (10 + (state[0] * 90L / state[1])) : 50;
                                    String detail = String.format(Locale.US, "%.1f MB / %.1f MB (%d/%d file) • %s",
                                            state[0] / (1024.0 * 1024.0),
                                            state[1] / (1024.0 * 1024.0),
                                            state[2], state[3], name);
                                    showProgress("Instalasi Data Game",
                                            "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                                            Math.min(99, pct), detail);
                                }
                            }
                            os.flush();
                            state[2] += 1;
                        }
                    } catch (Throwable t) {
                        state[5] += 1;
                    }
                }
            }
        } catch (Throwable ignored) {}
    }

    private void copyDataViaSafAsync(final ScriptEntry e, final Uri treeUri) {
        showProgress("Instalasi Data Game",
                "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                10, "Memindai folder yang dipilih...");
        new Thread(new Runnable() {
            @Override public void run() {
                String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
                long[] stats = new long[2];
                collectSafStats(treeUri, rootDocId, stats);
                long[] state = new long[] { 0L, stats[0], 0L, stats[1], 0L, 0L };
                File dstData = new File(BEnvironment.getExternalUserDir(getVmUserId(e.pkg)), "Android/data/" + e.pkg);
                copySafTreeRecursive(treeUri, rootDocId, dstData, e.title, state);
                showProgress("Instalasi Selesai", e.title + " siap!", 100,
                        String.format(Locale.US, "Berhasil menyalin %.1f MB (%d file)",
                                state[0] / (1024.0 * 1024.0), state[2]));
                try { Thread.sleep(400); } catch (InterruptedException ignored) {}
                hideProgress();
                final long copied = state[2];
                mainHandler.post(new Runnable() {
                    @Override public void run() {
                        markGameAddedToVm(e.pkg, getVmUserId(e.pkg));
                        showToast("Berhasil menyalin " + copied + " file ke VM!", Toast.LENGTH_LONG);
                        showDetail(e);
                    }
                });
            }
        }).start();
    }

    private void addGameToVmWithData(final ScriptEntry e) {
        if (e.pkg == null || e.pkg.isEmpty()) {
            showToast("Package game tidak diketahui", Toast.LENGTH_SHORT);
            return;
        }
        if (!isPkgInstalledOnHost(e.pkg)) {
            showToast("Game " + e.pkg + " belum terpasang di HP kamu", Toast.LENGTH_LONG);
            return;
        }
        if (!hasStoragePermission()) {
            showToast("Aktifkan izin Akses Semua File agar bisa menyalin data game", Toast.LENGTH_LONG);
            if (Build.VERSION.SDK_INT >= 30) {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                            Uri.parse("package:" + getPackageName())));
                } catch (Exception ex) {
                    try {
                        startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                    } catch (Exception ignored) {}
                }
            } else if (Build.VERSION.SDK_INT >= 23) {
                requestPermissions(new String[] {
                        "android.permission.READ_EXTERNAL_STORAGE",
                        "android.permission.WRITE_EXTERNAL_STORAGE"
                }, 1003);
            }
            return;
        }

        final int vmUserId = getVmUserId(e.pkg);
        showProgress("Instalasi Game ke VM",
                "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                2, "Memeriksa status game di ruang virtual (User " + vmUserId + ")...");
        new Thread(new Runnable() {
            @Override
            public void run() {
                String err = null;
                boolean vmOk = isPkgInstalledInVm(e.pkg, vmUserId);
                try {
                    if (vmUserId == 1) {
                        try { BlackBoxCore.get().createUser(1); } catch (Throwable ignored) {}
                        if (!isPkgInstalledInVm("com.google.android.gms", 1)) {
                            showProgress("Menyiapkan GMS Asli (User 1)",
                                    "Menyalin Google Play Services asli dari HP ke ruang terpisah...",
                                    4, "Tidak mengganggu game microG di User 0...");
                            BlackBoxCore.get().installGms(1);
                        }
                    }
                    if (!vmOk) {
                        showProgress("Instalasi Game ke VM",
                                "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                                5, "Menyalin APK " + e.title + " dari HP ke ruang virtual...");
                        InstallResult res = BlackBoxCore.get().installPackageAsUser(e.pkg, vmUserId);
                        if (res == null || !res.success) {
                            err = res != null && res.msg != null ? res.msg : "Gagal install APK ke VM";
                        } else {
                            for (int i = 0; i < 12; i++) {
                                if (isPkgInstalledInVm(e.pkg, vmUserId)) {
                                    vmOk = true;
                                    break;
                                }
                                try { Thread.sleep(250); } catch (InterruptedException ignored) {}
                            }
                            if (!vmOk) vmOk = true;
                        }
                    }

                    int copiedRoots = 0;
                    if (vmOk) {
                        File extRoot = Environment.getExternalStorageDirectory();
                        File vmExtRoot = BEnvironment.getExternalUserDir(vmUserId);
                        File srcData = new File(extRoot, "Android/data/" + e.pkg);
                        File dstData = new File(vmExtRoot, "Android/data/" + e.pkg);
                        File srcObb = new File(extRoot, "Android/obb/" + e.pkg);
                        File dstObb = new File(vmExtRoot, "Android/obb/" + e.pkg);

                        showProgress("Instalasi Data Game",
                                "Offline — tidak memakai kuota/data, hanya menyalin dari file original yang sudah terdownload.",
                                10, "Memindai Android/data & Android/obb...");
                        long[] stats = new long[2];
                        if (srcData.exists() && srcData.canRead()) {
                            collectFileStats(srcData, stats);
                            copiedRoots++;
                        }
                        if (srcObb.exists() && srcObb.canRead()) {
                            collectFileStats(srcObb, stats);
                            copiedRoots++;
                        }

                        long copiedCount = 0;
                        long skippedCount = 0;
                        if (stats[0] > 0) {
                            long[] state = new long[] { 0L, stats[0], 0L, stats[1], 0L, 0L };
                            if (srcData.exists() && srcData.canRead()) {
                                copyDirWithProgress(srcData, dstData, e.title, state);
                            }
                            if (srcObb.exists() && srcObb.canRead()) {
                                copyDirWithProgress(srcObb, dstObb, e.title, state);
                            }
                            copiedCount = state[2];
                            skippedCount = state[5];
                            showProgress("Instalasi Selesai", e.title + " siap!", 100,
                                    String.format(Locale.US, "Berhasil menyalin %.1f MB (%d file)",
                                            state[0] / (1024.0 * 1024.0), state[2]));
                            try { Thread.sleep(400); } catch (InterruptedException ignored) {}
                        }

                        final boolean needSaf = (copiedCount == 0 && skippedCount > 0)
                                || (copiedRoots == 0 && Build.VERSION.SDK_INT >= 30);
                        hideProgress();
                        final boolean finalOk = vmOk;
                        final String finalErr = err;
                        final long finalCopied = copiedCount;
                        final long finalSkipped = skippedCount;
                        mainHandler.post(new Runnable() {
                            @Override public void run() {
                                if (!finalOk) {
                                    showToast("Gagal Add Game: " + (finalErr != null ? finalErr : "Unknown error"), Toast.LENGTH_LONG);
                                    return;
                                }
                                if (needSaf) {
                                    markGameAddedToVm(e.pkg, vmUserId);
                                    showDetail(e);
                                    promptSafDataCopy(e);
                                    return;
                                }
                                markGameAddedToVm(e.pkg, vmUserId);
                                String msg = finalCopied > 0
                                        ? String.format(Locale.US, "Game & %d file data disalin ke VM%s!",
                                                finalCopied, finalSkipped > 0 ? " (" + finalSkipped + " dilewati)" : "")
                                        : "APK terpasang di VM (data asli kosong).";
                                showToast(msg, Toast.LENGTH_LONG);
                                showDetail(e);
                            }
                        });
                        return;
                    }

                    final boolean finalOk = vmOk;
                    final String finalErr = err;
                    hideProgress();
                    mainHandler.post(new Runnable() {
                        @Override public void run() {
                            showToast("Gagal Add Game: " + (finalErr != null ? finalErr : "Unknown error"), Toast.LENGTH_LONG);
                            if (finalOk) showDetail(e);
                        }
                    });
                } catch (final Throwable t) {
                    hideProgress();
                    mainHandler.post(new Runnable() {
                        @Override public void run() {
                            showToast("Error instalasi: " + t.getMessage(), Toast.LENGTH_LONG);
                        }
                    });
                }
            }
        }).start();
    }

    private void downloadMod(final ScriptEntry e, final Runnable onDone) {
        if (e.downloadUrl == null || e.downloadUrl.isEmpty()) {
            showToast("URL unduhan tidak tersedia (mode lokal)", Toast.LENGTH_SHORT);
            return;
        }
        showProgress("Mengunduh Mod", "Mengunduh " + e.fileName + "...", 0, "Menghubungkan ke server...");
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    File dst = getModCacheFile(e.fileName);
                    String dlSep = e.downloadUrl.contains("?") ? "&" : "?";
                    String freshUrl = e.downloadUrl + dlSep + "t=" + System.currentTimeMillis();
                    boolean ok = downloadBinaryTo(freshUrl, dst, "Mengunduh Mod", "Mengunduh " + e.fileName + "...");
                    if (!ok) {
                        showProgress("Mengunduh Mod", "Mengunduh " + e.fileName + "...", -1, "Mengambil data mod...");
                        String content = httpGet(freshUrl);
                        try (FileOutputStream fos = new FileOutputStream(dst, false)) {
                            fos.write(content.getBytes(StandardCharsets.UTF_8));
                            fos.flush();
                        }
                    }
                    if (!e.pkg.isEmpty() && isPkgInstalledOnHost(e.pkg)) {
                        int uid = getVmUserId(e.pkg);
                        if (!isPkgInstalledInVm(e.pkg, uid)) {
                            showProgress("Auto-Install VM", "Memasukkan " + e.title + " ke VM...", -1, "Menyalin APK dari HP ke ruang virtual...");
                            try {
                                InstallResult res = BlackBoxCore.get().installPackageAsUser(e.pkg, uid);
                                if (res != null && res.success) {
                                    showProgress("Verifikasi VM", "Menunggu " + e.title + " terdeteksi di VM...", -1, "Refresh status VM...");
                                    for (int i = 0; i < 12; i++) {
                                        if (isPkgInstalledInVm(e.pkg, uid)) break;
                                        try { Thread.sleep(250); } catch (InterruptedException ignored) {}
                                    }
                                }
                            } catch (Throwable ignored) {
                            }
                        }
                    }
                    hideProgress();
                    mainHandler.post(new Runnable() {
                        @Override
                        public void run() {
                            showToast("Mod terunduh & siap di VM!", Toast.LENGTH_SHORT);
                            if (onDone != null) onDone.run();
                        }
                    });
                } catch (final Exception ex) {
                    hideProgress();
                    mainHandler.post(new Runnable() {
                        @Override
                        public void run() {
                            showToast("Gagal unduh: " + ex.getMessage(), Toast.LENGTH_LONG);
                        }
                    });
                }
            }
        }).start();
    }

    private void showDetail(final ScriptEntry e) {
        if (fabRefresh != null) fabRefresh.setVisibility(View.GONE);
        rootContainer.removeAllViews();

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackgroundColor(Color.parseColor("#111827"));
        header.setPadding(dp(12), dp(12), dp(14), dp(12));

        Button backBtn = new Button(this);
        backBtn.setText("←");
        backBtn.setTextColor(Color.WHITE);
        backBtn.setTextSize(16);
        backBtn.setBackgroundColor(Color.TRANSPARENT);
        backBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showCatalog(); }
        });
        header.addView(backBtn, new LinearLayout.LayoutParams(dp(44), -2));

        TextView hTitle = new TextView(this);
        hTitle.setText(e.title);
        hTitle.setTextColor(Color.WHITE);
        hTitle.setTextSize(17);
        hTitle.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(hTitle);
        rootContainer.addView(header);

        ScrollView sv = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(14), dp(14), dp(14), dp(14));

        LinearLayout infoCard = new LinearLayout(this);
        infoCard.setOrientation(LinearLayout.VERTICAL);
        infoCard.setBackground(cardBg(Color.parseColor("#162032"), Color.parseColor("#263449"), 14));
        infoCard.setPadding(dp(16), dp(16), dp(16), dp(16));
        LinearLayout.LayoutParams iclp = new LinearLayout.LayoutParams(-1, -2);
        iclp.bottomMargin = dp(12);

        TextView titleTv = new TextView(this);
        titleTv.setText(e.title);
        titleTv.setTextColor(Color.WHITE);
        titleTv.setTextSize(19);
        titleTv.setTypeface(Typeface.DEFAULT_BOLD);
        titleTv.setGravity(Gravity.CENTER);
        infoCard.addView(titleTv);

        TextView pkgTv = new TextView(this);
        pkgTv.setText((e.pkg.isEmpty() ? e.fileName : e.pkg) + (e.version.isEmpty() ? "" : " • v" + e.version));
        pkgTv.setTextColor(Color.parseColor("#94A3B8"));
        pkgTv.setTextSize(12);
        pkgTv.setGravity(Gravity.CENTER);
        pkgTv.setPadding(0, dp(4), 0, dp(10));
        infoCard.addView(pkgTv);

        final File scriptFile = resolveScriptFile(e);
        final boolean isDownloaded = scriptFile != null;
        final boolean inVm = !e.pkg.isEmpty() && isGameAddedToVm(e.pkg);

        LinearLayout badges = new LinearLayout(this);
        badges.setGravity(Gravity.CENTER);
        badges.addView(badge("arm64-v8a (64-bit)", Color.parseColor("#451A1A"), Color.parseColor("#FCA5A5")));

        TextView vmBadge = badge(inVm ? "VM: Siap" : "VM: Belum Di-Add",
                inVm ? Color.parseColor("#064E3B") : Color.parseColor("#78350F"),
                inVm ? Color.parseColor("#6EE7B7") : Color.parseColor("#FDE68A"));
        LinearLayout.LayoutParams vblp = new LinearLayout.LayoutParams(-2, -2);
        vblp.leftMargin = dp(8);
        badges.addView(vmBadge, vblp);

        TextView st = badge(isDownloaded ? "Terunduh" : "Tidak diunduh",
                isDownloaded ? Color.parseColor("#064E3B") : Color.parseColor("#334155"),
                isDownloaded ? Color.parseColor("#6EE7B7") : Color.parseColor("#CBD5E1"));
        LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(-2, -2);
        stlp.leftMargin = dp(8);
        badges.addView(st, stlp);
        infoCard.addView(badges);

        Button addGameBtn = new Button(this);
        addGameBtn.setText(inVm ? "Sync / Copy Ulang Data Game ke VM" : "Add Game ke VM (Install + Copy Data)");
        addGameBtn.setTextColor(Color.WHITE);
        addGameBtn.setTextSize(13);
        addGameBtn.setTypeface(Typeface.DEFAULT_BOLD);
        addGameBtn.setBackground(cardBg(Color.parseColor(inVm ? "#1E40AF" : "#D97706"), 0, 10));
        addGameBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                addGameToVmWithData(e);
            }
        });
        LinearLayout.LayoutParams aglp = new LinearLayout.LayoutParams(-1, dp(42));
        aglp.topMargin = dp(12);
        infoCard.addView(addGameBtn, aglp);

        if (e.pkg != null && !e.pkg.isEmpty()) {
            Switch gmsModeSw = new Switch(this);
            boolean useOrigGms = isOriginalGmsEnabled(e.pkg);
            gmsModeSw.setText(useOrigGms
                    ? "GMS Support: Google GMS Asli (User 1)"
                    : "GMS Support: microG Ringan (User 0)");
            gmsModeSw.setTextColor(Color.parseColor(useOrigGms ? "#6EE7B7" : "#CBD5E1"));
            gmsModeSw.setTextSize(12);
            gmsModeSw.setChecked(useOrigGms);
            gmsModeSw.setPadding(0, dp(10), 0, dp(2));
            gmsModeSw.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override public void onCheckedChanged(CompoundButton buttonView, boolean isChecked) {
                    setOriginalGmsEnabled(e.pkg, isChecked);
                    showDetail(e);
                }
            });
            infoCard.addView(gmsModeSw);
        }

        TextView offlineNote = new TextView(this);
        offlineNote.setText("Proses ini tidak menggunakan kuota/data internet, hanya menyalin dari file original yang sudah terdownload.");
        offlineNote.setTextColor(Color.parseColor("#94A3B8"));
        offlineNote.setTextSize(11);
        offlineNote.setGravity(Gravity.CENTER);
        offlineNote.setPadding(0, dp(4), 0, 0);
        infoCard.addView(offlineNote);

        LinearLayout cacheRow = new LinearLayout(this);
        cacheRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams crlp = new LinearLayout.LayoutParams(-1, -2);
        crlp.topMargin = dp(8);

        Button forceDlBtn = new Button(this);
        forceDlBtn.setText(isDownloaded ? "Paksa Unduh Ulang" : "Unduh Mod");
        forceDlBtn.setTextColor(Color.WHITE);
        forceDlBtn.setTextSize(12);
        forceDlBtn.setBackground(cardBg(Color.parseColor("#0284C7"), 0, 10));
        forceDlBtn.setEnabled(inVm);
        forceDlBtn.setAlpha(inVm ? 1.0f : 0.45f);
        forceDlBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                downloadMod(e, new Runnable() {
                    @Override public void run() { showDetail(e); }
                });
            }
        });
        LinearLayout.LayoutParams fdlp = new LinearLayout.LayoutParams(0, dp(40), 1f);
        fdlp.rightMargin = dp(6);
        cacheRow.addView(forceDlBtn, fdlp);

        Button resetBtn = new Button(this);
        resetBtn.setText("Hapus Cache");
        resetBtn.setTextColor(Color.WHITE);
        resetBtn.setTextSize(12);
        resetBtn.setBackground(cardBg(Color.parseColor("#78350F"), 0, 10));
        resetBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                FridaLoaderHook.clearActiveScript();
                File cached = getModCacheFile(e.fileName);
                if (cached.exists()) cached.delete();
                showToast("Cache mod dibersihkan", Toast.LENGTH_SHORT);
                showDetail(e);
            }
        });
        cacheRow.addView(resetBtn, new LinearLayout.LayoutParams(0, dp(40), 1f));
        infoCard.addView(cacheRow, crlp);
        body.addView(infoCard, iclp);

        LinearLayout featCard = new LinearLayout(this);
        featCard.setOrientation(LinearLayout.VERTICAL);
        featCard.setBackground(cardBg(Color.parseColor("#162032"), Color.parseColor("#263449"), 14));
        featCard.setPadding(dp(16), dp(14), dp(16), dp(14));
        TextView featTitle = new TextView(this);
        featTitle.setText("Tentang / Fitur Mod");
        featTitle.setTextColor(Color.WHITE);
        featTitle.setTextSize(15);
        featTitle.setTypeface(Typeface.DEFAULT_BOLD);
        featTitle.setPadding(0, 0, 0, dp(8));
        featCard.addView(featTitle);

        StringBuilder sb = new StringBuilder();
        if (e.features.isEmpty()) {
            sb.append("• Script: ").append(e.fileName);
        } else {
            for (String f : e.features) {
                sb.append("• ").append(f).append('\n');
            }
        }
        TextView featList = new TextView(this);
        featList.setText(sb.toString().trim());
        featList.setTextColor(Color.parseColor("#CBD5E1"));
        featList.setTextSize(13);
        featCard.addView(featList);
        body.addView(featCard);

        sv.addView(body);
        rootContainer.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1f));

        LinearLayout bottom = new LinearLayout(this);
        bottom.setOrientation(LinearLayout.VERTICAL);
        bottom.setBackgroundColor(Color.parseColor("#111827"));
        bottom.setPadding(dp(14), dp(10), dp(14), dp(14));

        final Button modBtn = new Button(this);
        final String modBtnText = !inVm
                ? "Add Game ke VM Terlebih Dahulu"
                : (isDownloaded ? "Jalankan dengan Mod" : "Unduh & Jalankan dengan Mod");
        modBtn.setText(modBtnText);
        modBtn.setTextColor(Color.WHITE);
        modBtn.setTextSize(14);
        modBtn.setTypeface(Typeface.DEFAULT_BOLD);
        modBtn.setBackground(cardBg(Color.parseColor("#0F766E"), 0, 12));
        modBtn.setEnabled(inVm);
        modBtn.setAlpha(inVm ? 1.0f : 0.45f);
        LinearLayout.LayoutParams mlp = new LinearLayout.LayoutParams(-1, dp(46));
        mlp.bottomMargin = dp(8);
        modBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (scriptFile == null) {
                    downloadMod(e, new Runnable() {
                        @Override public void run() {
                            File readyFile = resolveScriptFile(e);
                            if (readyFile != null && FridaLoaderHook.prepareActiveScript(readyFile.getAbsolutePath())) {
                                FridaLoaderHook.setTargetPackage(e.pkg);
                                ensureInstalledAndLaunch(e.pkg, modBtn, "Jalankan dengan Mod", true);
                            } else {
                                showDetail(e);
                            }
                        }
                    });
                    return;
                }
                boolean ok = FridaLoaderHook.prepareActiveScript(scriptFile.getAbsolutePath());
                FridaLoaderHook.setTargetPackage(e.pkg);
                if (!ok) {
                    showToast("Gagal menyiapkan script", Toast.LENGTH_SHORT);
                    return;
                }
                ensureInstalledAndLaunch(e.pkg, modBtn, modBtnText, true);
            }
        });
        bottom.addView(modBtn, mlp);

        final Button stdBtn = new Button(this);
        final String stdBtnText = "Standar (Tanpa Mod)";
        stdBtn.setText(stdBtnText);
        stdBtn.setTextColor(Color.parseColor("#60A5FA"));
        stdBtn.setTextSize(14);
        stdBtn.setBackground(cardBg(Color.parseColor("#0B1120"), Color.parseColor("#1D4ED8"), 12));
        stdBtn.setEnabled(inVm);
        stdBtn.setAlpha(inVm ? 1.0f : 0.45f);
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(-1, dp(44));
        stdBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                FridaLoaderHook.setTargetPackage("NONE");
                ensureInstalledAndLaunch(e.pkg, stdBtn, stdBtnText, false);
            }
        });
        bottom.addView(stdBtn, slp);

        rootContainer.addView(bottom);
    }
}
