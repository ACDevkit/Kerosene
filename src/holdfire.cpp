// Kerosene - Hold to Keep Firing and Fast Reloads (Weapons > Bullets & Gun Modes). 0.15.1.
//
// Hold to Keep Firing: item + 0x74 is the flags of a gun's item, a bit set. With bit 1 (GTA V calls it Automatic) the
// game doesn't wait for the fire animation before the next shot, so a single-shot gun keeps firing while you hold. Read
// in the game file (1.0.2.1). The item is the one No Spread finds (the lookup at RVA 0x0081790), with its own hash at
// +0x20.
//
// The flags belong to a kind of gun, whoever holds one, so only the kind in your hands is changed, one at a time. It gets
// the game's own back when you change guns, when the row goes off and before Kerosene unloads (after a reload our flag
// would pass for the game's). Only that one bit is changed, and each write is a compare-and-swap of the flags just read.
//
// Fast Reloads is ped flag 424, PCF_DisableReloadMultiplier in the game's own list of flags, as Menyoo sets it (MIT,
// release/THIRD-PARTY.txt). The row is off on a ViceHook that doesn't say when it unloads Kerosene: taking the flag back
// needs natives, and shutdown() has none.
#include "kerosene.h"

#include <cstring>

namespace holdfire {
std::function<uintptr_t(uint32_t)> simItem;
namespace {
constexpr uintptr_t kItemFn = 0x0081790, kHash = 0x20, kFlags = 0x74;  // in the image, in an item
constexpr uint32_t kAutomatic = 1u << 1;
constexpr int kFastReload = 424;

bool g_hold = false, g_fast = false;
double g_next = 0;
uint32_t g_odd = 0;  // the last gun left alone (logged once)

struct Gun {  // the gun in your hands, while Hold to Keep Firing is on
    uint32_t weapon = 0;
    uintptr_t item = 0;
    bool automatic = false;  // Kerosene set the flag
};
Gun g_gun;
Ped g_reloader;  // the ped that has Kerosene's reload flag

// ---- memory access: guarded in the game (no C++ objects in these functions: SEH rules), plain in the simulator ------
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
bool swap32(uintptr_t at, uint32_t from, uint32_t to) {
    bool ok = false;
    __try {
        ok = uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), LONG(to), LONG(from))) == from;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return ok;
}
bool supported() { return getGameVersion() == KEROSENE_GAME_BUILD && getGameBase(); }
uintptr_t itemOf(uint32_t weapon) {
    if (!supported()) return 0;
    const uintptr_t fn = reinterpret_cast<uintptr_t>(getGameBase()) + kItemFn;
    uintptr_t item = 0;
    __try {
        item = reinterpret_cast<uintptr_t (*)(uint32_t)>(fn)(weapon);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return item;
}
#else
bool peek(uintptr_t at, void* out, size_t n) { memcpy(out, reinterpret_cast<const void*>(at), n); return true; }
bool swap32(uintptr_t at, uint32_t from, uint32_t to) {
    return __sync_bool_compare_and_swap(reinterpret_cast<volatile uint32_t*>(at), from, to);
}
bool supported() { return simItem != nullptr; }
uintptr_t itemOf(uint32_t weapon) { return simItem ? simItem(weapon) : 0; }
#endif

// Weapon w's item is (still) at this address: checked before every write.
bool isItem(uintptr_t item, uint32_t w) {
    uint32_t hash = 0;
    return item >= 0x10000 && peek(item + kHash, &hash, 4) && hash == w;
}
void setAutomatic(bool on) {
    uint32_t flags = 0;
    if (!on && !g_gun.automatic) return;  // an automatic of the game's stays one
    if (!isItem(g_gun.item, g_gun.weapon) || !peek(g_gun.item + kFlags, &flags, 4)) return;
    const uint32_t want = on ? flags | kAutomatic : flags & ~kAutomatic;
    if (want != flags && !swap32(g_gun.item + kFlags, flags, want)) return;
    g_gun.automatic = on && (g_gun.automatic || want != flags);
}
bool gunBack() {  // false: the game wrote the flags just then, each time. The gun is kept, and the next tick tries again
    for (int i = 0; i < 3 && g_gun.automatic; ++i) setAutomatic(false);
    if (g_gun.automatic && isItem(g_gun.item, g_gun.weapon)) return false;
    g_gun = Gun{};
    return true;
}
// The gun in your hands (0: none, or the row is off) keeps firing.
void apply(uint32_t w) {
    if (w != g_gun.weapon || (w && !isItem(g_gun.item, w))) {
        if (!gunBack() || !w) return;
        const uintptr_t item = itemOf(w);
        if (!isItem(item, w)) {
            if (w != g_odd) util::log("hold to keep firing: weapon 0x%08X left alone: its item isn't what's expected", w);
            g_odd = w;
            return;
        }
        g_gun.weapon = w;
        g_gun.item = item;
    }
    if (w) setAutomatic(true);
}

void reloadsBack() {
    if (game::exists(g_reloader)) PED::SET_PED_CONFIG_FLAG(g_reloader, kFastReload, FALSE);
    g_reloader = Ped{};
}
void reloads(const Ped& me) {
    if (g_reloader.valid() && (!g_fast || g_reloader != me)) reloadsBack();
    if (!g_fast || !game::exists(me) || PED::GET_PED_CONFIG_FLAG(me, kFastReload)) return;  // set already: ours, or the game's
    PED::SET_PED_CONFIG_FLAG(me, kFastReload, TRUE);
    g_reloader = me;
}

void allBack() {
    gunBack();
    reloadsBack();
}
void switched(bool* on, const char* row) {
    if (!*on || supported()) return;
    *on = false;
    util::notify("%s: not available in this game build", i18n::tr(row).c_str());
}
}  // namespace

void rows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&allBack);
    m.toggle("Hold to Keep Firing", &g_hold, "A pistol, shotgun or other single-shot gun keeps firing while you hold the "
             "trigger. Enemies with the same gun get it too. Off, or with another gun in your hands, it's single-shot again.",
             [] { switched(&g_hold, "Hold to Keep Firing"); })
        .markNew("0.15.1");
    m.toggle("Fast Reloads", &g_fast, "The game doesn't slow your reloads down any more (its own switch for that, on your "
             "character). Off sets it back.", [] { switched(&g_fast, "Fast Reloads"); })
        .exp()
        .markNew("0.15.1")
        .offIf(s_unloadHandler ? std::string() : wine::scripts(i18n::tr("Your ViceHook.dll is missing a part this needs: close "
               "the game and run install.bat from the newest Kerosene zip.")));
}

void tick(double now) {
    if (now < g_next) return;
    g_next = now + 0.25;
    const Ped me = game::me();
    reloads(me);
    const uint32_t w = g_hold && me.valid() ? engine::weapon::held(toHandle(me)) : 0;
    apply(engine::weapon::isGun(w) ? w : 0);
}
void reset() {
    g_hold = g_fast = false;
    allBack();
}
void shutdown() { gunBack(); }
}  // namespace holdfire
