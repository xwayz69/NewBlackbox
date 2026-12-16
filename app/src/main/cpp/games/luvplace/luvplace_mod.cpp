#include "../game_module.h"
#include "../../core/hook_engine.h"
#include "../../core/log.h"
#include "../../core/memory.h"

#include <stdint.h>

#include <atomic>
#include <mutex>
#include <vector>

namespace {

constexpr int JUDGEMENT_PERFECT = 4; // Shared.Judgement.Perfect

std::atomic<bool> g_AutoFillNotes{true};
std::atomic<bool> g_AlwaysPerfect{true};
std::atomic<bool> g_PurePerfect{true};
std::atomic<bool> g_RoyalPerfect{false};
std::atomic<bool> g_HooksInstalled{false};

inline bool IsWritablePtr(uintptr_t v) {
    return v > 0x10000ULL && v < 0x0000FFFFFFFFFFFFULL;
}

// --- A. BaseNoteController.IsAuto ---
typedef int (*GetIsAutoFn)(void*);
GetIsAutoFn g_OrigGetIsAuto = nullptr;
int HookGetIsAuto(void* self) {
    int ret = g_OrigGetIsAuto ? g_OrigGetIsAuto(self) : 0;
    return g_AutoFillNotes.load(std::memory_order_relaxed) ? 1 : ret;
}

typedef void (*SetIsAutoFn)(void*, int);
SetIsAutoFn g_OrigSetIsAuto = nullptr;
void HookSetIsAuto(void* self, int isAuto) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed)) isAuto = 1;
    if (g_OrigSetIsAuto) g_OrigSetIsAuto(self, isAuto);
}

// --- SetNoteInfo (6 controllers) ---
typedef void (*SetNoteInfoFn)(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t);
SetNoteInfoFn g_OrigSetNoteInfo[6] = {};
template <int I>
void HookSetNoteInfo(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3, intptr_t a4, intptr_t a5) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed)) a2 = 1;
    if (g_OrigSetNoteInfo[I]) g_OrigSetNoteInfo[I](a0, a1, a2, a3, a4, a5);
}

// --- B. Rehearsal Mode Auto-Fill ---
typedef void (*RehearsalInputNoteFn)(void*, int);
RehearsalInputNoteFn g_RehearsalInputNote = nullptr;

std::mutex g_RehearsalMutex;
void* g_PendingRehearsalCtrl = nullptr;
std::vector<int> g_PendingRehearsalKeys;

typedef void (*RehearsalSetNoteInfoFn)(void*, void*, void*, void*);
RehearsalSetNoteInfoFn g_OrigRehearsalSetNoteInfo = nullptr;
void HookRehearsalSetNoteInfo(void* ctrl, void* a1, void* skillInfo, void* a3) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed) && core::IsValidPtr(skillInfo)) {
        void* listPtr = nullptr;
        if (core::SafeRead((uintptr_t)skillInfo + 0x20, listPtr) && core::IsValidPtr(listPtr)) {
            void* items = nullptr;
            int32_t size = 0;
            if (core::SafeRead((uintptr_t)listPtr + 0x10, items) && core::IsValidPtr(items) &&
                core::SafeRead((uintptr_t)listPtr + 0x18, size) && size > 0 && size <= 32) {
                std::vector<int> keys;
                keys.reserve((size_t)size);
                for (int32_t i = 0; i < size; ++i) {
                    void* noteInfo = nullptr;
                    if (core::SafeRead((uintptr_t)items + 0x20 + (size_t)i * sizeof(void*), noteInfo) &&
                        core::IsValidPtr(noteInfo)) {
                        int32_t key = 0;
                        if (core::SafeRead((uintptr_t)noteInfo + 0x14, key)) {
                            keys.push_back(key);
                        }
                    }
                }
                if (!keys.empty()) {
                    std::lock_guard<std::mutex> lock(g_RehearsalMutex);
                    g_PendingRehearsalCtrl = ctrl;
                    g_PendingRehearsalKeys = std::move(keys);
                }
            }
        }
    }
    if (g_OrigRehearsalSetNoteInfo) g_OrigRehearsalSetNoteInfo(ctrl, a1, skillInfo, a3);
}

typedef void (*RehearsalUpdateBeatFn)(void*, intptr_t, intptr_t);
RehearsalUpdateBeatFn g_OrigRehearsalUpdateBeat = nullptr;
void HookRehearsalUpdateBeat(void* ctrl, intptr_t a1, intptr_t a2) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed) && g_RehearsalInputNote) {
        std::vector<int> keys;
        {
            std::lock_guard<std::mutex> lock(g_RehearsalMutex);
            if (ctrl && ctrl == g_PendingRehearsalCtrl && !g_PendingRehearsalKeys.empty()) {
                keys.swap(g_PendingRehearsalKeys);
            }
        }
        for (int k : keys) {
            g_RehearsalInputNote(ctrl, k);
        }
    }
    if (g_OrigRehearsalUpdateBeat) g_OrigRehearsalUpdateBeat(ctrl, a1, a2);
}

// --- C & D. JudgeMentRateContoller / WaveStar / PopStar ---
typedef int (*JudgeRateFn)(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t);
JudgeRateFn g_OrigJudgeRate[5] = {};
template <int I, bool HasPurePtr>
int HookJudgeRate(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3, intptr_t a4) {
    int ret = g_OrigJudgeRate[I] ? g_OrigJudgeRate[I](a0, a1, a2, a3, a4) : JUDGEMENT_PERFECT;
    if (!g_AlwaysPerfect.load(std::memory_order_relaxed)) return ret;
    if (HasPurePtr && g_PurePerfect.load(std::memory_order_relaxed)) {
        if (IsWritablePtr((uintptr_t)a3)) *(uint8_t*)a3 = 1;
        else if (IsWritablePtr((uintptr_t)a2)) *(uint8_t*)a2 = 1;
    }
    return JUDGEMENT_PERFECT;
}

// --- E. CheckMaxBeatJudgeMentCallback ---
typedef int (*CheckMaxBeatFn)(intptr_t, intptr_t, intptr_t, intptr_t);
CheckMaxBeatFn g_OrigCheckMaxBeat = nullptr;
int HookCheckMaxBeat(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed)) a1 = 1;
    int ret = g_OrigCheckMaxBeat ? g_OrigCheckMaxBeat(a0, a1, a2, a3) : JUDGEMENT_PERFECT;
    return g_AlwaysPerfect.load(std::memory_order_relaxed) ? JUDGEMENT_PERFECT : ret;
}

// --- F. CheckJudgement (8 modes) ---
typedef int (*CheckJudgementFn)(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t);
CheckJudgementFn g_OrigCheckJudgement[8] = {};
template <int I>
int HookCheckJudgement(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3,
                       intptr_t a4, intptr_t a5, intptr_t a6, intptr_t a7) {
    if (g_AutoFillNotes.load(std::memory_order_relaxed)) a1 = 1;
    int ret = g_OrigCheckJudgement[I]
        ? g_OrigCheckJudgement[I](a0, a1, a2, a3, a4, a5, a6, a7)
        : JUDGEMENT_PERFECT;
    if (!g_AlwaysPerfect.load(std::memory_order_relaxed)) return ret;
    if (IsWritablePtr((uintptr_t)a6)) *(int32_t*)a6 = JUDGEMENT_PERFECT;
    if (g_PurePerfect.load(std::memory_order_relaxed) && IsWritablePtr((uintptr_t)a5)) {
        *(uint8_t*)a5 = 1;
    }
    return JUDGEMENT_PERFECT;
}

// --- G. CheckJudgeMentCallback (7 modes) ---
typedef void (*JudgeCallbackFn)(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t);
JudgeCallbackFn g_OrigJudgeCallback[7] = {};
template <int I>
void HookJudgeCallback(intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3,
                       intptr_t a4, intptr_t a5, intptr_t a6, intptr_t a7, intptr_t a8) {
    if (g_AlwaysPerfect.load(std::memory_order_relaxed)) {
        a2 = JUDGEMENT_PERFECT;
        a3 = JUDGEMENT_PERFECT;
        if (g_PurePerfect.load(std::memory_order_relaxed)) a4 = 1;
        if (g_RoyalPerfect.load(std::memory_order_relaxed)) a7 = 1;
        a8 = 0;
    }
    if (g_OrigJudgeCallback[I]) g_OrigJudgeCallback[I](a0, a1, a2, a3, a4, a5, a6, a7, a8);
}

void InstallLuvPlaceHooks(uintptr_t base) {
    if (!base || g_HooksInstalled.exchange(true)) return;

    core::InstallInlineHook((void*)(base + 0x1A238B0), (void*)HookGetIsAuto, (void**)&g_OrigGetIsAuto);
    core::InstallInlineHook((void*)(base + 0x1A238B8), (void*)HookSetIsAuto, (void**)&g_OrigSetIsAuto);

    const uintptr_t setNoteRvas[6] = {
        0x1A1B828, 0x1A1E32C, 0x1A25CE0, 0x1A288D0, 0x1A2B0AC, 0x1A2D994
    };
    void* setNoteHooks[6] = {
        (void*)HookSetNoteInfo<0>, (void*)HookSetNoteInfo<1>, (void*)HookSetNoteInfo<2>,
        (void*)HookSetNoteInfo<3>, (void*)HookSetNoteInfo<4>, (void*)HookSetNoteInfo<5>
    };
    for (int i = 0; i < 6; ++i) {
        core::InstallInlineHook((void*)(base + setNoteRvas[i]), setNoteHooks[i], (void**)&g_OrigSetNoteInfo[i]);
    }

    g_RehearsalInputNote = (RehearsalInputNoteFn)(base + 0x1A228F4);
    core::InstallInlineHook((void*)(base + 0x1A23354), (void*)HookRehearsalSetNoteInfo, (void**)&g_OrigRehearsalSetNoteInfo);
    core::InstallInlineHook((void*)(base + 0x1A22FE0), (void*)HookRehearsalUpdateBeat, (void**)&g_OrigRehearsalUpdateBeat);

    core::InstallInlineHook((void*)(base + 0x1A0F2D0), (void*)HookJudgeRate<0, true>,  (void**)&g_OrigJudgeRate[0]);
    core::InstallInlineHook((void*)(base + 0x1A0F3F0), (void*)HookJudgeRate<1, true>,  (void**)&g_OrigJudgeRate[1]);
    core::InstallInlineHook((void*)(base + 0x1A0F4DC), (void*)HookJudgeRate<2, false>, (void**)&g_OrigJudgeRate[2]);
    core::InstallInlineHook((void*)(base + 0x1A0F574), (void*)HookJudgeRate<3, true>,  (void**)&g_OrigJudgeRate[3]);
    core::InstallInlineHook((void*)(base + 0x19E9B98), (void*)HookJudgeRate<4, false>, (void**)&g_OrigJudgeRate[4]);

    core::InstallInlineHook((void*)(base + 0x195F5DC), (void*)HookCheckMaxBeat, (void**)&g_OrigCheckMaxBeat);

    const uintptr_t checkJudgementRvas[8] = {
        0x195F470, 0x1970924, 0x1983AB4, 0x19872FC,
        0x198AA14, 0x198DC7C, 0x1990B50, 0x1994B94
    };
    void* checkJudgementHooks[8] = {
        (void*)HookCheckJudgement<0>, (void*)HookCheckJudgement<1>,
        (void*)HookCheckJudgement<2>, (void*)HookCheckJudgement<3>,
        (void*)HookCheckJudgement<4>, (void*)HookCheckJudgement<5>,
        (void*)HookCheckJudgement<6>, (void*)HookCheckJudgement<7>
    };
    for (int i = 0; i < 8; ++i) {
        core::InstallInlineHook((void*)(base + checkJudgementRvas[i]), checkJudgementHooks[i], (void**)&g_OrigCheckJudgement[i]);
    }

    const uintptr_t callbackRvas[7] = {
        0x195D1D0, 0x1966548, 0x196A138, 0x196DFC4,
        0x197C79C, 0x19804BC, 0x1998BFC
    };
    void* callbackHooks[7] = {
        (void*)HookJudgeCallback<0>, (void*)HookJudgeCallback<1>, (void*)HookJudgeCallback<2>,
        (void*)HookJudgeCallback<3>, (void*)HookJudgeCallback<4>, (void*)HookJudgeCallback<5>,
        (void*)HookJudgeCallback<6>
    };
    for (int i = 0; i < 7; ++i) {
        core::InstallInlineHook((void*)(base + callbackRvas[i]), callbackHooks[i], (void**)&g_OrigJudgeCallback[i]);
    }

    LOGI("LuvPlace hooks installed (28 hooks)");
}

class LuvPlaceModule final : public core::GameModule {
public:
    const char* Name() const override { return "LuvPlace"; }

    bool OnRule(const core::CfgRule& r,
                uintptr_t libBase,
                uintptr_t,
                uintptr_t,
                uintptr_t,
                void*) override {
        if (r.type == "luvplace_auto_fill") {
            g_AutoFillNotes.store(r.enabled, std::memory_order_relaxed);
            InstallLuvPlaceHooks(libBase);
            return true;
        }
        if (r.type == "luvplace_always_perfect") {
            g_AlwaysPerfect.store(r.enabled, std::memory_order_relaxed);
            InstallLuvPlaceHooks(libBase);
            return true;
        }
        if (r.type == "luvplace_pure_perfect") {
            g_PurePerfect.store(r.enabled, std::memory_order_relaxed);
            InstallLuvPlaceHooks(libBase);
            return true;
        }
        if (r.type == "luvplace_royal_perfect") {
            g_RoyalPerfect.store(r.enabled, std::memory_order_relaxed);
            InstallLuvPlaceHooks(libBase);
            return true;
        }
        return false;
    }
};

LuvPlaceModule g_LuvPlaceModule;

} // namespace

core::GameModule* GetGameModule() {
    return &g_LuvPlaceModule;
}
