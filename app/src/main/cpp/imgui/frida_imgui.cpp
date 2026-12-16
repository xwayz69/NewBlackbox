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
    std::string tab = "Mods";
};

struct LootEntry {
    std::string name;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float dist = 0.0f;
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
std::vector<LootEntry> g_LootList;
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

void ApplyAideStyle(float scale) {
    ImGui::StyleColorsLight();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.FrameRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.WindowRounding = 8.0f;
    style.ScrollbarRounding = 6.0f;
    style.TouchExtraPadding = ImVec2(4.0f, 4.0f);
    style.ScaleAllSizes(std::max(1.0f, scale * 0.55f));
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
    ImGuiIO& io = ImGui::GetIO();
    float w = (g_Width > 0) ? (float)g_Width : 720.0f;
    float h = (g_Height > 0) ? (float)g_Height : 900.0f;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse;

    if (ImGui::Begin("Dear ImGui (Frida + Kitty)", nullptr, flags)) {
        ImGui::Text("Viewport: %dx%d (scale %.2f)", g_Width, g_Height, g_Scale);
        float frameMs = (io.Framerate > 0.0f) ? (1000.0f / io.Framerate) : 0.0f;
        ImGui::Text("Frame: %.2f ms (%.1f FPS)", frameMs, io.Framerate);

        ImVec4 statusColor = g_Connected
                ? ImVec4(0.05f, 0.55f, 0.25f, 1.0f)
                : ImVec4(0.75f, 0.45f, 0.00f, 1.0f);
        ImGui::TextColored(statusColor, "%s", g_StatusText.c_str());

        if (ImGui::Button("Katalog")) {
            g_EventQueue.push_back("action|catalog|0");
        }
        ImGui::SameLine();
        if (ImGui::Button("Minimize")) {
            g_EventQueue.push_back("action|close|0");
        }
        ImGui::SameLine();
        if (ImGui::Button("Matikan")) {
            g_EventQueue.push_back("action|stop|0");
        }

        ImGui::Separator();

        if (g_Items.empty() && g_LootList.empty()) {
            ImGui::BeginChild("ModScrollArea", ImVec2(0, 0), false);
            ImGui::Spacing();
            ImGui::TextWrapped("Menunggu koneksi mod...\nJalankan game lewat katalog 'Dengan Mod' lalu tunggu beberapa detik.");
            ImGui::EndChild();
        } else {
            const char* tabOrder[] = { "ESP", "Aim", "TP", "Mods" };
            if (ImGui::BeginTabBar("ModTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                for (int t = 0; t < 4; ++t) {
                    const char* tabName = tabOrder[t];
                    bool hasItems = false;
                    for (size_t i = 0; i < g_Items.size(); ++i) {
                        if (g_Items[i].tab == tabName) {
                            hasItems = true;
                            break;
                        }
                    }
                    if (!hasItems && !(std::strcmp(tabName, "TP") == 0 && !g_LootList.empty())) {
                        continue;
                    }
                    if (ImGui::BeginTabItem(tabName)) {
                        ImGui::BeginChild(tabName, ImVec2(0, 0), false);
                        for (size_t i = 0; i < g_Items.size(); ++i) {
                            MenuItem& item = g_Items[i];
                            if (item.tab != tabName) continue;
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

                        if (std::strcmp(tabName, "TP") == 0) {
                            ImGui::Spacing();
                            ImGui::Separator();
                            ImGui::Text("Loot Box (%zu) - Klik untuk TP:", g_LootList.size());
                            if (g_LootList.empty()) {
                                ImGui::TextDisabled("Belum ada loot box terdeteksi di sekitar.");
                            } else {
                                for (size_t li = 0; li < g_LootList.size(); ++li) {
                                    const LootEntry& le = g_LootList[li];
                                    char btnLabel[160];
                                    std::snprintf(btnLabel, sizeof(btnLabel), "[%.0fm] %s (%.0f, %.0f, %.0f)##loot_%zu",
                                                  le.dist, le.name.c_str(), le.x, le.y, le.z, li);
                                    if (ImGui::Button(btnLabel, ImVec2(-1, 0))) {
                                        char coordBuf[96];
                                        std::snprintf(coordBuf, sizeof(coordBuf), "%.3f,%.3f,%.3f", le.x, le.y, le.z);
                                        g_EventQueue.push_back(std::string("action|tp_coord|") + coordBuf);
                                    }
                                }
                            }
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }
        }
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
    ApplyAideStyle(g_Scale);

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
            if (cols.size() > 4 && !cols[4].empty()) item.tab = cols[4];
        } else if (item.type == "slider") {
            item.floatVal = std::strtof(cols[3].c_str(), nullptr);
            item.minVal = (cols.size() > 4) ? std::strtof(cols[4].c_str(), nullptr) : 0.0f;
            item.maxVal = (cols.size() > 5) ? std::strtof(cols[5].c_str(), nullptr) : 100.0f;
            item.stepVal = (cols.size() > 6) ? std::strtof(cols[6].c_str(), nullptr) : 1.0f;
            if (cols.size() > 7 && !cols[7].empty()) item.tab = cols[7];
        }
        parsed.push_back(item);
    }

    pthread_mutex_lock(&g_Mutex);
    g_StatusText = statusStr;
    g_Connected = (connected == JNI_TRUE);
    g_Items = parsed;
    pthread_mutex_unlock(&g_Mutex);
}

JNIEXPORT void JNICALL
Java_com_frida_loader_ImGuiOverlayView_nativeSetLootList(JNIEnv* env, jclass, jstring jSerializedLoots) {
    const char* sLoots = jSerializedLoots ? env->GetStringUTFChars(jSerializedLoots, nullptr) : "";
    std::string lootsStr(sLoots ? sLoots : "");
    if (jSerializedLoots && sLoots) env->ReleaseStringUTFChars(jSerializedLoots, sLoots);

    std::vector<LootEntry> parsed;
    std::stringstream ss(lootsStr);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.empty()) continue;
        std::vector<std::string> cols = Split(line, '\t');
        if (cols.size() < 5) continue;
        LootEntry le;
        le.name = cols[0];
        le.x = std::strtof(cols[1].c_str(), nullptr);
        le.y = std::strtof(cols[2].c_str(), nullptr);
        le.z = std::strtof(cols[3].c_str(), nullptr);
        le.dist = std::strtof(cols[4].c_str(), nullptr);
        parsed.push_back(le);
    }

    pthread_mutex_lock(&g_Mutex);
    g_LootList = parsed;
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
