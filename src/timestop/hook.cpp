// Kerosene - Stop Time Except You: the hook on the game's pose function. The game calls it from several of its own threads, one skeleton
// each, so the held poses are read under a shared lock and changed under the other one.
#include "hook.h"
#include "pose_hold.h"

#include <windows.h>
#include <atomic>
#include <emmintrin.h>
#include <safetyhook.hpp>

namespace posehold {
namespace {
using Pass = void(__fastcall*)(void*, void*, void*);
SRWLOCK g_lock = SRWLOCK_INIT;
Stills g_stills;
std::atomic<int> g_count{0}, g_users{0}, g_faults{0};
std::atomic<Pass> g_game{nullptr};
SafetyHookInline g_hook;

__declspec(noinline) bool putBack(const Still* s, const void* skeleton) {
    __try {
        Layout at;
        if (!read(skeleton, &at) || !s->put(at)) return false;
        _mm_sfence();  // as the game's own ends
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}
void takeRows(Still* s, const void* skeleton) {
    Layout at;
    if (read(skeleton, &at)) s->take(at);
    else s->taken = false;
}
__declspec(noinline) void takeFrom(Still* s, const void* skeleton) {
    __try {
        takeRows(s, skeleton);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s->taken = false;
        g_faults.fetch_add(1, std::memory_order_relaxed);
    }
}

void __fastcall onPass(void* skeleton, void* output, void* places) {
    g_users.fetch_add(1);
    const Pass game = g_game.load(std::memory_order_acquire);
    if (g_count.load(std::memory_order_relaxed) == 0) {
        game(skeleton, output, places);
    } else {
        AcquireSRWLockShared(&g_lock);
        Still* s = g_stills.find(skeleton);
        if (!s) {
            ReleaseSRWLockShared(&g_lock);
            game(skeleton, output, places);
        } else {
            // The first time, and when its rows changed: the game's pose, held from here on.
            if (!putBack(s, skeleton)) {
                game(skeleton, output, places);
                takeFrom(s, skeleton);
            }
            ReleaseSRWLockShared(&g_lock);
        }
    }
    g_users.fetch_sub(1);
}
}  // namespace

bool install(void* pass) {
    if (g_hook) return true;
    auto hook = safetyhook::create_inline(pass, reinterpret_cast<void*>(&onPass), safetyhook::InlineHook::StartDisabled);
    if (!hook) return false;
    g_game.store(hook.original<Pass>(), std::memory_order_release);
    g_hook = std::move(hook);
    if (g_hook.enable()) return true;
    g_hook.reset();
    return false;
}

void letAllGo() {
    AcquireSRWLockExclusive(&g_lock);
    g_stills.clear();
    g_count = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

void uninstall() {
    letAllGo();
    if (!g_hook) return;
    (void)g_hook.disable();
    // A thread can still be between the game's call and the count, or inside: both are over in microseconds.
    for (int i = 0; i < 40; ++i) {
        Sleep(5);
        if (g_users.load() == 0 && i >= 3) break;
    }
    if (g_users.load() == 0) return g_hook.reset();
    HMODULE self = nullptr;  // somebody is stuck in the game's function: this module and the way back stay
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&onPass), &self);
    new SafetyHookInline(std::move(g_hook));
}

bool hold(const void* skeleton) {
    if (!g_hook) return false;
    AcquireSRWLockExclusive(&g_lock);
    const bool ok = g_stills.add(skeleton);
    g_count = g_stills.count();
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

void letGo(const void* skeleton) {
    if (!skeleton) return;
    AcquireSRWLockExclusive(&g_lock);
    g_stills.remove(skeleton);
    g_count = g_stills.count();
    ReleaseSRWLockExclusive(&g_lock);
}

int held() { return g_count; }
int faults() { return g_faults; }
}  // namespace posehold
