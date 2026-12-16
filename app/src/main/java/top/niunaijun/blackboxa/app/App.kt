package top.niunaijun.blackboxa.app

import android.annotation.SuppressLint
import android.app.Activity
import android.app.Application
import android.content.Context
import android.content.Intent
import android.content.pm.ActivityInfo
import android.os.Build
import android.os.Bundle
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
                    if (packageName != null && (targetPackage == null || processName == packageName || (processName != null && !processName.contains(":")))) {
                        targetPackage = packageName
                    }
                }

                private fun syncActivityOrientation(activity: Activity) {
                    try {
                        if (BlackBoxCore.get().isMainProcess) return
                        if (activity.requestedOrientation == ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED) {
                            val info = activity.packageManager.getActivityInfo(activity.componentName, 0)
                            if (info.screenOrientation != ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED) {
                                activity.requestedOrientation = info.screenOrientation
                            }
                        }
                    } catch (_: Throwable) {
                    }
                }

                private fun scheduleGadget(pkg: String?) {
                    if (gadgetScheduled || pkg.isNullOrEmpty() || BlackBoxCore.get().isMainProcess) return
                    if (pkg == "com.google.android.gms" || pkg == "com.android.vending") return
                    gadgetScheduled = true
                    Log.d("FridaLoader", "Scheduling Frida Gadget for $pkg")
                    Handler(Looper.getMainLooper()).postDelayed({
                        Log.d("FridaLoader", "Loading Frida Gadget for $pkg")
                        FridaLoaderHook.loadFridaGadget(pkg)
                    }, 2500L)
                }

                override fun afterApplicationOnCreate(
                    packageName: String?,
                    processName: String?,
                    application: android.app.Application?,
                    userId: Int
                ) {
                    val pkg = packageName ?: targetPackage
                    if (processName == null || processName == pkg || !processName.contains(":")) {
                        scheduleGadget(pkg)
                    }
                }

                override fun onActivityResumed(activity: Activity) {
                    syncActivityOrientation(activity)
                    val pkg = targetPackage ?: activity.packageName
                    scheduleGadget(pkg)
                }
            })
        } catch (e: Exception) {
            Log.e("FridaLoader", "Error in initFridaNonRootLoader: ${e.message}")
        }
    }
}
