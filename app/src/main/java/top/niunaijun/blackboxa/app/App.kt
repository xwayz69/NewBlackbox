package top.niunaijun.blackboxa.app

import android.annotation.SuppressLint
import android.app.Activity
import android.app.Application
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.util.Log
import com.frida.loader.FridaLoaderHook
import com.frida.loader.NonRootOverlayService
import top.niunaijun.blackbox.BlackBoxCore
import top.niunaijun.blackbox.app.configuration.AppLifecycleCallback

class App : Application() {

    companion object {

        @SuppressLint("StaticFieldLeak")
        @Volatile
        private lateinit var mContext: Context

        @JvmStatic
        fun getContext(): Context {
            return mContext
        }
    }

    override fun attachBaseContext(base: Context?) {
        try {
            super.attachBaseContext(base)

            try {
                BlackBoxCore.get().closeCodeInit()
            } catch (e: Exception) {
                Log.e("App", "Error in closeCodeInit: ${e.message}")
            }

            try {
                BlackBoxCore.get().onBeforeMainApplicationAttach(this, base)
            } catch (e: Exception) {
                Log.e("App", "Error in onBeforeMainApplicationAttach: ${e.message}")
            }

            mContext = base!!

            try {
                AppManager.doAttachBaseContext(base)
            } catch (e: Exception) {
                Log.e("App", "Error in doAttachBaseContext: ${e.message}")
            }

            try {
                BlackBoxCore.get().onAfterMainApplicationAttach(this, base)
            } catch (e: Exception) {
                Log.e("App", "Error in onAfterMainApplicationAttach: ${e.message}")
            }
        } catch (e: Exception) {
            Log.e("App", "Critical error in attachBaseContext: ${e.message}")
            if (base != null) {
                mContext = base
            }
        }
    }

    override fun onCreate() {
        try {
            super.onCreate()
            AppManager.doOnCreate(mContext)
            initFridaNonRootLoader()
        } catch (e: Exception) {
            Log.e("App", "Error in onCreate: ${e.message}")
        }
    }

    private fun initFridaNonRootLoader() {
        try {
            BlackBoxCore.get().addAppLifecycleCallback(object : AppLifecycleCallback() {
                private var targetPackage: String? = null
                private var gadgetScheduled = false

                override fun beforeCreateApplication(
                    packageName: String?,
                    processName: String?,
                    context: Context?,
                    userId: Int
                ) {
                    if (packageName != null && (processName == packageName || (processName != null && !processName.contains(":")))) {
                        targetPackage = packageName
                    }
                }

                override fun onActivityResumed(activity: Activity) {
                    val pkg = targetPackage
                    if (!gadgetScheduled && pkg != null && !BlackBoxCore.get().isMainProcess) {
                        gadgetScheduled = true
                        Log.d("FridaLoader", "Scheduling Frida Gadget for $pkg on first resume")
                        Handler(Looper.getMainLooper()).postDelayed({
                            Log.d("FridaLoader", "Loading Frida Gadget for $pkg")
                            FridaLoaderHook.loadFridaGadget(pkg)
                        }, 2500L)
                    }
                }
            })

            if (BlackBoxCore.get().isMainProcess) {
                val canOverlay = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                    Settings.canDrawOverlays(this)
                } else {
                    true
                }
                if (canOverlay) {
                    val intent = Intent(this, NonRootOverlayService::class.java)
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                        startForegroundService(intent)
                    } else {
                        startService(intent)
                    }
                } else {
                    Log.w("FridaLoader", "Overlay permission not granted yet; grant SYSTEM_ALERT_WINDOW to show floating menu.")
                }
            }
        } catch (e: Exception) {
            Log.e("FridaLoader", "Error in initFridaNonRootLoader: ${e.message}")
        }
    }
}
