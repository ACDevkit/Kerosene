// Kerosene - Night Vision and Heat Vision (0.15.1), on Creator & Freecam. Game build 1.0.2.1 only.
//
// The game's two natives alone give neither view. SET_NIGHTVISION's worker (0x143C248E0) starts a screen effect that the
// game ends again within seconds, and SET_SEETHROUGH's (0x143C236B0) only arms the heat picture: nothing glows in it until
// somebody is on the game's highlight layers. What else it takes was learned from how another trainer for this game does
// it (closed source: its program file was read, never run, and none of its code is here). Every place below was then read in the game's
// own file, and the code there is compared before anything is called or written.
//
// Night Vision: the game's picture modifier with the name hash 0x8074D52B, held at full strength in one of the 64 spare
// modifier slots of the game's time-cycle object (0x14AB468C0): a bit in the mask at +0x5298, the modifier's number at
// +0x52A0+4*slot, its strength at +0x53A0+4*slot. The game's own loop (0x140494E51) applies every slot whose bit is set.
// The modifier comes from the game's lookup (0x140494D20), its number from the game's list at +0x70. A free slot from 63
// down to 40 is taken. Only that slot is written, and only while it's free or Kerosene's. Off: its bit is cleared.
//
// Heat Vision: SET_SEETHROUGH, sent again when the game drops it. Twice a second the 32 nearest people and animals within
// 150 m go on the game's highlight layers, the living on layer 4, the dead on layer 5 (_ADD_ENTITY_TO_ENTITY_MASK), and
// off them again with strength 0 (_ADD_ENTITY_TO_ENTITY_MASK_WITH_INTENSITY) once they're gone or the row is off. Every
// frame the game gets the six layer weights (its function 0x1432ADBF0 takes them once a frame) and each layer in use its
// colour through the game's tint writer (0x1425D40F0; the manager from 0x149AAE570, the index is layer + 2): orange at 12
// for the living, violet at 4.5 for the dead. While it's on, entries 0, 5 and 14 of the game's table of 16-bit values at
// 0x148528110 hold the value of entry 11: that shows them through walls. Their own values go back when it's off.
// UI fiber.
#include "kerosene.h"

#include <cstring>
#include <vector>

namespace visions {
namespace {
constexpr uint64_t kNight = 0x2F40D851A5AE175Eull;         // SET_NIGHTVISION (BOOL)
constexpr uint64_t kHeat = 0xC9A1158E603136A2ull;          // SET_SEETHROUGH (BOOL)
constexpr uint64_t kHeatIs = 0x0B15CA92A2856813ull;        // GET_USINGSEETHROUGH
constexpr uint64_t kMark = 0xEACAFCDC3907E032ull;          // _ADD_ENTITY_TO_ENTITY_MASK (entity, layer)
constexpr uint64_t kMarkStrength = 0xCAC3F6CA6A721426ull;  // _ADD_ENTITY_TO_ENTITY_MASK_WITH_INTENSITY (entity, layer, strength)
constexpr uint64_t kDying = 0x7736AFC7CCE82124ull;         // IS_PED_DEAD_OR_DYING (ped, BOOL)
// RVAs in the 1.0.2.1 image.
constexpr uint32_t kTc = 0x0AB468C0, kTcFind = 0x00494D20, kTcLoop = 0x00494E60;
constexpr uint32_t kWeights = 0x032ADBF0, kTint = 0x025D40F0, kTintMgr = 0x09AAE570, kWalls = 0x08528110;
constexpr uint32_t kNightLook = 0x8074D52B;
constexpr int kHot = 4, kCold = 5;  // the highlight layers of the living and of the dead
struct Sig { uint32_t rva; uint8_t n; uint8_t b[20]; };
const Sig kSigs[] = {
    {kTcFind, 16, {0x56, 0x85, 0xD2, 0x0F, 0x84, 0x81, 0x00, 0x00, 0x00, 0x48, 0x63, 0x41, 0x68, 0x48, 0x85, 0xC0}},
    {kTcLoop, 7, {0x8B, 0x84, 0xB7, 0xA0, 0x52, 0x00, 0x00}},
    {kWeights, 16, {0x80, 0x3D, 0x4F, 0xA5, 0x27, 0x05, 0x00, 0x75, 0x1E, 0xC6, 0x05, 0x46, 0xA5, 0x27, 0x05, 0x01}},
    {kTint, 20, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0xFA, 0x09, 0x77, 0x77, 0x89, 0xD0, 0x48, 0x69, 0xC0, 0xA0, 0x08, 0x00, 0x00}},
};

bool g_night = false, g_heat = false;        // the rows
bool g_nightSet = false, g_heatSet = false;  // what the game has from here
int g_state = 0;                             // 0 not looked yet, 1 the game's code is the known one, -1 it isn't
uintptr_t g_base = 0;

// Night Vision
int g_lookIndex = -2;  // the modifier's number in the game's list; -2 not looked for yet, -1 not there
int g_lookSlot = -1;   // the spare slot it's in

// Heat Vision
struct Mark { Ped ped; int layer; bool seen; };
std::vector<Mark> g_marks;
bool g_hot = false, g_cold = false, g_walls = false;
uint16_t g_wallsOwn[3] = {};
double g_nextLook = 0, g_nextSwitch = 0;

// ---- guarded game access. No C++ objects live in these functions (SEH rules). ----
#if defined(_WIN32) && defined(_MSC_VER)
bool peek(uintptr_t at, void* out, size_t n) {
    bool ok = false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(at), n);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}
bool poke(uintptr_t at, const void* in, size_t n) {
    bool ok = false;
    __try {
        memcpy(reinterpret_cast<void*>(at), in, n);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}
uint64_t callFind(uintptr_t fn, uintptr_t object, uint32_t name) {
    uint64_t modifier = 0;
    __try {
        modifier = reinterpret_cast<uint64_t (*)(uintptr_t, uint32_t)>(fn)(object, name);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return modifier;
}
bool callWeights(uintptr_t fn, const float* six) {
    bool ok = false;
    __try {
        reinterpret_cast<void (*)(const float*)>(fn)(six);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}
bool callTint(uintptr_t fn, uint64_t manager, uint32_t index, const float* rgba, float strength) {
    bool ok = false;
    __try {
        reinterpret_cast<void (*)(uint64_t, uint32_t, const float*, float, float)>(fn)(manager, index, rgba, strength, 1.f);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}

#else  // the simulator, and builds that aren't MSVC: there is no game code to read or call
bool peek(uintptr_t, void*, size_t) { return false; }
bool poke(uintptr_t, const void*, size_t) { return false; }
uint64_t callFind(uintptr_t, uintptr_t, uint32_t) { return 0; }
bool callWeights(uintptr_t, const float*) { return false; }
bool callTint(uintptr_t, uint64_t, uint32_t, const float*, float) { return false; }
#endif

// Is this the game build whose code was read? Looked at once.
bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base || getGameVersion() != KEROSENE_GAME_BUILD) return false;
    for (const Sig& s : kSigs) {
        uint8_t now[20] = {};
        if (!peek(g_base + s.rva, now, s.n) || memcmp(now, s.b, s.n) != 0) {
            util::log("visions: off: the game's code at RVA %08X isn't the expected one", s.rva);
            return false;
        }
    }
    g_state = 1;
    return true;
}

// ---- Night Vision: the look in its spare slot ----
bool lookFind() {
    if (g_lookIndex != -2) return g_lookIndex >= 0;
    g_lookIndex = -1;
    const uintptr_t object = g_base + kTc;
    const uint64_t modifier = callFind(g_base + kTcFind, object, kNightLook);
    uint64_t list = 0;
    uint16_t count = 0;
    if (modifier < 0x10000 || !peek(object + 0x70, &list, 8) || list < 0x10000 || !peek(object + 0x90, &count, 2)) {
        util::log("visions: the game has no night-vision modifier, or no list of its modifiers");
        return false;
    }
    for (int i = 0; i < int(count) + 64 && i < 8192; ++i) {
        uint64_t p = 0;
        if (!peek(uintptr_t(list) + uintptr_t(i) * 8, &p, 8)) break;
        if (p != modifier) continue;
        g_lookIndex = i;
        return true;
    }
    util::log("visions: the night-vision modifier isn't in the game's list of %u", unsigned(count));
    return false;
}

// Every frame while Night Vision is on, and once with ON false to give the slot back.
void lookHold(bool on) {
    if (!on && g_lookSlot < 0) return;
    if (on && !lookFind()) return;
    const uintptr_t object = g_base + kTc;
    uint64_t mask = 0;
    if (!peek(object + 0x5298, &mask, 8)) return;
    int slot = g_lookSlot;
    int32_t number = -1;
    const bool mine = slot >= 0 && (mask >> slot & 1) && peek(object + 0x52A0 + uintptr_t(slot) * 4, &number, 4) && number == g_lookIndex;
    const float full = 1.f, none = 0.f;
    if (!on) {
        if (mine) {
            mask &= ~(1ull << slot);
            if (!poke(object + 0x5298, &mask, 8)) return;  // not given back: tick tries again while the row is off
            poke(object + 0x53A0 + uintptr_t(slot) * 4, &none, 4);
        }
        g_lookSlot = -1;
        return;
    }
    if (mine) {
        float strength = 0.f;
        if (peek(object + 0x53A0 + uintptr_t(slot) * 4, &strength, 4) && strength != full) poke(object + 0x53A0 + uintptr_t(slot) * 4, &full, 4);
        return;
    }
    if (slot < 0 || (mask >> slot & 1)) {  // none yet, or something else has ours now: a free one
        slot = -1;
        for (int s = 63; s >= 40 && slot < 0; --s)
            if (!(mask >> s & 1)) slot = s;
        if (slot < 0) return;  // all taken: next frame
    }
    const int32_t want = g_lookIndex;
    mask |= 1ull << slot;
    if (poke(object + 0x52A0 + uintptr_t(slot) * 4, &want, 4) && poke(object + 0x53A0 + uintptr_t(slot) * 4, &full, 4) && poke(object + 0x5298, &mask, 8))
        g_lookSlot = slot;
}

void nightOff() {
    if (game::nativeOk(kNight)) vh::invoke<void>(kNight, BOOL(FALSE));
    lookHold(false);
    g_nightSet = false;
}

// ---- Heat Vision ----
void unmark(const Mark& m) {
    if (game::exists(m.ped)) vh::invoke<void>(kMarkStrength, m.ped, m.layer, 0.f);
}

// Twice a second: who is around, and on which layer.
void look() {
    for (Mark& m : g_marks) m.seen = false;
    bool hot = false, cold = false;
    const Ped me = game::me();
    for (const Ped& p : game::nearbyPeds(150.f, 32)) {
        if (!p.valid() || p == me) continue;
        const int layer = vh::invoke<BOOL>(kDying, p, BOOL(TRUE)) ? kCold : kHot;
        (layer == kHot ? hot : cold) = true;
        Mark* have = nullptr;
        for (Mark& m : g_marks)
            if (m.ped == p) have = &m;
        if (have) {
            have->seen = true;
            if (have->layer == layer) continue;
            vh::invoke<void>(kMark, p, layer);  // died since: the other layer
            have->layer = layer;
        } else if (g_marks.size() < 256) {
            vh::invoke<void>(kMark, p, layer);
            g_marks.push_back({p, layer, true});
        }
    }
    for (size_t i = 0; i < g_marks.size();) {
        if (g_marks[i].seen) {
            ++i;
            continue;
        }
        unmark(g_marks[i]);
        g_marks.erase(g_marks.begin() + long(i));
    }
    g_hot = hot;
    g_cold = cold;
}

// Through walls: three entries of the game's table take the value of a fourth, and get their own back.
void walls(bool on) {
    if (on == g_walls) return;
    static const int kEntries[3] = {0, 5, 14};
    const uintptr_t table = g_base + kWalls;
    if (on) {
        uint16_t through = 0;
        if (!peek(table + 11 * 2, &through, 2)) return;
        for (int i = 0; i < 3; ++i)
            if (!peek(table + uintptr_t(kEntries[i]) * 2, &g_wallsOwn[i], 2)) return;
        for (int i = 0; i < 3; ++i) poke(table + uintptr_t(kEntries[i]) * 2, &through, 2);
    } else {
        bool back = true;
        for (int i = 0; i < 3; ++i) back = poke(table + uintptr_t(kEntries[i]) * 2, &g_wallsOwn[i], 2) && back;
        if (!back) return;  // not all given back: tick tries again while the row is off, and the game's own values are kept
    }
    g_walls = on;
}

// Every frame while Heat Vision is on.
void heatHold(double now) {
    if (now >= g_nextSwitch) {  // once a second: the game drops the switch at times
        g_nextSwitch = now + 1.0;
        if (game::nativeOk(kHeatIs) && !vh::invoke<BOOL>(kHeatIs)) vh::invoke<void>(kHeat, BOOL(TRUE));
    }
    walls(true);
    if (now >= g_nextLook) {
        g_nextLook = now + 0.5;
        look();
    }
    alignas(16) const float six[6] = {0.f, 0.f, 0.f, 0.f, g_hot ? 1.f : 0.f, g_cold ? 1.f : 0.f};
    callWeights(g_base + kWeights, six);
    uint64_t manager = 0;
    if (!peek(g_base + kTintMgr, &manager, 8) || manager < 0x10000) return;
    alignas(16) static const float kOrange[4] = {1.f, 0.58f, 0.04f, 1.f}, kViolet[4] = {0.3f, 0.15f, 0.6f, 1.f};
    for (int layer = kHot; layer <= kCold; ++layer) {
        if (!(layer == kHot ? g_hot : g_cold)) continue;
        const uint32_t index = uint32_t(layer + 2);
        int32_t entries = -1;  // the game takes 16 a frame for an index; it isn't asked for a 17th
        if (!peek(uintptr_t(manager) + index * 0x8A0 + 0x13A4, &entries, 4) || entries < 0 || entries > 15) continue;
        callTint(g_base + kTint, manager, index, layer == kHot ? kOrange : kViolet, layer == kHot ? 12.f : 4.5f);
    }
}

void heatOff() {
    if (game::nativeOk(kHeat)) vh::invoke<void>(kHeat, BOOL(FALSE));
    for (const Mark& m : g_marks) unmark(m);
    g_marks.clear();
    g_hot = g_cold = false;
    walls(false);
    g_heatSet = false;
}

// Also the unload handler: natives and memory only, nothing waits.
void giveBack() {
    if (g_nightSet) nightOff();
    if (g_heatSet) heatOff();
}

bool natives(std::initializer_list<uint64_t> all) {
    for (uint64_t n : all)
        if (!game::nativeOk(n)) return false;
    return true;
}
}  // namespace

void rows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    m.toggle("Night Vision", &g_night, "The game's own night-vision look, held on: the dark turns bright. Switches Heat Vision "
             "off. Off: the normal picture.", [] {
                 if (!g_night) return;
                 if (!natives({kNight})) {
                     g_night = false;
                     util::notify("%s: not available in this game build", i18n::tr("Night Vision").c_str());
                 } else if (!check()) {
                     g_night = false;
                     util::notify("Night Vision: needs game build 1.0.2.1");
                 } else {
                     g_heat = false;  // one view at a time
                 }
             })
        .noSave()
        .exp()
        .markNew("0.15.1")
        .toggle("Heat Vision", &g_heat, "The game's own heat view, with the people and animals around you glowing, also through "
                "walls: the living orange, the dead violet. Switches Night Vision off. Off: the normal picture.", [] {
                    if (!g_heat) return;
                    if (!natives({kHeat, kMark, kMarkStrength, kDying})) {
                        g_heat = false;
                        util::notify("%s: not available in this game build", i18n::tr("Heat Vision").c_str());
                    } else if (!check()) {
                        g_heat = false;
                        util::notify("Heat Vision: needs game build 1.0.2.1");
                    } else {
                        g_night = false;
                    }
                })
        .noSave()
        .exp()
        .markNew("0.15.1");
}

void tick(double now) {
    if (!g_night && !g_heat && !g_nightSet && !g_heatSet && g_lookSlot < 0 && !g_walls) return;
    // Switched on some other way than by its row: the same conditions, and the newer of two wins.
    if (g_night && (!check() || !natives({kNight}))) g_night = false;
    if (g_heat && (!check() || !natives({kHeat, kMark, kMarkStrength, kDying}))) g_heat = false;
    if (g_night && g_heat) (g_nightSet ? g_night : g_heat) = false;
    if (!g_night && g_nightSet) nightOff();  // off first, so the two never lie over each other
    if (!g_heat && g_heatSet) heatOff();
    if (!g_nightSet && g_lookSlot >= 0) lookHold(false);  // a give-back that couldn't read or write the game: again
    if (!g_heatSet && g_walls) walls(false);
    if (g_night && !g_nightSet) {
        if (g_lookIndex == -1) g_lookIndex = -2;  // not found the last time: one new look for each switching on
        vh::invoke<void>(kNight, BOOL(TRUE));  // once: what stays is the look
        g_nightSet = true;
    }
    if (g_heat && !g_heatSet) {
        vh::invoke<void>(kHeat, BOOL(TRUE));
        g_heatSet = true;
        g_nextLook = 0;
        g_nextSwitch = now + 1.0;
    }
    if (g_nightSet) lookHold(true);
    if (g_heatSet) heatHold(now);
}

void off() {
    g_night = g_heat = false;
    giveBack();
}
}  // namespace visions
