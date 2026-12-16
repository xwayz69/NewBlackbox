#include <android/log.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <stdint.h>
#include <string.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

namespace {
bool g_Initialized = false;
int g_Width = 0;
int g_Height = 0;
bool g_ShowMenu = true;
} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeInit(JNIEnv*, jclass, jint width, jint height) {
    g_Width = width;
    g_Height = height;
    if (g_Initialized) return;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2((float)width, (float)height);

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 10.0f;
    style.FrameRounding = 6.0f;
    style.ScrollbarSize = 18.0f;
    style.ScaleAllSizes(1.6f);

    ImGui_ImplOpenGL3_Init("#version 300 es");
    g_Initialized = true;
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeResize(JNIEnv*, jclass, jint width, jint height) {
    g_Width = width;
    g_Height = height;
    if (g_Initialized) {
        ImGui::GetIO().DisplaySize = ImVec2((float)width, (float)height);
    }
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    if (!g_Initialized) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(x, y);
    if (action == 0) { // ACTION_DOWN
        io.AddMouseButtonEvent(0, true);
    } else if (action == 1 || action == 3) { // ACTION_UP / ACTION_CANCEL
        io.AddMouseButtonEvent(0, false);
    }
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeRender(JNIEnv*, jclass) {
    if (!g_Initialized) return;

    glViewport(0, 0, g_Width, g_Height);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    if (g_ShowMenu) {
        ImGui::SetNextWindowSize(ImVec2(520.0f, 380.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(80.0f, 120.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("BlackBox ImGui Native Overlay", &g_ShowMenu)) {
            ImGui::Text("Status: ImGui OpenGL ES 3.0 Active");
            ImGui::Separator();
            static bool espEnabled = false;
            static float fovRadius = 120.0f;
            ImGui::Checkbox("Enable Native ESP", &espEnabled);
            ImGui::SliderFloat("FOV Radius", &fovRadius, 30.0f, 400.0f);
            if (ImGui::Button("Hide Menu")) {
                g_ShowMenu = false;
            }
        }
        ImGui::End();
    }

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeShutdown(JNIEnv*, jclass) {
    if (!g_Initialized) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    g_Initialized = false;
}

} // extern "C"
