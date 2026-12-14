#include <jni.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <pthread.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

namespace {

struct MenuItem {
    std::string id;
    std::string label;
    std::string type; // "toggle" or "slider"
    bool boolVal = false;
    float floatVal = 0.0f;
    float minVal = 0.0f;
    float maxVal = 100.0f;
    float stepVal = 1.0f;
};

pthread_mutex_t g_Mutex = PTHREAD_MUTEX_INITIALIZER;
bool g_ContextCreated = false;
bool g_RendererInit = false;
int g_Width = 0;
int g_Height = 0;
float g_Scale = 2.5f;
double g_Time = 0.0;

std::string g_StatusText = "Bridge: Menunggu script JS...";
bool g_Connected = false;
std::vector<MenuItem> g_Items;
std::vector<std::string> g_EventQueue;

// Pending touch state
int g_TouchAction = -1;
float g_TouchX = 0.0f;
float g_TouchY = 0.0f;
bool g_TouchDown = false;

double NowSeconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void ApplyModernStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 12.0f;
    style.FrameRounding = 8.0f;
    style.GrabRounding = 8.0f;
    style.ScrollbarRounding = 8.0f;
    style.WindowBorderSize = 1.5f;
    style.FrameBorderSize = 0.0f;
    style.ItemSpacing = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(10.0f, 8.0f);
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.ScrollbarSize = 18.0f;
    style.GrabMinSize = 22.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.08f, 0.13f, 0.94f);
    c[ImGuiCol_Border] = ImVec4(0.86f, 0.15f, 0.15f, 0.75f);
    c[ImGuiCol_TitleBg] = ImVec4(0.27f, 0.04f, 0.04f, 1.00f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.50f, 0.11f, 0.11f, 1.00f);
    c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.16f, 0.24f, 1.00f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.18f, 0.24f, 0.35f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.30f, 0.44f, 1.00f);
    c[ImGuiCol_CheckMark] = ImVec4(0.20f, 0.83f, 0.60f, 1.00f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.94f, 0.27f, 0.27f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.98f, 0.45f, 0.45f, 1.00f);
    c[ImGuiCol_Button] = ImVec4(0.12f, 0.23f, 0.42f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.32f, 0.56f, 1.00f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.09f, 0.18f, 0.34f, 1.00f);
    c[ImGuiCol_Header] = ImVec4(0.50f, 0.11f, 0.11f, 0.80f);
    c[ImGuiCol_Separator] = ImVec4(0.25f, 0.30f, 0.40f, 0.70f);
}

void ShutdownLocked() {
    if (g_RendererInit) {
        ImGui_ImplOpenGL3_Shutdown();
        g_RendererInit = false;
    }
    if (g_ContextCreated) {
        ImGui::DestroyContext();
        g_ContextCreated = false;
    }
}

void RenderMenuLocked() {
    float w = (g_Width > 0) ? (float)g_Width : 720.0f;
    float h = (g_Height > 0) ? (float)g_Height : 900.0f;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar;

    if (ImGui::Begin("FridaImGuiMenu", nullptr, flags)) {
        // Header bar
        ImGui::TextColored(ImVec4(0.98f, 0.45f, 0.45f, 1.0f), "Frida-Injektor");
        ImGui::SameLine();
        ImGui::TextDisabled("• ImGui");

        float closeBtnW = 88.0f * (g_Scale / 2.5f);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - closeBtnW + ImGui::GetCursorPosX());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.11f, 0.11f, 1.0f));
        if (ImGui::Button("Tutup", ImVec2(closeBtnW, 0))) {
            g_EventQueue.push_back("action|close|0");
        }
        ImGui::PopStyleColor();

        ImVec4 statusColor = g_Connected
                ? ImVec4(0.20f, 0.83f, 0.60f, 1.0f)
                : ImVec4(0.98f, 0.75f, 0.14f, 1.0f);
        ImGui::TextColored(statusColor, "%s", g_StatusText.c_str());

        if (ImGui::Button("Buka Katalog Game", ImVec2(-1, 0))) {
            g_EventQueue.push_back("action|catalog|0");
        }

        ImGui::Separator();

        ImGui::BeginChild("ModScrollArea", ImVec2(0, 0), false);
        if (g_Items.empty()) {
            ImGui::Spacing();
            ImGui::TextWrapped("Menunggu script Frida terhubung...\nJalankan game lewat katalog 'Dengan Mod (Frida)' lalu tunggu beberapa detik.");
        } else {
            for (size_t i = 0; i < g_Items.size(); ++i) {
                MenuItem& item = g_Items[i];
                ImGui::PushID((int)i);
                if (item.type == "toggle") {
                    if (ImGui::Checkbox(item.label.c_str(), &item.boolVal)) {
                        g_EventQueue.push_back("toggle|" + item.id + "|" + (item.boolVal ? "1" : "0"));
                    }
                } else if (item.type == "slider") {
                    ImGui::Text("%s", item.label.c_str());
                    const char* fmt = (item.stepVal >= 1.0f) ? "%.0f" : "%.2f";
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::SliderFloat("##sld", &item.floatVal, item.minVal, item.maxVal, fmt)) {
                        if (item.stepVal > 0.0f) {
                            item.floatVal = std::round(item.floatVal / item.stepVal) * item.stepVal;
                            item.floatVal = std::max(item.minVal, std::min(item.maxVal, item.floatVal));
                        }
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "%.4f", item.floatVal);
                        g_EventQueue.push_back("slider|" + item.id + "|" + std::string(buf));
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

std::vector<std::string> Split(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, delim)) {
        out.push_back(tok);
    }
    return out;
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeInit(JNIEnv* env, jclass, jfloat density) {
    pthread_mutex_lock(&g_Mutex);
    ShutdownLocked();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    g_ContextCreated = true;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    g_Scale = std::max(1.8f, std::min(3.5f, (float)density));
    ApplyModernStyle();

    ImFontConfig cfg;
    cfg.SizePixels = 14.0f * g_Scale;
    io.Fonts->AddFontDefault(&cfg);

    ImGui_ImplOpenGL3_Init("#version 300 es");
    g_RendererInit = true;
    g_Time = NowSeconds();
    pthread_mutex_unlock(&g_Mutex);
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeResize(JNIEnv*, jclass, jint width, jint height) {
    pthread_mutex_lock(&g_Mutex);
    g_Width = width;
    g_Height = height;
    pthread_mutex_unlock(&g_Mutex);
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeOnTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    pthread_mutex_lock(&g_Mutex);
    g_TouchAction = action;
    g_TouchX = x;
    g_TouchY = y;
    if (action == 0 || action == 2) {
        g_TouchDown = true;
    } else if (action == 1 || action == 3) {
        g_TouchDown = false;
    }
    pthread_mutex_unlock(&g_Mutex);
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeSetMenuData(JNIEnv* env, jclass, jstring jStatus, jboolean connected, jstring jSerializedItems) {
    const char* sStatus = jStatus ? env->GetStringUTFChars(jStatus, nullptr) : "";
    const char* sItems = jSerializedItems ? env->GetStringUTFChars(jSerializedItems, nullptr) : "";

    std::string statusStr(sStatus ? sStatus : "");
    std::string itemsStr(sItems ? sItems : "");

    if (jStatus && sStatus) env->ReleaseStringUTFChars(jStatus, sStatus);
    if (jSerializedItems && sItems) env->ReleaseStringUTFChars(jSerializedItems, sItems);

    std::vector<MenuItem> parsed;
    std::stringstream ss(itemsStr);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.empty()) continue;
        std::vector<std::string> cols = Split(line, '\t');
        if (cols.size() < 4) continue;
        MenuItem item;
        item.id = cols[0];
        item.label = cols[1];
        item.type = cols[2];
        if (item.type == "toggle") {
            item.boolVal = (cols[3] == "1" || cols[3] == "true");
        } else if (item.type == "slider") {
            item.floatVal = std::strtof(cols[3].c_str(), nullptr);
            item.minVal = (cols.size() > 4) ? std::strtof(cols[4].c_str(), nullptr) : 0.0f;
            item.maxVal = (cols.size() > 5) ? std::strtof(cols[5].c_str(), nullptr) : 100.0f;
            item.stepVal = (cols.size() > 6) ? std::strtof(cols[6].c_str(), nullptr) : 1.0f;
        }
        parsed.push_back(item);
    }

    pthread_mutex_lock(&g_Mutex);
    g_StatusText = statusStr;
    g_Connected = (connected == JNI_TRUE);
    g_Items = parsed;
    pthread_mutex_unlock(&g_Mutex);
}

JNIEXPORT jstring JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeRender(JNIEnv* env, jclass) {
    pthread_mutex_lock(&g_Mutex);
    if (!g_ContextCreated || !g_RendererInit || g_Width <= 0 || g_Height <= 0) {
        pthread_mutex_unlock(&g_Mutex);
        return nullptr;
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)g_Width, (float)g_Height);
    double now = NowSeconds();
    float dt = (float)(now - g_Time);
    g_Time = now;
    io.DeltaTime = (dt > 0.0f && dt < 0.5f) ? dt : (1.0f / 60.0f);

    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(g_TouchX, g_TouchY);
    io.AddMouseButtonEvent(0, g_TouchDown);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    RenderMenuLocked();

    ImGui::Render();
    glViewport(0, 0, g_Width, g_Height);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    std::string outEvents;
    for (size_t i = 0; i < g_EventQueue.size(); ++i) {
        if (i > 0) outEvents += "\n";
        outEvents += g_EventQueue[i];
    }
    g_EventQueue.clear();
    pthread_mutex_unlock(&g_Mutex);

    if (outEvents.empty()) return nullptr;
    return env->NewStringUTF(outEvents.c_str());
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeShutdown(JNIEnv*, jclass) {
    pthread_mutex_lock(&g_Mutex);
    ShutdownLocked();
    pthread_mutex_unlock(&g_Mutex);
}

} // extern "C"
