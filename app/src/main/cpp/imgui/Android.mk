LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := frida_imgui
LOCAL_C_INCLUDES := \
    $(LOCAL_PATH)/../third_party/imgui \
    $(LOCAL_PATH)/../third_party/imgui/backends
LOCAL_CFLAGS := -DIMGUI_IMPL_OPENGL_ES3
LOCAL_CPPFLAGS := -std=c++17 -O2 -fvisibility=hidden -fvisibility-inlines-hidden
LOCAL_SRC_FILES := \
    frida_imgui.cpp \
    ../third_party/imgui/imgui.cpp \
    ../third_party/imgui/imgui_draw.cpp \
    ../third_party/imgui/imgui_tables.cpp \
    ../third_party/imgui/imgui_widgets.cpp \
    ../third_party/imgui/backends/imgui_impl_opengl3.cpp
LOCAL_LDLIBS := -llog -lGLESv3
LOCAL_LDFLAGS += -Wl,--strip-all
include $(BUILD_SHARED_LIBRARY)
