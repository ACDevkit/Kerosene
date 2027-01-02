// Kerosene - Drive Underwater: the vehicle you drive gets "no water here" from the game's water question. Build 1.0.2.1 only.
//
// The game works out what water does to a thing (floating, a stalled engine, swimming) from one question to its water
// code: "is there water at this place, and how high?" (0x1400B47E0, fn(query, result) -> char; GET_WATER_HEIGHT's handler
// reaches it too). While the row is on, that question gets the game's own "no water here" answer when it is about the
// vehicle you drive and, while you sit in it, about a place inside it. Every other question goes on to the game
// unchanged, so the sea is drawn, sounds and moves as always, and nothing is written into the vehicle, into you or into
// the world. Off, the game's code is exactly as it was.
//
// That this question decides it was learned from how another trainer for this game does it (closed source: its program
// file was read, never run, and none of its code is here). What is below was read in the game's own file:
//  - the function's first 27 bytes (kAskStart) are compared before anything is hooked;
//  - the query (its caller 0x14084E030 fills it): +0x00 the place, +0x18 whose question it is (an entity's address, the
//    low 4 bits cleared), +0x40 the places asked about when there are several, +0x48 how many;
//  - the result: eleven addresses the answer goes to. "No water" is what the function writes itself when it finds none
//    (its path that ends in "return 0"): -1e8 for the heights, +1e8 for the nearest distance, straight up (0,0,1,0) for
//    the water's slope and nothing for its two flows.
// The code that runs on the game's threads reads a few atomics and the query: no log, no memory taken, no lock.
// Taking the hook out has to wait for those threads, and neither the script thread nor ViceHook's unload handler may
// wait: a thread of its own does it and holds this module until it is done, as Surface Grip's listener does.
#include "underwater.h"
#if !defined(KEROSENE_NO_VEHICLE_AUDIO)
#include <algorithm>
#include <cmath>

namespace vehicles { bool drivetrainSupported(uint64_t model); }  // a road vehicle: no boat, aircraft or trailer

namespace underwater {
namespace {
constexpr uintptr_t kAsk = 0x000B47E0;
constexpr uint8_t kAskStart[27] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81,
                                   0xEC, 0x78, 0x01, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00};
constexpr uint64_t kModelDimensions = 0x2FAB58182347222Aull;  // GET_MODEL_DIMENSIONS
constexpr float kLetGo = 80.f;  // on foot this far from the vehicle, the water has it again
constexpr float kNone = -1.0e8f, kFar = 1.0e8f, kUp[4] = {0.f, 0.f, 1.f, 0.f}, kStill[4] = {0.f, 0.f, 0.f, 0.f};

// ---- what the game's threads read
using AskFn = char (*)(void* query, void* result);
std::atomic<AskFn> g_original{nullptr};  // the game's own function (the hook's way to it)
std::atomic<int> g_inside{0};
std::atomic<uintptr_t> g_car{0};         // the vehicle kept dry; 0: nothing is answered here
std::atomic<bool> g_seated{false};
std::atomic<uint32_t> g_stamp{0};        // odd while the vehicle's place below is being written
std::atomic<float> g_x{0}, g_y{0}, g_z{0}, g_reach2{0};
std::atomic<uint32_t> g_byOwner{0}, g_byPlace{0};

// What the question says: 0 nothing this code can read (the game's own business), 1 whose it is, 2 its first place too.
int asked(const uint8_t* q, uintptr_t* owner, float* place) {
    volatile int got = 0;
    __try {
        uint32_t n = 0;
        std::memcpy(&n, q + 0x48, sizeof n);
        if (n <= 64) {  // nothing the game asks has more places
            std::memcpy(owner, q + 0x18, sizeof *owner);
            got = 1;
            const uint8_t* at = q;
            if (n >= 1) std::memcpy(&at, q + 0x40, sizeof at);
            if (at) {
                std::memcpy(place, at, 3 * sizeof(float));
                got = 2;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return got;
}

// Is this question about your vehicle?
bool mine(const uint8_t* q) {
    const uintptr_t car = g_car.load(std::memory_order_relaxed);
    if (!car) return false;
    uintptr_t owner = 0;
    float p[3] = {};
    const int got = asked(q, &owner, p);
    if (!got) return false;
    if ((owner & ~uintptr_t(0xF)) == car) {
        g_byOwner.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // A place inside the vehicle while you sit in it: you in your seat, and what the game asks for the vehicle without
    // naming it. Out of it you swim, as always.
    if (got < 2 || !g_seated.load(std::memory_order_relaxed)) return false;
    float x = 0.f, y = 0.f, z = 0.f;
    bool whole = false;  // the three as the script thread wrote them together, never half of a new place
    for (int tries = 0; tries < 4 && !whole; ++tries) {
        const uint32_t before = g_stamp.load();
        x = g_x.load(), y = g_y.load(), z = g_z.load();
        whole = !(before & 1) && g_stamp.load() == before;
    }
    if (!whole) return false;
    const float dx = p[0] - x, dy = p[1] - y, dz = p[2] - z;
    if (!(dx * dx + dy * dy + dz * dz <= g_reach2.load(std::memory_order_relaxed))) return false;
    g_byPlace.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The game's own "no water here" answer.
void noWater(const uint8_t* q, const uint8_t* r) {
    __try {
        uint32_t n = 0;
        std::memcpy(&n, q + 0x48, sizeof n);
        if (n < 1) n = 1;
        uint8_t* out[11];
        std::memcpy(out, r, sizeof out);
        if (out[6]) std::memcpy(out[6], &kFar, 4);
        if (out[1]) std::memcpy(out[1], &kNone, 4);
        for (uint32_t i = 0; i < n; ++i) {
            if (out[0]) std::memcpy(out[0] + i * 4, &kNone, 4);
            if (out[2]) std::memcpy(out[2] + i * 4, &kNone, 4);
            if (out[8]) std::memcpy(out[8] + i * 16, kUp, 16);
            if (out[9]) std::memcpy(out[9] + i * 16, kStill, 16);
            if (out[10]) std::memcpy(out[10] + i * 16, kStill, 16);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Runs on the game's threads, in place of the start of its function.
char ask(void* query, void* result) {
    g_inside.fetch_add(1, std::memory_order_acq_rel);
    char answer = 0;
    const AskFn original = g_original.load(std::memory_order_acquire);
    if (query && result && mine(static_cast<const uint8_t*>(query)))
        noWater(static_cast<const uint8_t*>(query), static_cast<const uint8_t*>(result));
    else if (original)
        answer = original(query, result);
    g_inside.fetch_sub(1, std::memory_order_acq_rel);
    return answer;
}

// ---- the menu's side (the script thread)
safetyhook::InlineHook g_hook;       // the script thread's; the leaving thread's while g_leaving
bool g_hooked = false;
std::atomic<bool> g_leaving{false};  // the hook is being taken out: nothing is put in meanwhile
Vehicle g_veh, g_asked;  // the one kept dry; the one last looked up
uintptr_t g_addr = 0;
bool g_wasSeated = false;
double g_look = 0, g_resolve = 0;

bool compatible() {
    const uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!base || getGameVersion() != KEROSENE_GAME_BUILD) return false;
    bool same = false;
    __try {
        same = !std::memcmp(reinterpret_cast<const void*>(base + kAsk), kAskStart, sizeof kAskStart);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return same;
}

// Where the game keeps this vehicle, through its own resolver (vehmods.cpp); 0 when it gives none.
uintptr_t addressOf(const Vehicle& v) {
    vmods::Info info;
    return vmods::inspect(v, &info) ? uintptr_t(info.vehicle) : 0;
}

void letGo() {
    g_car.store(0, std::memory_order_relaxed);
    g_seated.store(false, std::memory_order_relaxed);
    g_addr = 0;
    g_veh = Vehicle{};
}

// The game's bytes back, then the hook's memory once the last game thread has left it. With CANWAIT (the leaving
// thread, which holds the module) that is waited for however long it takes.
void takeOut(bool canWait) {
    (void)g_hook.disable();  // the game's own bytes again: no thread comes in any more
    for (int waited = 0; g_inside.load(std::memory_order_acquire) > 0 && (canWait || waited < 200); ++waited) Sleep(1);
    Sleep(2);  // a thread between its last line here and its return
    if (g_inside.load(std::memory_order_acquire) > 0) {
        new safetyhook::InlineHook(std::move(g_hook));  // still in use: the way back it needs is kept for good
    } else {
        g_hook = {};
        g_original.store(nullptr, std::memory_order_release);
    }
    g_leaving.store(false, std::memory_order_release);
}
DWORD WINAPI leave(void* self) {
    takeOut(true);
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
    return 0;
}

// Also ViceHook's unload handler: it returns at once, the waiting is the leaving thread's.
void hookOut() {
    letGo();
    g_asked = Vehicle{};
    g_wasSeated = false;  // the next start looks the vehicle up at once
    if (!g_hooked) return;
    g_hooked = false;
    g_leaving.store(true, std::memory_order_release);
    util::log("Drive Underwater: off, the game's water code gets its own start back. Answered here: %u for the vehicle, %u for places in it",
              g_byOwner.load(), g_byPlace.load());
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&leave), &self)) {
        if (HANDLE h = CreateThread(nullptr, 0, leave, self, 0, nullptr)) {
            CloseHandle(h);
            return;
        }
        FreeLibrary(self);
    }
    takeOut(false);  // no thread to be had: here, for a fifth of a second at most
}

bool hookIn() {
    if (!compatible()) return false;
    // Without ViceHook's unload handler nothing could take the hook out before a reload: then it isn't put in.
    static const bool s_unloadHandler = util::onPluginUnload(&hookOut);
    if (!s_unloadHandler) return false;
    const uintptr_t at = reinterpret_cast<uintptr_t>(getGameBase()) + kAsk;
    g_hook = safetyhook::create_inline(reinterpret_cast<void*>(at), reinterpret_cast<void*>(&ask), safetyhook::InlineHook::StartDisabled);
    if (!g_hook) return false;
    g_original.store(g_hook.original<AskFn>(), std::memory_order_release);
    if (!g_original.load() || !g_hook.enable()) {
        g_hook = {};
        g_original.store(nullptr, std::memory_order_release);
        return false;
    }
    g_hooked = true;
    g_byOwner.store(0);
    g_byPlace.store(0);
    util::log("Drive Underwater: on, the game's water question at %p passes through Kerosene", reinterpret_cast<void*>(at));
    return true;
}

// A new vehicle under you: road vehicles only, and one the game's own resolver finds.
void take(const Vehicle& v, uintptr_t addr) {
    letGo();
    const uint64_t model = game::modelOf(v);
    if (!addr || !vehicles::drivetrainSupported(model)) return;
    alignas(16) float mn[8] = {}, mx[8] = {};
    if (game::nativeOk(kModelDimensions))
        vh::invoke<void>(kModelDimensions, model, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const float w = mx[0] - mn[0], l = mx[1] - mn[1], h = mx[2] - mn[2];
    float reach = 3.5f;  // a usual car, when the game gives no size
    if (std::isfinite(w) && std::isfinite(l) && std::isfinite(h) && w > 0.3f && w < 15.f && l > 0.5f && l < 40.f && h > 0.3f && h < 25.f)
        reach = std::clamp(0.5f * std::sqrt(w * w + l * l + h * h) + 1.f, 2.f, 12.f);  // half its diagonal and 1 m
    g_reach2.store(reach * reach, std::memory_order_relaxed);
    g_veh = v;
    g_addr = addr;
}

// The vehicle's place, for the game's threads: the three numbers change together (g_stamp is odd meanwhile).
void place(const Vector3& p) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return;
    g_stamp.fetch_add(1);
    g_x.store(p.x);
    g_y.store(p.y);
    g_z.store(p.z);
    g_stamp.fetch_add(1);
}
}  // namespace

bool usable() { return g_hooked || g_leaving.load(std::memory_order_acquire) || compatible(); }

bool tick(bool on, double now) {
    if (!on) {
        if (g_hooked) hookOut();
        return true;
    }
    if (!g_hooked) {
        if (g_leaving.load(std::memory_order_acquire)) return true;  // just switched off: in again once that is done
        if (!hookIn()) return false;
    }
    const Vehicle v = game::vehicle();
    const bool seated = v.valid() && game::driverSeat();
    if (seated) {
        // Looked up when you get in or change vehicles, and again every 2 seconds: vehmods' look is a full inspection.
        if (!g_wasSeated || v != g_asked || now >= g_look) {
            g_look = now + 2.0;
            g_asked = v;
            const uintptr_t addr = addressOf(v);
            if (!addr || addr != g_addr) take(v, addr);
        }
        if (g_addr) {
            place(game::coords(v));
            g_seated.store(true, std::memory_order_relaxed);
            g_car.store(g_addr, std::memory_order_relaxed);
        }
    } else {
        // On foot the vehicle stays dry while it is there and you are near it: it is still where you left it, and still
        // starts, when you get back in on the sea bed.
        g_seated.store(false, std::memory_order_relaxed);
        if (g_addr && now >= g_look) {
            g_look = now + 0.5;
            const bool again = now >= g_resolve;
            if (again) g_resolve = now + 2.0;
            if (!game::exists(g_veh) || (again && addressOf(g_veh) != g_addr)) {
                letGo();
            } else {
                const Vector3 c = game::coords(g_veh), me = game::coords(game::me());
                const float dx = c.x - me.x, dy = c.y - me.y, dz = c.z - me.z;
                if (!(dx * dx + dy * dy + dz * dz <= kLetGo * kLetGo)) letGo();
                else place(c);
            }
        }
    }
    g_wasSeated = seated;
    return true;
}

void cancel() { hookOut(); }
}  // namespace underwater
#endif
