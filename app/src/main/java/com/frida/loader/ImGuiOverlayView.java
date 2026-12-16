package com.frida.loader;

import android.content.Context;
import android.graphics.PixelFormat;
import android.opengl.GLSurfaceView;
import android.os.Handler;
import android.os.Looper;
import android.view.MotionEvent;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public class ImGuiOverlayView extends GLSurfaceView {

    public interface EventListener {
        void onToggle(String id, boolean value);
        void onSlider(String id, float value);
        void onAction(String action);
    }

    private static boolean libLoaded = false;

    static {
        try {
            System.loadLibrary("frida_imgui");
            libLoaded = true;
        } catch (Throwable ignored) {
            libLoaded = false;
        }
    }

    public static boolean isNativeReady() {
        return libLoaded;
    }

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final float density;
    private EventListener listener;

    private String pendingStatus = "Bridge: Menunggu script JS...";
    private boolean pendingConnected = false;
    private String pendingItems = "";
    private String pendingLoots = "";

    public ImGuiOverlayView(Context context) {
        super(context);
        this.density = context.getResources().getDisplayMetrics().density;

        setEGLContextClientVersion(3);
        setEGLConfigChooser(8, 8, 8, 8, 16, 0);
        setPreserveEGLContextOnPause(true);
        setZOrderOnTop(true);
        getHolder().setFormat(PixelFormat.TRANSLUCENT);

        setRenderer(new ImGuiRenderer());
        setRenderMode(RENDERMODE_CONTINUOUSLY);
    }

    public void setEventListener(EventListener l) {
        this.listener = l;
    }

    public void updateMenuData(final String status, final boolean connected, final String serializedItems) {
        this.pendingStatus = status != null ? status : "";
        this.pendingConnected = connected;
        this.pendingItems = serializedItems != null ? serializedItems : "";
        if (!libLoaded) return;
        queueEvent(new Runnable() {
            @Override public void run() {
                nativeSetMenuData(pendingStatus, pendingConnected, pendingItems);
            }
        });
    }

    public void updateLootList(final String serializedLoots) {
        this.pendingLoots = serializedLoots != null ? serializedLoots : "";
        if (!libLoaded) return;
        queueEvent(new Runnable() {
            @Override public void run() {
                nativeSetLootList(pendingLoots);
            }
        });
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!libLoaded) return false;
        final int action = event.getActionMasked();
        final float x = event.getX();
        final float y = event.getY();
        queueEvent(new Runnable() {
            @Override public void run() {
                nativeOnTouch(action, x, y);
            }
        });
        return true;
    }

    public void releaseImGui() {
        if (!libLoaded) return;
        queueEvent(new Runnable() {
            @Override public void run() {
                nativeShutdown();
            }
        });
    }

    private class ImGuiRenderer implements Renderer {
        @Override
        public void onSurfaceCreated(GL10 gl, EGLConfig config) {
            if (!libLoaded) return;
            nativeInit(density);
            nativeSetMenuData(pendingStatus, pendingConnected, pendingItems);
            nativeSetLootList(pendingLoots);
        }

        @Override
        public void onSurfaceChanged(GL10 gl, int width, int height) {
            if (!libLoaded) return;
            nativeResize(width, height);
        }

        @Override
        public void onDrawFrame(GL10 gl) {
            if (!libLoaded) return;
            final String events = nativeRender();
            if (events == null || events.isEmpty() || listener == null) return;
            mainHandler.post(new Runnable() {
                @Override public void run() {
                    if (listener == null) return;
                    String[] lines = events.split("\n");
                    for (String line : lines) {
                        if (line.isEmpty()) continue;
                        String[] parts = line.split("\\|", 3);
                        if (parts.length < 3) continue;
                        String kind = parts[0];
                        String id = parts[1];
                        String val = parts[2];
                        if ("toggle".equals(kind)) {
                            listener.onToggle(id, "1".equals(val));
                        } else if ("slider".equals(kind)) {
                            try {
                                listener.onSlider(id, Float.parseFloat(val));
                            } catch (NumberFormatException ignored) {
                            }
                        } else if ("action".equals(kind)) {
                            listener.onAction(val != null && !val.isEmpty() && !"0".equals(val) ? (id + ":" + val) : id);
                        }
                    }
                }
            });
        }
    }

    private static native void nativeInit(float density);
    private static native void nativeResize(int width, int height);
    private static native void nativeOnTouch(int action, float x, float y);
    private static native void nativeSetMenuData(String status, boolean connected, String serializedItems);
    private static native void nativeSetLootList(String serializedLoots);
    private static native String nativeRender();
    private static native void nativeShutdown();
}
