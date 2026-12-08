// Kerosene - Fast Run: the run multiplier on the player's movement component.
//
// Method from "worldsmith by worldsmithh" (https://github.com/worldsmithh/WorldSmithTrainerVI, GPL-3.0-or-later,
// core/src/toggles.rs run_slot / run_tick / restore_run). GTA VI caps the move-rate natives at about +15-20% (the
// Player menu's Run Speed); its real run speed is a float at +0x1C0 of the ped's movement component (component 51),
// which the game's own getter at RVA 0x04DA6540 returns for a ped id (the u32 at ped+0x9C). Worldsmith holds it at
// 1.5 and puts back the game's own value when switched off. The addresses, the code bytes and the offset are its
// findings; this C++ is Kerosene's own.
//
// What keeps it from hurting anything (as wallet.cpp):
//  - nothing is called unless the image has build 1.0.2.1's timestamp and size and both game functions used start
//    with the bytes recorded for them;
//  - every raw read, write and call into the game is under SEH, and a fault switches the feature off for the session;
//  - only a committed, writable page is written, and the value there must already look like a run multiplier.
#include "kerosene.h"

#include <cstring>

namespace fastrun {

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kInfoRva = 0x0AB56E38;              // the local player's physical entity; +0x9C is its ped handle
constexpr uint64_t kHandleOff = 0x9C;
constexpr uint64_t kEntityFromHandleRva = 0x050AB0D0;  // entity* (uint32 handle)
constexpr uint64_t kComponentRva = 0x04DA6540;         // component 51* (uint32 ped id): the movement component
constexpr uint64_t kRunOff = 0x1C0;                    // float: run multiplier (1.0 stock)

struct Sig { uint64_t rva; uint8_t n; uint8_t b[12]; };
const Sig kSigs[] = {
    {kComponentRva, 8, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D}},
    {kEntityFromHandleRva, 12, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
};

using EntityFn = uint64_t(__fastcall*)(uint32_t handle);
using ComponentFn = uint64_t(__fastcall*)(uint32_t id);

uint64_t g_base = 0;
int g_state = 0;  // 0 not checked, 1 usable, -1 not usable
std::string g_why;
uint64_t g_heldAt = 0;  // the slot written, and the game's own value there before
float g_heldWas = 1.0f;
uint32_t g_heldId = 0;   // the ped id the held slot belongs to (to ask the game whether it still does)
float g_written = 0;     // the multiplier last written there
uint64_t g_rejected = 0; // a slot whose value looked wrong (logged once)
double g_next = 0;

bool pageOk(uint64_t p, size_t n, bool write) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    const DWORD rw = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & (write ? rw : 0xEE)))
            return false;
    return true;
}
bool peek(uint64_t p, void* out, size_t n) {
    if (!pageOk(p, n, false)) return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !peek(g_base + 0x3C, &pe, 4) || pe < 0x40 || pe > 0x1000 || !peek(g_base + pe + 8, &stamp, 4) ||
        !peek(g_base + pe + 0x18 + 0x38, &size, 4)) {
        g_why = "the game image can't be read";
        return false;
    }
    if (stamp != KEROSENE_GAME_BUILD || size != kImageSize) {
        g_why = util::fmt("needs game build 1.0.2.1 (this one is %08X)", stamp);
        return false;
    }
    for (const Sig& s : kSigs) {
        uint8_t now[12] = {};
        if (!peek(g_base + s.rva, now, s.n) || memcmp(now, s.b, s.n) != 0) {
            g_why = util::fmt("the game's code at %08X isn't the expected one", uint32_t(s.rva));
            util::log("fastrun: locked: the bytes at RVA %08X don't match", uint32_t(s.rva));
            return false;
        }
    }
    g_state = 1;
    return true;
}

// The ped id and run multiplier address of the player character now (0: none). No C++ objects here (SEH rules).
bool guardedSlot(uint32_t* idOut, uint64_t* out) {
    *out = 0;
    *idOut = 0;
    __try {
        const uint64_t info = *reinterpret_cast<const uint64_t*>(g_base + kInfoRva);
        if (info < 0x10000) return true;
        const uint32_t handle = *reinterpret_cast<const uint32_t*>(info + kHandleOff);
        if (!handle) return true;
        const uint64_t ped = reinterpret_cast<EntityFn>(g_base + kEntityFromHandleRva)(handle);
        if (ped < 0x10000) return true;
        const uint32_t id = *reinterpret_cast<const uint32_t*>(ped + kHandleOff);
        const uint64_t comp = reinterpret_cast<ComponentFn>(g_base + kComponentRva)(id);
        if (comp >= 0x10000) { *out = comp + kRunOff; *idOut = id; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The run multiplier address the game gives for a ped id now (0: none, e.g. that ped is gone).
bool guardedSlotOf(uint32_t id, uint64_t* out) {
    *out = 0;
    __try {
        const uint64_t comp = reinterpret_cast<ComponentFn>(g_base + kComponentRva)(id);
        if (comp >= 0x10000) *out = comp + kRunOff;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardedRead(uint64_t at, float* v) {
    __try { *v = *reinterpret_cast<const float*>(at); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedWrite(uint64_t at, float v) {
    __try { *reinterpret_cast<float*>(at) = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void fault(const char* what) {
    g_state = -1;
    g_why = "the game faulted; fast run is off until you restart";
    g_heldAt = 0;
    util::log("fastrun: fault in %s: switched off for this session", what);
}

uint64_t slot(uint32_t* id) {
    uint64_t at = 0;
    if (!guardedSlot(id, &at)) { fault("the component lookup"); return 0; }
    return at && pageOk(at, 4, true) ? at : 0;
}

// Give the held slot its own value back: only if the game still says it is that ped's run multiplier, and it
// still holds what Kerosene wrote (whichever character is played now: a switch-away is put back too).
void restore() {
    if (!g_heldAt || g_state <= 0) { g_heldAt = 0; return; }
    uint64_t now = 0;
    float cur = 0;
    if (!guardedSlotOf(g_heldId, &now)) return fault("the restore lookup");
    if (now == g_heldAt && pageOk(g_heldAt, 4, true) && guardedRead(g_heldAt, &cur) && cur == g_written &&
        !guardedWrite(g_heldAt, std::max(0.0f, std::min(2.0f, g_heldWas))))
        return fault("the restore");
    g_heldAt = 0;
}

bool ours(float v) {  // a value Kerosene writes: met on a slot not held now, it is left over from an earlier hold
    for (float m : {1.25f, 1.5f, 2.0f}) if (v == m) return true;
    return false;
}
}  // namespace

bool supported(std::string* why) {
    const bool ok = check();
    if (why) *why = ok ? "" : g_why;
    return ok;
}

void tick(double now, float mult) {
    if (now < g_next) return;
    g_next = now + 1.0;  // as worldsmith: once a second
    if (mult <= 0.0f) return restore();
    if (!check()) return;
    uint32_t id = 0;
    const uint64_t at = slot(&id);
    if (!at) return;
    float cur = 0;
    if (!guardedRead(at, &cur)) return fault("a read");
    if (at != g_heldAt) {  // a new character or a new component: the old one gets its value back, then this one's is kept
        if (!(cur > 0.0f && cur <= 3.0f)) {
            if (at != g_rejected) util::log("fastrun: unexpected run multiplier %.3f at %llX: not written", cur, (unsigned long long)at);
            g_rejected = at;
            return;
        }
        restore();
        if (g_state <= 0) return;
        g_heldAt = at;
        g_heldId = id;
        g_heldWas = ours(cur) ? 1.0f : cur;
    }
    if (cur != mult && !guardedWrite(at, mult)) return fault("a write");
    g_written = mult;
}

void off() { g_next = 0; restore(); }

#else
bool supported(std::string* why) { if (why) *why = "Windows build only"; return false; }
void tick(double, float) {}
void off() {}
#endif

}  // namespace fastrun
