package top.niunaijun.blackbox.fake.service;

import android.content.Intent;
import android.content.IntentSender;
import android.content.pm.PackageInstaller;
import android.os.Binder;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.widget.Toast;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

import top.niunaijun.blackbox.BlackBoxCore;
import top.niunaijun.blackbox.app.BActivityThread;
import top.niunaijun.blackbox.entity.pm.InstallResult;
import top.niunaijun.blackbox.utils.FileUtils;
import top.niunaijun.blackbox.utils.Slog;
import top.niunaijun.blackbox.utils.compat.ParceledListSliceCompat;

public class BVirtualPackageInstaller {
    private static final String TAG = "BVirtualPkgInstaller";
    private static final BVirtualPackageInstaller sInstance = new BVirtualPackageInstaller();

    private final AtomicInteger mNextSessionId = new AtomicInteger(1000);
    private final Map<Integer, SessionRecord> mSessions = new ConcurrentHashMap<>();
    private final List<Object> mCallbacks = new CopyOnWriteArrayList<>();
    private volatile Object mCachedProxy;

    public static BVirtualPackageInstaller get() {
        return sInstance;
    }

    private static class SessionRecord {
        final int sessionId;
        final File dir;
        String appPackageName;
        String installerPackageName;
        int userId;
        float progress = 0f;

        SessionRecord(int sessionId, File dir, String appPackageName, String installerPackageName, int userId) {
            this.sessionId = sessionId;
            this.dir = dir;
            this.appPackageName = appPackageName;
            this.installerPackageName = installerPackageName;
            this.userId = userId;
        }
    }

    public Object getProxy(final Object realWho, final Method getPkgInstallerMethod, final Object[] getArgs) {
        if (mCachedProxy != null) {
            return mCachedProxy;
        }
        try {
            Class<?> iPkgInstallerCls = Class.forName("android.content.pm.IPackageInstaller");
            Object proxy = Proxy.newProxyInstance(
                    iPkgInstallerCls.getClassLoader(),
                    new Class<?>[]{iPkgInstallerCls},
                    new InvocationHandler() {
                        @Override
                        public Object invoke(Object proxyObj, Method method, Object[] args) throws Throwable {
                            return handleInstallerCall(null, method, args);
                        }
                    }
            );
            mCachedProxy = proxy;
            return proxy;
        } catch (Throwable t) {
            Slog.w(TAG, "Failed to create IPackageInstaller proxy: " + t.getMessage());
            return safeInvoke(realWho, getPkgInstallerMethod, getArgs);
        }
    }

    private Object safeInvoke(Object target, Method m, Object[] args) {
        if (target == null || m == null) return null;
        try {
            return m.invoke(target, args);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private Object handleInstallerCall(Object realInstaller, Method method, Object[] args) throws Throwable {
        String name = method.getName();
        if ("asBinder".equals(name)) {
            return new Binder();
        }
        if ("createSession".equals(name)) {
            PackageInstaller.SessionParams params = (args != null && args.length > 0 && args[0] instanceof PackageInstaller.SessionParams)
                    ? (PackageInstaller.SessionParams) args[0] : null;
            String installerPkg = (args != null && args.length > 1 && args[1] instanceof String)
                    ? (String) args[1] : "com.android.vending";
            int userId = BActivityThread.getUserId();
            int sessionId = mNextSessionId.getAndIncrement();
            File dir = new File(BlackBoxCore.getContext().getCacheDir(), "binstaller/" + sessionId);
            if (!dir.exists()) dir.mkdirs();
            String appPkg = extractAppPackageName(params);
            mSessions.put(sessionId, new SessionRecord(sessionId, dir, appPkg, installerPkg, userId));
            notifyCreated(sessionId);
            return sessionId;
        }
        if ("openSession".equals(name) && args != null && args.length > 0 && args[0] instanceof Integer) {
            int sessionId = (Integer) args[0];
            SessionRecord rec = mSessions.get(sessionId);
            if (rec != null) {
                return createSessionProxy(rec);
            }
        }
        if ("getSessionInfo".equals(name) && args != null && args.length > 0 && args[0] instanceof Integer) {
            SessionRecord rec = mSessions.get((Integer) args[0]);
            if (rec != null) {
                return buildSessionInfo(rec);
            }
            return null;
        }
        if ("getMySessions".equals(name) || "getAllSessions".equals(name)) {
            List<PackageInstaller.SessionInfo> list = new ArrayList<>();
            for (SessionRecord rec : mSessions.values()) {
                PackageInstaller.SessionInfo info = buildSessionInfo(rec);
                if (info != null) list.add(info);
            }
            return ParceledListSliceCompat.create(list);
        }
        if ("abandonSession".equals(name) && args != null && args.length > 0 && args[0] instanceof Integer) {
            int sessionId = (Integer) args[0];
            SessionRecord rec = mSessions.remove(sessionId);
            if (rec != null) {
                FileUtils.deleteDir(rec.dir);
                notifyFinished(sessionId, false);
            }
            return null;
        }
        if ("registerCallback".equals(name) && args != null && args.length > 0 && args[0] != null) {
            mCallbacks.add(args[0]);
            return null;
        }
        if ("unregisterCallback".equals(name) && args != null && args.length > 0 && args[0] != null) {
            mCallbacks.remove(args[0]);
            return null;
        }
        if ("uninstall".equals(name) && args != null && args.length > 0) {
            String pkg = extractPackageNameFromUninstall(args[0]);
            if (pkg != null) {
                BlackBoxCore.get().uninstallPackageAsUser(pkg, BActivityThread.getUserId());
            }
            return null;
        }
        if ("updateSessionAppIcon".equals(name) || "updateSessionAppLabel".equals(name) || "setPermissionsResult".equals(name)) {
            return null;
        }
        if (realInstaller != null) {
            return method.invoke(realInstaller, args);
        }
        return defaultReturnValue(method.getReturnType());
    }

    private Object createSessionProxy(final SessionRecord rec) throws Exception {
        Class<?> sessionCls = Class.forName("android.content.pm.IPackageInstallerSession");
        return Proxy.newProxyInstance(
                sessionCls.getClassLoader(),
                new Class<?>[]{sessionCls},
                new InvocationHandler() {
                    @Override
                    public Object invoke(Object proxy, Method method, Object[] args) throws Throwable {
                        String name = method.getName();
                        if ("asBinder".equals(name)) {
                            return new Binder();
                        }
                        if ("setClientProgress".equals(name) && args != null && args.length > 0 && args[0] instanceof Float) {
                            rec.progress = (Float) args[0];
                            notifyProgress(rec.sessionId, rec.progress);
                            return null;
                        }
                        if ("addClientProgress".equals(name) && args != null && args.length > 0 && args[0] instanceof Float) {
                            rec.progress = Math.min(1f, rec.progress + (Float) args[0]);
                            notifyProgress(rec.sessionId, rec.progress);
                            return null;
                        }
                        if ("openWrite".equals(name) && args != null && args.length > 0 && args[0] instanceof String) {
                            String rawName = ((String) args[0]).replace('/', '_').replace('\\', '_');
                            if (!rawName.endsWith(".apk")) rawName = rawName + ".apk";
                            File outFile = new File(rec.dir, rawName);
                            if (outFile.getParentFile() != null && !outFile.getParentFile().exists()) {
                                outFile.getParentFile().mkdirs();
                            }
                            return ParcelFileDescriptor.open(outFile,
                                    ParcelFileDescriptor.MODE_CREATE | ParcelFileDescriptor.MODE_READ_WRITE | ParcelFileDescriptor.MODE_TRUNCATE);
                        }
                        if ("openRead".equals(name) && args != null && args.length > 0 && args[0] instanceof String) {
                            String rawName = ((String) args[0]).replace('/', '_').replace('\\', '_');
                            if (!rawName.endsWith(".apk")) rawName = rawName + ".apk";
                            File f = new File(rec.dir, rawName);
                            return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
                        }
                        if ("getNames".equals(name)) {
                            String[] names = rec.dir.list();
                            return names != null ? names : new String[0];
                        }
                        if ("removeSplit".equals(name) && args != null && args.length > 0 && args[0] instanceof String) {
                            File f = new File(rec.dir, ((String) args[0]).replace('/', '_'));
                            if (f.exists()) f.delete();
                            return null;
                        }
                        if ("commit".equals(name)) {
                            IntentSender statusReceiver = (args != null && args.length > 0 && args[0] instanceof IntentSender)
                                    ? (IntentSender) args[0] : null;
                            commitSessionAsync(rec, statusReceiver);
                            return null;
                        }
                        if ("abandon".equals(name)) {
                            mSessions.remove(rec.sessionId);
                            FileUtils.deleteDir(rec.dir);
                            notifyFinished(rec.sessionId, false);
                            return null;
                        }
                        if ("close".equals(name) || "fsync".equals(name) || "transfer".equals(name)) {
                            return null;
                        }
                        return defaultReturnValue(method.getReturnType());
                    }
                }
        );
    }

    private void showToast(final String msg) {
        try {
            new Handler(Looper.getMainLooper()).post(new Runnable() {
                @Override public void run() {
                    try {
                        Toast.makeText(BlackBoxCore.getContext(), msg, Toast.LENGTH_SHORT).show();
                    } catch (Throwable ignored) {}
                }
            });
        } catch (Throwable ignored) {}
    }

    private void commitSessionAsync(final SessionRecord rec, final IntentSender statusReceiver) {
        showToast("Menginstall ke BlackBox...");
        new Thread(new Runnable() {
            @Override
            public void run() {
                boolean ok = false;
                String installedPkg = rec.appPackageName;
                String errorMsg = null;
                try {
                    File[] files = rec.dir.listFiles();
                    List<File> apks = new ArrayList<>();
                    File baseApk = null;
                    if (files != null) {
                        for (File f : files) {
                            if (f.isFile() && f.getName().endsWith(".apk") && f.length() > 0) {
                                apks.add(f);
                                if ("base.apk".equals(f.getName())) {
                                    baseApk = f;
                                }
                            }
                        }
                    }
                    File targetApk = null;
                    if (apks.size() == 1) {
                        targetApk = apks.get(0);
                    } else if (apks.size() > 1) {
                        if (baseApk == null) {
                            baseApk = apks.get(0);
                            long maxLen = baseApk.length();
                            for (File f : apks) {
                                if (f.length() > maxLen) {
                                    maxLen = f.length();
                                    baseApk = f;
                                }
                            }
                        }
                        File merged = new File(rec.dir, "merged_install.apk");
                        mergeSplitApks(baseApk, apks, merged);
                        targetApk = merged;
                    }

                    if (targetApk != null && targetApk.exists()) {
                        InstallResult res = BlackBoxCore.get().installPackageAsUser(targetApk, rec.userId);
                        ok = res != null && res.success;
                        if (res != null && res.packageName != null) {
                            installedPkg = res.packageName;
                        }
                        if (res != null && res.msg != null) {
                            errorMsg = res.msg;
                        }
                    } else {
                        errorMsg = "No APK files written to session";
                    }
                } catch (Throwable t) {
                    Slog.w(TAG, "commitSessionAsync error: " + t.getMessage());
                    errorMsg = t.getMessage();
                } finally {
                    mSessions.remove(rec.sessionId);
                    FileUtils.deleteDir(rec.dir);
                }

                notifyFinished(rec.sessionId, ok);
                showToast(ok ? ("Terpasang di BlackBox: " + (installedPkg != null ? installedPkg : "OK"))
                             : ("Gagal install ke BlackBox" + (errorMsg != null ? ": " + errorMsg : "")));
                if (statusReceiver != null) {
                    try {
                        Intent intent = new Intent();
                        intent.putExtra(PackageInstaller.EXTRA_SESSION_ID, rec.sessionId);
                        intent.putExtra(PackageInstaller.EXTRA_STATUS, ok ? PackageInstaller.STATUS_SUCCESS : PackageInstaller.STATUS_FAILURE);
                        if (installedPkg != null) {
                            intent.putExtra(PackageInstaller.EXTRA_PACKAGE_NAME, installedPkg);
                        }
                        if (errorMsg != null) {
                            intent.putExtra(PackageInstaller.EXTRA_STATUS_MESSAGE, errorMsg);
                        }
                        statusReceiver.sendIntent(BlackBoxCore.getContext(), 0, intent, null, null);
                    } catch (Throwable ignored) {}
                }
            }
        }).start();
    }

    private static void mergeSplitApks(File baseApk, List<File> allApks, File outMerged) throws Exception {
        Set<String> seenEntries = new HashSet<>();
        byte[] buf = new byte[32768];
        try (ZipOutputStream zos = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(outMerged)))) {
            copyApkEntries(baseApk, zos, seenEntries, buf, true);
            for (File split : allApks) {
                if (split.equals(baseApk)) continue;
                copyApkEntries(split, zos, seenEntries, buf, false);
            }
            zos.flush();
        }
    }

    private static void copyApkEntries(File srcApk, ZipOutputStream zos, Set<String> seen, byte[] buf, boolean isBase) throws Exception {
        try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(new FileInputStream(srcApk)))) {
            ZipEntry entry;
            while ((entry = zis.getNextEntry()) != null) {
                if (entry.isDirectory()) continue;
                String name = entry.getName();
                if (!isBase) {
                    if ("AndroidManifest.xml".equals(name) || "resources.arsc".equals(name) || name.startsWith("META-INF/")) {
                        continue;
                    }
                } else {
                    if (name.startsWith("META-INF/")) continue;
                }
                if (!seen.add(name)) continue;
                ZipEntry outEntry = new ZipEntry(name);
                zos.putNextEntry(outEntry);
                int n;
                while ((n = zis.read(buf)) > 0) {
                    zos.write(buf, 0, n);
                }
                zos.closeEntry();
            }
        }
    }

    private PackageInstaller.SessionInfo buildSessionInfo(SessionRecord rec) {
        try {
            java.lang.reflect.Constructor<PackageInstaller.SessionInfo> ctor =
                    PackageInstaller.SessionInfo.class.getDeclaredConstructor();
            ctor.setAccessible(true);
            PackageInstaller.SessionInfo info = ctor.newInstance();
            setField(info, "sessionId", rec.sessionId);
            setField(info, "appPackageName", rec.appPackageName);
            setField(info, "installerPackageName", rec.installerPackageName);
            setField(info, "progress", rec.progress);
            setField(info, "active", true);
            return info;
        } catch (Throwable t) {
            return null;
        }
    }

    private static String extractAppPackageName(PackageInstaller.SessionParams params) {
        if (params == null) return null;
        try {
            java.lang.reflect.Field f = PackageInstaller.SessionParams.class.getDeclaredField("appPackageName");
            f.setAccessible(true);
            Object v = f.get(params);
            return v instanceof String ? (String) v : null;
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static String extractPackageNameFromUninstall(Object arg) {
        if (arg instanceof String) return (String) arg;
        try {
            Method m = arg.getClass().getMethod("getPackageName");
            Object r = m.invoke(arg);
            if (r instanceof String) return (String) r;
        } catch (Throwable ignored) {}
        return null;
    }

    private static void setField(Object target, String name, Object value) {
        try {
            java.lang.reflect.Field f = target.getClass().getDeclaredField(name);
            f.setAccessible(true);
            f.set(target, value);
        } catch (Throwable ignored) {}
    }

    private void notifyCreated(int sessionId) {
        for (Object cb : mCallbacks) {
            try {
                cb.getClass().getMethod("onCreated", int.class).invoke(cb, sessionId);
            } catch (Throwable ignored) {}
        }
    }

    private void notifyProgress(int sessionId, float progress) {
        for (Object cb : mCallbacks) {
            try {
                cb.getClass().getMethod("onProgressChanged", int.class, float.class).invoke(cb, sessionId, progress);
            } catch (Throwable ignored) {}
        }
    }

    private void notifyFinished(int sessionId, boolean success) {
        for (Object cb : mCallbacks) {
            try {
                cb.getClass().getMethod("onFinished", int.class, boolean.class).invoke(cb, sessionId, success);
            } catch (Throwable ignored) {}
        }
    }

    private static Object defaultReturnValue(Class<?> ret) {
        if (ret == boolean.class) return false;
        if (ret == int.class) return 0;
        if (ret == long.class) return 0L;
        if (ret == float.class) return 0f;
        if (ret == double.class) return 0d;
        return null;
    }
}
