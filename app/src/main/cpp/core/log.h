#pragma once

#include <android/log.h>
#include <stdio.h>

#define LOG_TAG "NativeMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

inline void WriteDebugLog(const char* msg) {
    FILE* fp = fopen("/data/user/0/top.niunaijun.blackbox/files/native_debug.log", "a");
    if (fp) {
        fprintf(fp, "%s\n", msg);
        fclose(fp);
    }
    LOGI("%s", msg);
}
