#include "../game_module.h"
#include "../../core/bridge.h"
#include "../../core/il2cpp.h"
#include "../../core/log.h"
#include "../../core/memory.h"

#include <elf.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <string>
#include <vector>

namespace {

constexpr uintptr_t OFF_GET_MAIN_CAM      = 0xA0C9ACC;
constexpr uintptr_t OFF_W2S               = 0xA0C9490;
constexpr uintptr_t OFF_GET_CAM_W         = 0xA0C8F54;
constexpr uintptr_t OFF_GET_CAM_H         = 0xA0C8F90;
constexpr uintptr_t OFF_GET_TRANSFORM     = 0xA1116F8;
constexpr uintptr_t OFF_GET_POSITION      = 0xA11FC4C;
constexpr uintptr_t OFF_LOOK_ROTATION     = 0xA107704;
constexpr uintptr_t OFF_CURRENT_MATCH     = 0x75EBD88;
constexpr uintptr_t OFF_IS_LOCAL_PLAYER   = 0x6FE2244;
constexpr uintptr_t OFF_IS_LOCAL_TEAMMATE = 0x7032608;
constexpr uintptr_t OFF_GET_CUR_HP        = 0x707E2E4;
constexpr uintptr_t OFF_GET_MAX_HP        = 0x6FF81B8;
constexpr uintptr_t OFF_GET_HEAD_TF       = 0x7099FBC;

void FfmaxEspTick(uintptr_t base, void* il2cppHandle, const core::EspSettings& esp) {
    if (!base) return;
    static bool threadAttached = false;
    if (!threadAttached) {
        typedef void* (*DomainGetFn)();
        typedef void* (*ThreadAttachFn)(void*);
        auto domainGet = (DomainGetFn)core::ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
        auto threadAttach = (ThreadAttachFn)core::ResolveIl2CppExport(base, il2cppHandle, "il2cpp_thread_attach");
        if (domainGet && threadAttach) {
            void* dom = domainGet();
            if (dom) {
                threadAttach(dom);
                threadAttached = true;
            }
        }
    }
    if (!threadAttached) {
        static int attachWarnTick = 0;
        if ((attachWarnTick++ % 50) == 0) {
            core::BridgeSendLine("HUD:FFMax | Menunggu attach IL2CPP...\nESP:[]");
        }
        return;
    }

    static int versionState = 0; // 0=unchecked, 1=ok, -1=mismatch
    static uintptr_t realBase = 0;
    static uintptr_t symGetMainCam = 0;
    static uintptr_t symW2S = 0;
    static uintptr_t symGetCamW = 0;
    static uintptr_t symGetCamH = 0;
    static uintptr_t symGetTr = 0;
    static uintptr_t symGetPos = 0;
    static uintptr_t symLookRot = 0;

    if (versionState == 0) {
        static long long lastCheckMs = 0;
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long nowMs = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (nowMs - lastCheckMs < 1000) return;
        lastCheckMs = nowMs;

        typedef void* (*DomainGetFn)();
        typedef void** (*DomainGetAsmsFn)(void*, size_t*);
        auto domainGet = (DomainGetFn)core::ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get");
        auto domainAsms = (DomainGetAsmsFn)core::ResolveIl2CppExport(base, il2cppHandle, "il2cpp_domain_get_assemblies");
        size_t asmCount = 0;
        if (domainGet && domainAsms) {
            void* dom = domainGet();
            if (dom) domainAsms(dom, &asmCount);
        }
        if (asmCount < 15) {
            core::BridgeSendLine("HUD:FFMax | Menunggu IL2CPP...\nESP:[]");
            return;
        }

        symGetMainCam = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_main");
        if (!symGetMainCam) {
            core::BridgeSendLine("HUD:FFMax | Menunggu IL2CPP (cam=0)...\nESP:[]");
            return;
        }
        symW2S     = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::WorldToScreenPoint_Injected");
        symGetCamW = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_pixelWidth");
        symGetCamH = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Camera::get_pixelHeight");
        symGetTr   = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Component::get_transform");
        symGetPos  = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Transform::get_position_Injected");
        symLookRot = core::ResolveIl2CppMethodBySym(base, il2cppHandle, "UnityEngine.Quaternion::LookRotation_Injected");

        uintptr_t candidateBase = symGetMainCam - OFF_GET_MAIN_CAM;
        uint8_t elfMagic[4] = {0};
        if (core::SafeReadBytes((const void*)candidateBase, elfMagic, 4) && memcmp(elfMagic, ELFMAG, SELFMAG) == 0) {
            realBase = candidateBase;
            versionState = 1;
            core::BridgeSendLine("HUD:FFMax | IL2CPP Siap! Menunggu Match...\nESP:[]");
        } else {
            uintptr_t expectedCam = base + OFF_GET_MAIN_CAM;
            uintptr_t diff = symGetMainCam > expectedCam ? (symGetMainCam - expectedCam) : (expectedCam - symGetMainCam);
            if (diff > 0x1000) {
                versionState = -1;
                char msg[160];
                snprintf(msg, sizeof(msg), "HUD:FFMax | Versi game != 2.133.1 (cam=0x%lx)\nFOV:0\nESP:[]",
                         (unsigned long)(symGetMainCam - base));
                WriteDebugLog(msg);
                core::BridgeSendLine(msg);
                return;
            }
            realBase = base;
            versionState = 1;
            core::BridgeSendLine("HUD:FFMax | IL2CPP Siap! Menunggu Match...\nESP:[]");
        }
    } else if (versionState < 0) {
        static int warnTick = 0;
        if ((warnTick++ % 50) == 0) {
            core::BridgeSendLine("HUD:FFMax | Versi game bukan 2.133.1 (butuh update offset)\nFOV:0\nESP:[]");
        }
        return;
    }

    uintptr_t ffBase = realBase ? realBase : base;
    typedef void* (*GetPtrFn)();
    typedef void* (*GetPtr1Fn)(void*);
    typedef void (*W2SFn)(void*, const core::Vec3*, int, core::Vec3*);
    typedef int (*GetInt1Fn)(void*);
    typedef int (*GetInt2Fn)(void*, int);
    typedef void (*GetPosFn)(void*, core::Vec3*);
    typedef void (*LookRotFn)(const core::Vec3*, const core::Vec3*, core::Quat*);

    auto currentMatchFn  = (GetPtrFn)(ffBase + OFF_CURRENT_MATCH);
    auto getMainCam      = (GetPtrFn)(symGetMainCam ? symGetMainCam : (ffBase + OFF_GET_MAIN_CAM));
    auto w2s             = (W2SFn)(symW2S ? symW2S : (ffBase + OFF_W2S));
    auto getCamW         = (GetInt1Fn)(symGetCamW ? symGetCamW : (ffBase + OFF_GET_CAM_W));
    auto getCamH         = (GetInt1Fn)(symGetCamH ? symGetCamH : (ffBase + OFF_GET_CAM_H));
    auto getTr           = (GetPtr1Fn)(symGetTr ? symGetTr : (ffBase + OFF_GET_TRANSFORM));
    auto getPos          = (GetPosFn)(symGetPos ? symGetPos : (ffBase + OFF_GET_POSITION));
    auto lookRotation    = (LookRotFn)(symLookRot ? symLookRot : (ffBase + OFF_LOOK_ROTATION));
    auto isLocalPlayer   = (GetInt1Fn)(ffBase + OFF_IS_LOCAL_PLAYER);
    auto isLocalTeammate = (GetInt2Fn)(ffBase + OFF_IS_LOCAL_TEAMMATE);
    auto getCurHp        = (GetInt1Fn)(ffBase + OFF_GET_CUR_HP);
    auto getMaxHp        = (GetInt1Fn)(ffBase + OFF_GET_MAX_HP);
    auto getHeadTf       = (GetPtr1Fn)(ffBase + OFF_GET_HEAD_TF);

    void* cam = getMainCam();
    if (!core::IsValidPtr(cam)) {
        core::BridgeSendLine("HUD:FFMax | Lobby...\nFOV:0\nESP:[]");
        return;
    }
    void* match = currentMatchFn();
    if (!core::IsValidPtr(match)) {
        core::BridgeSendLine("HUD:FFMax | Lobby...\nFOV:0\nESP:[]");
        return;
    }
    int cw = getCamW(cam);
    int ch = getCamH(cam);
    if (cw <= 0 || ch <= 0) return;

    void* camTr = getTr(cam);
    core::Vec3 camPos{0, 0, 0};
    bool hasCamPos = false;
    if (core::IsValidPtr(camTr)) {
        getPos(camTr, &camPos);
        hasCamPos = true;
    }

    void* localPlayer = nullptr;
    core::SafeRead((uintptr_t)match + 0xD8, localPlayer);
    core::Vec3 localPos{0, 0, 0};
    bool hasLocalPos = false;
    if (core::IsValidPtr(localPlayer)) {
        void* lTr = getTr(localPlayer);
        if (core::IsValidPtr(lTr)) {
            getPos(lTr, &localPos);
            hasLocalPos = true;
        }
    }

    std::vector<void*> players;
    auto readPlayerList = [&](uintptr_t listOff) {
        void* listPtr = nullptr;
        if (!core::SafeRead((uintptr_t)match + listOff, listPtr) || !core::IsValidPtr(listPtr)) return;
        void* items = nullptr;
        int32_t size = 0;
        if (!core::SafeRead((uintptr_t)listPtr + 0x10, items) || !core::IsValidPtr(items)) return;
        if (!core::SafeRead((uintptr_t)listPtr + 0x18, size) || size <= 0) return;
        if (size > 64) size = 64;
        for (int32_t i = 0; i < size; ++i) {
            void* obj = nullptr;
            if (core::SafeRead((uintptr_t)items + 0x20 + (size_t)i * sizeof(void*), obj) && core::IsValidPtr(obj)) {
                players.push_back(obj);
            }
        }
    };
    readPlayerList(0x158);
    if (players.empty()) readPlayerList(0x160);

    if (!hasLocalPos) {
        for (void* p : players) {
            if (isLocalPlayer(p) != 0) {
                localPlayer = p;
                void* lTr = getTr(p);
                if (core::IsValidPtr(lTr)) {
                    getPos(lTr, &localPos);
                    hasLocalPos = true;
                }
                break;
            }
        }
    }

    bool espOn       = esp.espEnabled.load(std::memory_order_relaxed);
    bool showMate    = esp.showTeammate.load(std::memory_order_relaxed);
    bool aimOn       = esp.aimAssistEnabled.load(std::memory_order_relaxed);
    bool skipKnocked = esp.aimSkipKnocked.load(std::memory_order_relaxed);
    float fovNorm    = esp.fovRadius.load(std::memory_order_relaxed);
    float fovPx      = (fovNorm > 0.0f ? fovNorm : 0.22f) * (float)ch;

    float bestWorldDist = 999999.0f;
    bool hasBestAim = false;
    core::Vec3 bestAimPos{0, 0, 0};

    std::string json = "[";
    bool first = true;
    int enemyCount = 0;

    for (void* p : players) {
        if (!core::IsValidPtr(p)) continue;
        if (isLocalPlayer(p) != 0) continue;
        int hp = getCurHp(p);
        if (hp <= 0) continue;

        uint8_t k1 = 0, k2 = 0, k3 = 0;
        core::SafeRead((uintptr_t)p + 0x1270, k1);
        core::SafeRead((uintptr_t)p + 0x1271, k2);
        core::SafeRead((uintptr_t)p + 0xB0, k3);
        bool knocked = (k1 != 0) || (k2 != 0) || (k3 != 0);
        bool isMate = isLocalTeammate(p, 0) != 0;
        if (isMate && !showMate) continue;

        void* tr = getTr(p);
        if (!core::IsValidPtr(tr)) continue;
        core::Vec3 pos{};
        getPos(tr, &pos);

        float dist = -1.0f;
        if (hasLocalPos) {
            float dx = pos.x - localPos.x;
            float dy = pos.y - localPos.y;
            float dz = pos.z - localPos.z;
            dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }

        core::Vec3 headWorld{pos.x, pos.y + 1.55f, pos.z};
        void* headTf = getHeadTf(p);
        if (core::IsValidPtr(headTf)) {
            getPos(headTf, &headWorld);
        }

        if (!isMate && !(skipKnocked && knocked) && aimOn && hasCamPos && (dist < 0.0f || dist <= 200.0f)) {
            core::Vec3 aimWorld{headWorld.x, headWorld.y - 0.25f, headWorld.z};
            core::Vec3 aimScr{};
            w2s(cam, &aimWorld, 2, &aimScr);
            if (aimScr.z > 0.1f) {
                float sx = aimScr.x;
                float sy = (float)ch - aimScr.y;
                float sd = sqrtf((sx - (float)cw * 0.5f) * (sx - (float)cw * 0.5f) +
                                 (sy - (float)ch * 0.5f) * (sy - (float)ch * 0.5f));
                if (sd <= fovPx) {
                    float wDist = dist >= 0.0f ? dist : 9999.0f;
                    if (wDist < bestWorldDist) {
                        bestWorldDist = wDist;
                        bestAimPos = aimWorld;
                        hasBestAim = true;
                    }
                }
            }
        }

        if (!espOn || (dist >= 0.0f && dist > 350.0f)) continue;
        if (!isMate) enemyCount++;

        core::Vec3 feet{}, head{};
        core::Vec3 headTop{headWorld.x, headWorld.y + 0.20f, headWorld.z};
        w2s(cam, &pos, 2, &feet);
        w2s(cam, &headTop, 2, &head);
        if (feet.z <= 0.1f || head.z <= 0.1f) continue;

        float fy = (float)ch - feet.y;
        float hy = (float)ch - head.y;
        float boxH = fabsf(fy - hy);
        if (boxH < 22.0f) boxH = 22.0f;
        float boxW = boxH * 0.52f;
        float cx = (feet.x + head.x) * 0.5f / (float)cw;
        float cy = (fy + hy) * 0.5f / (float)ch;
        float nw = boxW / (float)cw;
        float nh = boxH / (float)ch;

        int maxHp = getMaxHp(p);
        const char* tag = isMate ? "Team" : (knocked ? "Knock" : "Enemy");
        const char* col = isMate ? "#22C55E" : (knocked ? "#FACC15" : "#EF4444");
        char item[256];
        if (maxHp > 0 && dist >= 0.0f) {
            snprintf(item, sizeof(item),
                     "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s %d/%d [%dm]\",\"color\":\"%s\"}",
                     first ? "" : ",", cx, cy, nw, nh, tag, hp, maxHp, (int)dist, col);
        } else {
            snprintf(item, sizeof(item),
                     "%s{\"norm\":true,\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"label\":\"%s [%dm]\",\"color\":\"%s\"}",
                     first ? "" : ",", cx, cy, nw, nh, tag, dist >= 0.0f ? (int)dist : 0, col);
        }
        json += item;
        first = false;
    }

    if (aimOn && hasBestAim && core::IsValidPtr(localPlayer) && hasCamPos) {
        float dx = bestAimPos.x - camPos.x;
        float dy = bestAimPos.y - camPos.y;
        float dz = bestAimPos.z - camPos.z;
        float len = sqrtf(dx * dx + dy * dy + dz * dz);
        if (len > 0.1f) {
            core::Vec3 fwd{dx / len, dy / len, dz / len};
            core::Vec3 up{0.0f, 1.0f, 0.0f};
            core::Quat tq{};
            lookRotation(&fwd, &up, &tq);
            core::Quat curQ{};
            if (core::SafeRead((uintptr_t)localPlayer + 0x1AA4, curQ)) {
                float qcx = curQ.x, qcy = curQ.y, qcz = curQ.z, qcw = curQ.w;
                float dot = qcx * tq.x + qcy * tq.y + qcz * tq.z + qcw * tq.w;
                float sign = dot < 0.0f ? -1.0f : 1.0f;
                float sm = esp.aimSmooth.load(std::memory_order_relaxed);
                if (sm < 0.05f) sm = 0.05f;
                if (sm > 1.0f) sm = 1.0f;
                float rx = qcx + (tq.x * sign - qcx) * sm;
                float ry = qcy + (tq.y * sign - qcy) * sm;
                float rz = qcz + (tq.z * sign - qcz) * sm;
                float rw = qcw + (tq.w * sign - qcw) * sm;
                float qLen = sqrtf(rx * rx + ry * ry + rz * rz + rw * rw);
                if (qLen > 0.0001f) {
                    float* qPtr = (float*)((uintptr_t)localPlayer + 0x1AA4);
                    qPtr[0] = rx / qLen;
                    qPtr[1] = ry / qLen;
                    qPtr[2] = rz / qLen;
                    qPtr[3] = rw / qLen;
                }
            }
        }
    }

    json += "]";
    static int ffTick = 0;
    static float lastFov = -1.0f;
    ffTick++;
    std::string pkt;
    float sendFov = aimOn ? fovNorm : 0.0f;
    if (fabsf(sendFov - lastFov) > 0.001f || (ffTick % 30 == 0)) {
        lastFov = sendFov;
        char fbuf[48];
        snprintf(fbuf, sizeof(fbuf), "FOV:%.3f\n", sendFov);
        pkt += fbuf;
    }
    char hbuf[128];
    snprintf(hbuf, sizeof(hbuf), "HUD:FFMax | P:%zu Enemy:%d | Aim:%s\n",
             players.size(), enemyCount, aimOn ? "ON" : "OFF");
    pkt += hbuf;
    pkt += "ESP:" + json;
    core::BridgeSendLine(pkt);
}

class FfmaxModule final : public core::GameModule {
public:
    const char* Name() const override { return "FFMax"; }

    bool OnRule(const core::CfgRule& rule,
                uintptr_t,
                uintptr_t,
                uintptr_t,
                uintptr_t,
                void*) override {
        if (rule.type == "esp_ffmax") {
            m_espActive = true;
            return true;
        }
        return false;
    }

    void OnConfigApplied(const std::vector<core::CfgRule>& rules,
                         const core::EspSettings&,
                         uintptr_t,
                         void*) override {
        m_espActive = false;
        for (const auto& r : rules) {
            if (r.type == "esp_ffmax") {
                m_espActive = true;
                break;
            }
        }
    }

    int OnWorkerTick(const core::EspSettings& esp,
                     uintptr_t il2cppBase,
                     void* il2cppHandle) override {
        if (m_espActive &&
            (esp.espEnabled.load(std::memory_order_relaxed) ||
             esp.aimAssistEnabled.load(std::memory_order_relaxed))) {
            FfmaxEspTick(il2cppBase, il2cppHandle, esp);
            return 33000;
        }
        return 0;
    }

private:
    bool m_espActive = false;
};

FfmaxModule g_FfmaxModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_FfmaxModule;
}
