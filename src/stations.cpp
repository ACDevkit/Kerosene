// Kerosene - Unlock Radio Stations (Vehicle). 0.15.1.
//
// The game keeps two of its car radio stations off your dial: The Vault Radio is locked until you scan its poster, and
// Thrillbilly Mud Club Radio is hidden except around the club. This opens both.
//
// Read in the game file (1.0.2.1) and in the running game's list of stations:
//
//   image + 0x0AB5CDF8  the radio: +0x40 its stations (up to 256 pointers), +0x840 how many, +0x978 set: count again
//                       which ones are on your dial.
//   station + 0x360     its settings: +8 its name's hash, +1 its flags, a dword. The count leaves a station out while it's
//                       locked, (flags & 0x0C) == 0x04, or hidden, (flags & 0x30) == 0x10.
//
// The game's scripts open and lock a station with the two natives below, by its name's hash; they do nothing when there's
// no such station. No native hides one: the game's own function for that is called, once its bytes are checked. It only
// changes those two bits and asks for the new count. The other hidden ones (117 of the 141) are feeds without a name, for
// shops, bars and phones: left alone.
#include "kerosene.h"

#include <cstring>
#include <functional>

namespace stations {
uintptr_t simRadio = 0;                                      // the simulator's radio, 0: another game build
std::function<void(uintptr_t settings, bool hide)> simHide;  // and its function that hides a station
namespace {
constexpr uint64_t kOpen = 0xEE3CB3E2D33ED8E3ull, kLock = 0x4F4A39ADD16BF546ull;  // (the station's name, a hash)
constexpr uintptr_t kRadio = 0x0AB5CDF8, kHide = 0x02460AF0;
// The whole function (settings, hide). Its last lines have the radio's address: mov rax,[kRadio] / mov byte [rax+0x978],1.
constexpr uint8_t kHideCode[] = {0x8B, 0x41, 0x01, 0x41, 0x89, 0xC0, 0x41, 0x83, 0xE0, 0x30, 0x84, 0xD2, 0x74,
                                 0x06, 0x45, 0x85, 0xC0, 0x74, 0x0C, 0xC3, 0x41, 0x83, 0xF8, 0x10, 0x75, 0xF9,
                                 0x83, 0xE0, 0xCF, 0xEB, 0x03, 0x83, 0xC8, 0x10, 0x89, 0x41, 0x01, 0x48, 0x8B,
                                 0x05, 0xDC, 0xC2, 0x6F, 0x08, 0xC6, 0x80, 0x78, 0x09, 0x00, 0x00, 0x01, 0xC3};
struct Station {
    uint32_t name;
    const char* label;
    bool hidden;  // off the dial because it's hidden, not locked
    bool opened;  // by this: closed again later
};
Station g_stations[] = {{0x914C61B6u, "The Vault Radio", false, false},
                        {0xFD094486u, "Thrillbilly Mud Club Radio", true, false}};
bool g_on = false;
double g_next = 0;

// ---- the game's memory and its function: guarded in the game (no C++ objects in these functions: SEH rules) ----------
#if defined(_WIN32) && defined(_MSC_VER)
uintptr_t image() { return reinterpret_cast<uintptr_t>(getGameBase()); }
bool peek(uintptr_t at, void* out, size_t n) {
    bool ok = false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(at), n);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}
void callHide(uintptr_t settings, bool hide) {
    __try {
        reinterpret_cast<void (*)(uintptr_t, uint8_t)>(image() + kHide)(settings, hide);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
bool codeKnown() {
    uint8_t code[sizeof kHideCode] = {};
    return getGameVersion() == KEROSENE_GAME_BUILD && image() && peek(image() + kHide, code, sizeof code) &&
           memcmp(code, kHideCode, sizeof code) == 0;
}
uintptr_t radioNow() {
    uintptr_t at = 0;
    return peek(image() + kRadio, &at, sizeof at) ? at : 0;
}
#else
bool peek(uintptr_t at, void* out, size_t n) { memcpy(out, reinterpret_cast<const void*>(at), n); return true; }
void callHide(uintptr_t settings, bool hide) { simHide(settings, hide); }
bool codeKnown() { return simRadio != 0; }
uintptr_t radioNow() { return simRadio; }
#endif

// The settings of the station with this name, 0 while the game hasn't got it.
uintptr_t find(uint32_t name) {
    const uintptr_t at = radioNow();
    uint32_t count = 0;
    if (!at || !peek(at + 0x840, &count, 4) || count > 256) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        uintptr_t station = 0, settings = 0;
        uint32_t hash = 0;
        if (peek(at + 0x40 + 8 * uintptr_t(i), &station, 8) && station && peek(station + 0x360, &settings, 8) && settings &&
            peek(settings + 8, &hash, 4) && hash == name)
            return settings;
    }
    return 0;
}
bool closed(const Station& s, uintptr_t settings) {
    uint32_t flags = 0;
    if (!settings || !peek(settings + 1, &flags, 4)) return false;
    return s.hidden ? (flags & 0x30) == 0x10 : (flags & 0x0C) == 0x04;
}
void set(const Station& s, uintptr_t settings, bool open) {
    if (s.hidden) callHide(settings, !open);
    else vh::invoke<void>(open ? kOpen : kLock, int(s.name));
}
// What was opened here is closed again. Also ViceHook's unload handler: the reloaded Kerosene opens it again.
void giveBack() {
    for (Station& s : g_stations) {
        const uintptr_t settings = s.opened ? find(s.name) : 0;
        if (settings && !closed(s, settings)) set(s, settings, false);
        s.opened = false;
    }
}
}  // namespace

bool& on() { return g_on; }
void switched() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);  // without it a reload would leave them open
    g_next = 0;
    if (!g_on) return giveBack();
    const bool known = codeKnown() && game::nativeOk(kOpen) && game::nativeOk(kLock);
    if (known && s_unloadHandler) return;
    g_on = false;
    if (!known) return util::notify("%s: not available in this game build", i18n::tr("Unlock Radio Stations").c_str());
    util::notify("%s", wine::scripts(i18n::tr("Your ViceHook.dll is missing a part this needs: "
                                              "close the game and run install.bat from the newest Kerosene zip.")).c_str());
}
void tick(double now) {
    if (!g_on || now < g_next) return;
    g_next = now + 2.0;  // again and again: the game hides the club's station when you leave the club
    for (Station& s : g_stations) {
        const uintptr_t settings = find(s.name);
        if (!closed(s, settings)) continue;
        set(s, settings, true);
        if (!s.opened)
            util::log("stations: %s was %s: %s", s.label, s.hidden ? "hidden" : "locked", closed(s, settings) ? "didn't open" : "open now");
        s.opened = true;
    }
}
void off() {
    g_on = false;
    giveBack();
}
}  // namespace stations
