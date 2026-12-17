LOCAL_PATH := $(call my-dir)

# ==============================================================================
# Shared Core Static Library (core + And64InlineHook)
# ==============================================================================
include $(CLEAR_VARS)
LOCAL_MODULE := native_core
LOCAL_C_INCLUDES := \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/third_party/And64InlineHook
LOCAL_CPPFLAGS := -std=c++17 -O2 -fvisibility=hidden -fvisibility-inlines-hidden
LOCAL_SRC_FILES := \
    core/bridge.cpp \
    core/config.cpp \
    core/hook_engine.cpp \
    core/il2cpp.cpp \
    core/memory.cpp \
    core/mod_runtime.cpp
ifeq ($(TARGET_ARCH_ABI),arm64-v8a)
    LOCAL_SRC_FILES += third_party/And64InlineHook/And64InlineHook.cpp
endif
include $(BUILD_STATIC_LIBRARY)

# ==============================================================================
# Helper macro to define each game's native .so cleanly
# ==============================================================================
define BUILD_GAME_MOD
include $(CLEAR_VARS)
LOCAL_MODULE := $(1)
LOCAL_C_INCLUDES := $(LOCAL_PATH)
LOCAL_CPPFLAGS := -std=c++17 -O2 -fvisibility=hidden -fvisibility-inlines-hidden
LOCAL_SRC_FILES := \
    core/native_entry.cpp \
    $(2)
LOCAL_STATIC_LIBRARIES := native_core
LOCAL_LDLIBS := -llog
LOCAL_LDFLAGS += -Wl,--strip-all
include $(BUILD_SHARED_LIBRARY)
endef

# Per-game native modules
$(eval $(call BUILD_GAME_MOD,mod_onestate,games/onestate/onestate_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_ffmax,games/ffmax/ffmax_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_lastisle,games/lastisle/lastisle_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_westland,games/westland/westland_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_tenants,games/tenants/tenants_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_luvplace,games/luvplace/luvplace_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_pirates,games/pirates/pirates_mod.cpp))
$(eval $(call BUILD_GAME_MOD,mod_sausage,games/sausage/sausage_mod.cpp))

# Generic fallback native module
$(eval $(call BUILD_GAME_MOD,native_mod,games/generic/generic_mod.cpp))

# ImGui OpenGL ES 3.0 Overlay
include $(LOCAL_PATH)/imgui/Android.mk
