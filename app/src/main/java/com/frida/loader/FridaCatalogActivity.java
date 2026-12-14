package com.frida.loader;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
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
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import top.niunaijun.blackbox.BlackBoxCore;
import top.niunaijun.blackbox.entity.pm.InstallResult;

public class FridaCatalogActivity extends Activity {

    private static final String CATALOG_URL =
            "https://raw.githubusercontent.com/xwayz69/NewBlackbox/main/scripts/catalog.json";
    private static final String FRDJS_DIR = "/storage/emulated/0/Documents/frdjs";

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final List<ScriptEntry> catalogEntries = new ArrayList<>();
    private LinearLayout rootContainer;
    private TextView toastBanner;
    private FrameLayout progressOverlay;
    private TextView progressTitleTv;
    private TextView progressDescTv;
    private ProgressBar progressBar;
    private TextView progressDetailTv;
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
        loadCatalogAsync();
    }

    @Override
    protected void onResume() {
        super.onResume();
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
                    String json = httpGet(CATALOG_URL);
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

    private void showCatalog() {
        rootContainer.removeAllViews();

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackgroundColor(Color.parseColor("#111827"));
        header.setPadding(dp(14), dp(12), dp(14), dp(12));

        LinearLayout titleCol = new LinearLayout(this);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        TextView hTitle = new TextView(this);
        hTitle.setText("Frida-Injektor");
        hTitle.setTextColor(Color.WHITE);
        hTitle.setTextSize(18);
        hTitle.setTypeface(Typeface.DEFAULT_BOLD);
        TextView hSub = new TextView(this);
        hSub.setText(statusBanner);
        hSub.setTextColor(Color.parseColor("#94A3B8"));
        hSub.setTextSize(11);
        titleCol.addView(hTitle);
        titleCol.addView(hSub);
        header.addView(titleCol, new LinearLayout.LayoutParams(0, -2, 1f));

        final Button gmsBtn = new Button(this);
        boolean gmsReady = isPkgInstalledInVm("com.google.android.gms");
        gmsBtn.setText(gmsReady ? "GMS ✓" : "GMS");
        gmsBtn.setTextColor(Color.WHITE);
        gmsBtn.setTextSize(11);
        gmsBtn.setBackground(cardBg(Color.parseColor(gmsReady ? "#0F766E" : "#1D4ED8"), 0, 8));
        gmsBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                gmsBtn.setEnabled(false);
                gmsBtn.setText("GMS...");
                showProgress("Menyiapkan Google Services", "Memeriksa komponen microG...", -1, "");
                new Thread(new Runnable() {
                    @Override public void run() {
                        final boolean ok = ensureMicroGInstalledSync();
                        hideProgress();
                        mainHandler.post(new Runnable() {
                            @Override public void run() {
                                gmsBtn.setEnabled(true);
                                if (ok) {
                                    gmsBtn.setText("GMS ✓");
                                    gmsBtn.setBackground(cardBg(Color.parseColor("#0F766E"), 0, 8));
                                    showToast("microG (Google Services) aktif di VM!", Toast.LENGTH_LONG);
                                } else {
                                    gmsBtn.setText("GMS");
                                    showToast("Gagal install microG, tahan tombol GMS untuk GMS Manager", Toast.LENGTH_LONG);
                                }
                            }
                        });
                    }
                }).start();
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
        LinearLayout.LayoutParams glp = new LinearLayout.LayoutParams(-2, dp(36));
        glp.rightMargin = dp(6);
        header.addView(gmsBtn, glp);

        Button refreshBtn = new Button(this);
        refreshBtn.setText("↻");
        refreshBtn.setTextColor(Color.WHITE);
        refreshBtn.setTextSize(14);
        refreshBtn.setBackground(cardBg(Color.parseColor("#334155"), 0, 8));
        refreshBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { loadCatalogAsync(); }
        });
        header.addView(refreshBtn, new LinearLayout.LayoutParams(dp(40), dp(36)));
        rootContainer.addView(header);

        ScrollView sv = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(14), dp(14), dp(14), dp(24));

        if (!hasOverlayPermission()) {
            Button permBtn = new Button(this);
            permBtn.setText("Izin Overlay belum aktif — Tap untuk Aktifkan");
            permBtn.setTextColor(Color.WHITE);
            permBtn.setTextSize(12);
            permBtn.setBackground(cardBg(Color.parseColor("#B91C1C"), 0, 10));
            permBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    try {
                        Intent i = new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                                Uri.parse("package:" + getPackageName()));
                        startActivity(i);
                    } catch (Exception ignored) {
                    }
                }
            });
            LinearLayout.LayoutParams pblp = new LinearLayout.LayoutParams(-1, dp(42));
            pblp.bottomMargin = dp(12);
            body.addView(permBtn, pblp);
        }

        if (catalogEntries.isEmpty()) {
            TextView empty = new TextView(this);
            empty.setText("Belum ada mod di katalog online maupun lokal.\nCek koneksi internet atau isi folder /Documents/frdjs/.");
            empty.setTextColor(Color.parseColor("#94A3B8"));
            empty.setTextSize(13);
            empty.setPadding(dp(8), dp(20), dp(8), dp(20));
            body.addView(empty);
        }

        for (final ScriptEntry e : catalogEntries) {
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setBackground(cardBg(Color.parseColor("#162032"), Color.parseColor("#263449"), 14));
            card.setPadding(dp(14), dp(14), dp(14), dp(14));
            LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-1, -2);
            clp.bottomMargin = dp(12);

            TextView t = new TextView(this);
            t.setText(e.title + (e.version.isEmpty() ? "" : " • v" + e.version));
            t.setTextColor(Color.WHITE);
            t.setTextSize(16);
            t.setTypeface(Typeface.DEFAULT_BOLD);
            card.addView(t);

            TextView sub = new TextView(this);
            sub.setText(e.pkg.isEmpty() ? e.fileName : e.pkg);
            sub.setTextColor(Color.parseColor("#94A3B8"));
            sub.setTextSize(12);
            sub.setPadding(0, dp(3), 0, dp(8));
            card.addView(sub);

            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            boolean downloaded = resolveScriptFile(e) != null;
            TextView b1 = badge(downloaded ? "Terunduh" : "Belum diunduh",
                    downloaded ? Color.parseColor("#064E3B") : Color.parseColor("#451A1A"),
                    downloaded ? Color.parseColor("#6EE7B7") : Color.parseColor("#FCA5A5"));
            row.addView(b1);

            boolean inVm = !e.pkg.isEmpty() && isPkgInstalledInVm(e.pkg);
            boolean onHost = !e.pkg.isEmpty() && isPkgInstalledOnHost(e.pkg);
            String vmTxt = inVm ? "Siap di VM" : (onHost ? "Terdeteksi di HP" : "Belum di HP");
            int vmBg = inVm ? Color.parseColor("#1E3A8A") : (onHost ? Color.parseColor("#134E4A") : Color.parseColor("#1E293B"));
            int vmFg = inVm ? Color.parseColor("#93C5FD") : (onHost ? Color.parseColor("#5EEAD4") : Color.parseColor("#94A3B8"));
            TextView b2 = badge(vmTxt, vmBg, vmFg);
            LinearLayout.LayoutParams b2lp = new LinearLayout.LayoutParams(-2, -2);
            b2lp.leftMargin = dp(8);
            row.addView(b2, b2lp);
            card.addView(row);

            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { showDetail(e); }
            });
            body.addView(card, clp);
        }

        sv.addView(body);
        rootContainer.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1f));
    }

    private boolean isPkgInstalledInVm(String pkg) {
        try {
            return BlackBoxCore.get().isInstalled(pkg, 0);
        } catch (Throwable t) {
            return false;
        }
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

    private boolean ensureMicroGInstalledSync() {
        if (isPkgInstalledInVm("com.google.android.gms") && isPkgInstalledInVm("com.android.vending")) {
            return true;
        }
        boolean anyInstalled = false;
        String[][] apks = new String[][] {
                { "GsfProxy.apk", "https://github.com/microg/GsfProxy/releases/download/v0.1.0/GsfProxy.apk" },
                { "GmsCore.apk", "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.google.android.gms-252432036.apk" },
                { "FakeStore.apk", "https://github.com/microg/GmsCore/releases/download/v0.3.18.252432/com.android.vending-84022636.apk" }
        };
        File cacheDir = new File(getFilesDir(), "microg");
        if (!cacheDir.exists()) cacheDir.mkdirs();
        for (int i = 0; i < apks.length; i++) {
            String name = apks[i][0];
            String url = apks[i][1];
            String stepLabel = "(" + (i + 1) + "/" + apks.length + ")";
            File out = new File(cacheDir, name);
            if (!out.exists() || out.length() == 0) {
                boolean copiedFromAsset = false;
                try (InputStream is = getAssets().open("microg/" + name);
                     FileOutputStream fos = new FileOutputStream(out, false)) {
                    byte[] buf = new byte[16384];
                    int n;
                    while ((n = is.read(buf)) > 0) fos.write(buf, 0, n);
                    fos.flush();
                    copiedFromAsset = true;
                } catch (Throwable ignored) {
                }
                if (!copiedFromAsset) {
                    showProgress("Menyiapkan Google Services (microG)", "Mengunduh " + name + " " + stepLabel + "...", 0, "Menghubungkan ke server...");
                    downloadBinaryTo(url, out, "Menyiapkan Google Services (microG)", "Mengunduh " + name + " " + stepLabel + "...");
                }
            }
            if (out.exists() && out.length() > 0) {
                showProgress("Menyiapkan Google Services (microG)", "Menginstall " + name + " ke VM " + stepLabel + "...", -1, "Memasang komponen ke ruang virtual...");
                try {
                    InstallResult res = BlackBoxCore.get().installPackageAsUser(out, 0);
                    if (res != null && res.success) anyInstalled = true;
                } catch (Throwable ignored) {
                }
            }
        }
        if (!isPkgInstalledInVm("com.google.android.gms")) {
            showProgress("Menyiapkan Google Services (microG)", "Mengaktifkan GMS bawaan VM...", -1, "Sinkronisasi layanan Google...");
            try {
                InstallResult gmsRes = BlackBoxCore.get().installGms(0);
                if (gmsRes != null && gmsRes.success) anyInstalled = true;
            } catch (Throwable ignored) {
            }
        }
        return isPkgInstalledInVm("com.google.android.gms") || anyInstalled;
    }

    private void ensureInstalledAndLaunch(final String pkg, final Button btn, final String originalText, final boolean withMod) {
        if (pkg == null || pkg.isEmpty()) {
            showToast("Package game tidak ditemukan di script", Toast.LENGTH_SHORT);
            return;
        }
        final boolean gameReady = isPkgInstalledInVm(pkg);
        final boolean gmsReady = isPkgInstalledInVm("com.google.android.gms");
        if (gameReady && gmsReady) {
            if (withMod) ensureOverlayStarted();
            else stopOverlayService();
            BlackBoxCore.get().launchApk(pkg, 0);
            return;
        }
        if (!gameReady && !isPkgInstalledOnHost(pkg)) {
            showToast("Game " + pkg + " belum terpasang di HP kamu", Toast.LENGTH_LONG);
            return;
        }
        btn.setEnabled(false);
        btn.setText("Menyiapkan VM...");
        showProgress("Menyiapkan Game di VM", "Memeriksa layanan & paket game...", -1, pkg);
        new Thread(new Runnable() {
            @Override
            public void run() {
                if (!gmsReady) {
                    ensureMicroGInstalledSync();
                }
                InstallResult res = null;
                String err = null;
                boolean installed = isPkgInstalledInVm(pkg);
                if (!installed) {
                    showProgress("Menyiapkan Game di VM", "Menginstall " + pkg + " ke VM otomatis...", -1, "Menyalin APK dari HP ke ruang virtual...");
                    try {
                        res = BlackBoxCore.get().installPackageAsUser(pkg, 0);
                        installed = (res != null && res.success);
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
                            BlackBoxCore.get().launchApk(pkg, 0);
                        } else {
                            String msg = finalErr != null ? finalErr : (finalRes != null ? finalRes.msg : "Unknown error");
                            showToast("Gagal auto-install VM: " + msg, Toast.LENGTH_LONG);
                        }
                    }
                });
            }
        }).start();
    }

    private void downloadMod(final ScriptEntry e, final Runnable onDone) {
        if (e.downloadUrl == null || e.downloadUrl.isEmpty()) {
            showToast("URL unduhan tidak tersedia (mode lokal)", Toast.LENGTH_SHORT);
            return;
        }
        showProgress("Mengunduh Mod", "Mengunduh script " + e.fileName + "...", 0, "Menghubungkan...");
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    File dst = getModCacheFile(e.fileName);
                    boolean ok = downloadBinaryTo(e.downloadUrl, dst, "Mengunduh Mod", "Mengunduh " + e.fileName + "...");
                    if (!ok) {
                        String content = httpGet(e.downloadUrl);
                        try (FileOutputStream fos = new FileOutputStream(dst, false)) {
                            fos.write(content.getBytes(StandardCharsets.UTF_8));
                            fos.flush();
                        }
                    }
                    if (!e.pkg.isEmpty() && isPkgInstalledOnHost(e.pkg)) {
                        if (!isPkgInstalledInVm("com.google.android.gms")) {
                            ensureMicroGInstalledSync();
                        }
                        if (!isPkgInstalledInVm(e.pkg)) {
                            showProgress("Auto-Install VM", "Memasukkan " + e.title + " ke VM...", -1, "Otomatis menambahkan game dari HP ke VM...");
                            try {
                                BlackBoxCore.get().installPackageAsUser(e.pkg, 0);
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

        LinearLayout badges = new LinearLayout(this);
        badges.setGravity(Gravity.CENTER);
        badges.addView(badge("arm64-v8a (64-bit)", Color.parseColor("#451A1A"), Color.parseColor("#FCA5A5")));
        TextView st = badge(isDownloaded ? "Terunduh" : "Tidak diunduh",
                isDownloaded ? Color.parseColor("#064E3B") : Color.parseColor("#334155"),
                isDownloaded ? Color.parseColor("#6EE7B7") : Color.parseColor("#CBD5E1"));
        LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(-2, -2);
        stlp.leftMargin = dp(8);
        badges.addView(st, stlp);
        infoCard.addView(badges);

        LinearLayout cacheRow = new LinearLayout(this);
        cacheRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams crlp = new LinearLayout.LayoutParams(-1, -2);
        crlp.topMargin = dp(12);

        Button forceDlBtn = new Button(this);
        forceDlBtn.setText(isDownloaded ? "Paksa Unduh Ulang" : "Unduh Mod");
        forceDlBtn.setTextColor(Color.WHITE);
        forceDlBtn.setTextSize(12);
        forceDlBtn.setBackground(cardBg(Color.parseColor("#0284C7"), 0, 10));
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
        final String modBtnText = isDownloaded ? "Dengan Mod (Frida)" : "Unduh & Jalankan dengan Mod";
        modBtn.setText(modBtnText);
        modBtn.setTextColor(Color.WHITE);
        modBtn.setTextSize(14);
        modBtn.setTypeface(Typeface.DEFAULT_BOLD);
        modBtn.setBackground(cardBg(Color.parseColor("#0F766E"), 0, 12));
        LinearLayout.LayoutParams mlp = new LinearLayout.LayoutParams(-1, dp(46));
        mlp.bottomMargin = dp(8);
        modBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (scriptFile == null) {
                    downloadMod(e, new Runnable() {
                        @Override public void run() { showDetail(e); }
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
