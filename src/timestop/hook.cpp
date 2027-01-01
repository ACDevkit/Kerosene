// Kerosene - Stop Time Except You: the hook on the game's pose function. The game calls it from several of its own threads, one skeleton
// each, so the held poses are read under a shared lock and changed under the other one.
//
// This module can go while one of those threads is on its way through, and an unload handler must not wait for it. Taking the hook out
// then isn't safe either: SafetyHook makes the pages it changes not executable for a moment, and helps a thread that ran into that from
// this module. So the hook stays until the game closes and leads to a gate that is no part of the module, as ViceHook's own do (its
// src/gate.h). Unloading only shuts the gate: it then leads straight on to the game's function. The next copy of Kerosene opens it again.
#include "hook.h"
#include "pose_hold.h"

#include <windows.h>
#include <atomic>
#include <cstring>
#include <emmintrin.h>
#include <safetyhook.hpp>

namespace posehold {
namespace {
using Pass = void(__fastcall*)(void*, void*, void*);
SRWLOCK g_lock = SRWLOCK_INIT;
Stills g_stills;
std::atomic<int> g_count{0}, g_faults{0};
std::atomic<Pass> g_game{nullptr};

constexpr uint8_t kGate[] = {
    0x48, 0x83, 0xEC, 0x28,                    // sub rsp, 28h
    0x48, 0x8B, 0x05, 0xF5, 0x0F, 0x00, 0x00,  // mov rax, [into]
    0x48, 0x85, 0xC0,                          // test rax, rax
    0x74, 0x28,                                // jz away: shut, and not counted, or the count would never be 0
    0xF0, 0xFF, 0x05, 0xF9, 0x0F, 0x00, 0x00,  // lock inc dword [users]
    0x48, 0x8B, 0x05, 0xE2, 0x0F, 0x00, 0x00,  // mov rax, [into]: still open, now that it counts?
    0x48, 0x85, 0xC0,                          // test rax, rax
    0x74, 0x0E,                                // jz shut
    0xFF, 0xD0,                                // call rax
    0xF0, 0xFF, 0x0D, 0xE4, 0x0F, 0x00, 0x00,  // lock dec dword [users]
    0x48, 0x83, 0xC4, 0x28,                    // add rsp, 28h
    0xC3,                                      // ret
    0xF0, 0xFF, 0x0D, 0xD8, 0x0F, 0x00, 0x00,  // shut: lock dec dword [users]
    0x48, 0x83, 0xC4, 0x28,                    // away: add rsp, 28h
    0xFF, 0x25, 0xC6, 0x0F, 0x00, 0x00,        // jmp [game]
};
struct Gate {
    uint8_t code[0x1000];
    void* volatile into;  // onPass, or null: shut
    void* game;           // the way to the game's function
    volatile LONG users;
    RUNTIME_FUNCTION frame;  // so that a fault in the game's function finds its way back through the gate
    alignas(4) uint8_t unwind[8];
    void* at;           // the function hooked
    uint8_t before[8];  // what it started with
};
static_assert(offsetof(Gate, into) == 0x1000 && offsetof(Gate, game) == 0x1008 && offsetof(Gate, users) == 0x1010);
Gate* g_gate = nullptr;  // open, and leads here

Gate* makeGate() {
    auto* const g = static_cast<Gate*>(VirtualAlloc(nullptr, sizeof(Gate), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!g) return nullptr;
    std::memcpy(g->code, kGate, sizeof(kGate));
    constexpr uint8_t unwind[] = {1, 4, 1, 0, 4, 0x42, 0, 0};  // version 1, 4 bytes of prologue, one code: 28h bytes of stack
    std::memcpy(g->unwind, unwind, sizeof(unwind));
    g->frame.BeginAddress = 0;
    g->frame.EndAddress = DWORD(sizeof(kGate));
    g->frame.UnwindData = DWORD(offsetof(Gate, unwind));
    DWORD was = 0;
    if (!VirtualProtect(g->code, sizeof(g->code), PAGE_EXECUTE_READ, &was)) {
        VirtualFree(g, 0, MEM_RELEASE);
        return nullptr;
    }
    FlushInstructionCache(GetCurrentProcess(), g->code, sizeof(kGate));
    (void)RtlAddFunctionTable(&g->frame, 1, reinterpret_cast<DWORD64>(g));
    return g;
}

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
}
}  // namespace

bool install(void* pass, void* kept) {
    if (g_gate) return true;
    if (!kept) return false;
    Gate*& last = *static_cast<Gate**>(kept);
    // The one a copy of Kerosene before this one made, unless somebody has put the game's code back since.
    if (!last || last->at != pass || std::memcmp(pass, last->before, sizeof(last->before)) == 0) {
        Gate* const g = makeGate();
        if (!g) return false;
        g->at = pass;
        std::memcpy(g->before, pass, sizeof(g->before));
        auto made = safetyhook::create_inline(pass, static_cast<void*>(g->code), safetyhook::InlineHook::StartDisabled);
        if (!made) return false;
        auto* const hook = new SafetyHookInline(std::move(made));  // never deleted: it stays in
        g->game = reinterpret_cast<void*>(hook->original<Pass>());
        if (!hook->enable()) return false;
        last = g;
    }
    g_game.store(reinterpret_cast<Pass>(last->game), std::memory_order_release);
    g_gate = last;
    InterlockedExchangePointer(&g_gate->into, reinterpret_cast<void*>(&onPass));
    return true;
}

void letAllGo() {
    AcquireSRWLockExclusive(&g_lock);
    g_stills.clear();
    g_count = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

void uninstall() {
    Gate* const gate = g_gate;
    if (!gate) return;
    g_gate = nullptr;
    // Not when it leads to another copy of Kerosene by now.
    InterlockedCompareExchangePointer(&gate->into, nullptr, reinterpret_cast<void*>(&onPass));
    // Nobody comes in here any more, and who is in here is through in microseconds. This is a look, not a wait: about 0.1 ms at most.
    for (int i = 0; i < 2000 && gate->users; ++i) _mm_pause();
    letAllGo();  // only now: a thread that finds the lock taken goes to sleep in here
    if (!gate->users) return;
    HMODULE self = nullptr;  // somebody is in here all the same: this module stays
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&onPass), &self);
}

bool hold(const void* skeleton) {
    if (!g_gate) return false;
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
