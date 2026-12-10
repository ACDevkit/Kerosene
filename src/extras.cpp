// Kerosene - criminal status, health regeneration, armour vest, weapons anywhere, nitrous, clean / filthy and
// auto-skip on fail.
//
// The native ids, their arguments and the order of the calls follow worldsmith by worldsmithh
// (https://github.com/worldsmithh/WorldSmithTrainerVI, GPL-3.0-or-later; core/src/wanted.rs, toggles.rs, mission.rs),
// see release/THIRD-PARTY.txt; this C++ is Kerosene's own. The rows go into the menus they belong to (Player, Weapons,
// Vehicle Options, Mission) through the *Rows() functions at the end. The toggles are remembered across restarts
// (persist.cpp) and re-applied each frame or twice a second.
#include "kerosene.h"

#include <cmath>
#include <cstring>

namespace extras {
namespace {

uint64_t f(float x) { uint32_t b; std::memcpy(&b, &x, 4); return b; }
float tof(uint64_t c) { const uint32_t b = uint32_t(c); float x; std::memcpy(&x, &b, 4); return x; }
bool b8(uint64_t c) { return (c & 0xFF) != 0; }
template <typename... A> uint64_t call(uint64_t id, A... a) { return vh::invoke<uint64_t>(id, a...); }
template <typename... A> void run(uint64_t id, A... a) { vh::invoke<void>(id, a...); }
uint64_t u(int64_t v) { return uint64_t(v); }

// ---- Player --------------------------------------------------------------------------------
bool g_regen = false, g_armed = false;
constexpr float kRegenMult = 8.0f;
constexpr uint32_t kVestMale = 0x63EEBFA8u, kVestFemale = 0xAA9DECEFu;  // the armour vest items (wardrobe catalog: armortorso)
double g_vestUntil = 0, g_vestNext = 0;

// Fast health regeneration. The GTA V-era player multiplier (SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER) did nothing in game
// here (2026-12-09). GTA VI also has a per-ped one (_SET_HEALTH_RECHARGE_MULTIPLIER), set too; and since neither is
// proven, Kerosene tops health up itself: 1.5 s after the last hit, 4% of max health every half second (empty to full in
// about 13 s), never while dead or dying.
constexpr uint64_t kPlayerRecharge = 0x14308F2177663DBBull, kPedRecharge = 0x57C5EAAF21E4E6F8ull;
constexpr double kRegenDelay = 1.5;
int g_lastHp = 0;
double g_regenAt = 0;
Ped g_regenPed;  // the ped given the 8x per-ped multiplier (set back to 1.0 when you switch away or turn it off)
void setRecharge(const Ped& p, float m) {
    run(kPlayerRecharge, u(game::player()), f(m));
    if (g_regenPed.valid() && g_regenPed != p && game::exists(g_regenPed)) run(kPedRecharge, g_regenPed, f(1.0f));  // switched away
    if (p.valid()) run(kPedRecharge, p, f(m));
    g_regenPed = m == 1.0f ? Ped{} : p;
}
void regenTick(const Ped& p, double now) {
    setRecharge(p, kRegenMult);
    const int hp = ENTITY::GET_ENTITY_HEALTH(p), max = PED::GET_PED_MAX_HEALTH(p);
    if (hp < g_lastHp) g_regenAt = now + kRegenDelay;  // just hit: wait, as the game's own regeneration does
    g_lastHp = hp;
    if (hp <= 0 || max <= 0 || hp >= max || now < g_regenAt || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return;
    const int next = std::min(max, hp + std::max(1, max / 25));
    ENTITY::SET_ENTITY_HEALTH(p, next, Entity{}, TRUE, TRUE);
    g_lastHp = next;
}

float zoneMax(const Ped& p, int z) { return tof(call(0x9B2B5774602469A3ull, p, u(z))); }
void refillArmour(const Ped& p) {
    run(0x3A50383585BB93AAull, p, uint64_t(util::joaat("standard_player_armour")));  // the player's armour profile
    for (int z : {1, 0, 2, 3, 4, 5}) run(0xC3357AF4A6E5DEC9ull, p, f(zoneMax(p, z)), u(z));
}
float totalArmour(const Ped& p) { return tof(call(0x6FC6758E4241EB7Cull, p)); }

// ---- Police: criminal status (the tier the law faction knows you by) ---------------------------
constexpr uint64_t kLaw = 0x11CA4541;
constexpr uint32_t kTiers[7] = {0, 0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
int g_crimeIdx = 0;
bool g_crimeLock = false;
int tierOf(const Ped& p) {
    const uint32_t h = uint32_t(call(0x1DF6322485C715F2ull, p, kLaw, p, uint64_t(1)));
    for (int i = 0; i < 7; ++i) if (kTiers[i] == h) return i;
    return 0;
}
void setTier(const Ped& p, int n) {
    run(0xD2E370F78B14A944ull, p, kLaw, uint64_t(0), uint64_t(0));  // clear the standing
    if (n > 0) run(0xBB220F6518A9D70Eull, p, kLaw, p, uint64_t(kTiers[n % 7]), uint64_t(1), uint64_t(1), f(-1.0f), uint64_t(0));
}

// ---- Mission: auto-skip when you fail -------------------------------------------------------
// Down or arrested arms it for 30 s; once the screen has faded out, the fail screen's skip button
// (INPUT_GAME_MENU_OPTION) is pressed in pulses until the screen fades back in or the window ends.
bool g_autoSkip = false;
double g_failAt = 0;
bool g_faded = false;
void failTick(const Ped& p) {
    const double now = util::now();
    const bool failing = b8(call(0x7736AFC7CCE82124ull, p, uint64_t(1))) || b8(call(0x9C3A7C8B37E7C516ull, p, uint64_t(1)));
    if (g_failAt != 0 && now - g_failAt > 30.0) { g_failAt = 0; g_faded = false; }
    if (g_failAt == 0) {
        if (failing) { g_failAt = now; util::log("extras: player down, auto-skip armed"); }
        return;
    }
    const bool fadedOut = b8(call(0x20D007B80AB8D37Full));
    if (!g_faded && fadedOut) g_faded = true;
    if (!g_faded) return;
    if (!fadedOut) { g_failAt = 0; g_faded = false; return; }  // the screen came back: the fail screen is gone
    const int t = int((now - g_failAt) * 1000.0) % 1000;
    if (t % 500 < 200) run(0x045C4FA1175DA798ull, uint64_t(t < 500 ? 0 : 2), uint64_t(0xFBD7B3E6u), f(1.0f));
}

// ---- Vehicle ---------------------------------------------------------------------------------
bool g_nitrous = false, g_clean = false;
constexpr uint32_t kNitrousKit = 0x587B20F4u;
const uint64_t kDirtLevels[4] = {0x116EA2F58A73CB9Full, 0x9B34CD75B2EA1B68ull, 0x5575CDEB38C8B5A0ull, 0x9042E078A5544F60ull};  // dirt, mud, interior, wet
void cleanCar(const Vehicle& v) {
    run(0x64F3F1110638A77Eull, v);  // all dirt
    run(0x28D1EA2EEAD34512ull, v);  // REMOVE_DECALS_FROM_VEHICLE
    for (uint64_t id : kDirtLevels) run(id, v, f(0.0f));
}
void filthyCar(const Vehicle& v) {
    for (uint64_t id : kDirtLevels) run(id, v, f(1.0f));
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(v, FALSE);
    run(0xB9B374CC2F030170ull, v, at, f(10.0f), uint64_t(0));  // dirt around it
}

double g_nextSlow = 0;
}  // namespace

void tick(double) {
    const Ped p = game::me();
    if (!p.valid()) return;
    const uint64_t player = u(game::player());
    const Vehicle v = game::vehicle();
    const double now = util::now();
    const bool slow = now >= g_nextSlow;
    if (slow) g_nextSlow = now + 0.5;

    if (g_regen && slow) regenTick(p, now);
    if (g_armed) {
        if (b8(call(0x1DCC2C16FEAFF6BFull, p, uint64_t(0)))) run(0xF3EC1BE581569450ull, p, uint64_t(0));
        run(0x2A060376D68F6D60ull, player, uint64_t(0));  // DISABLE_PLAYER_FIRING(player, false)
    }
    if (g_autoSkip) failTick(p);
    if (slow && g_crimeLock && tierOf(p) != g_crimeIdx) setTier(p, g_crimeIdx);

    if (g_vestUntil > 0 && now >= g_vestNext) {  // waiting for the vest to go on, then fill it
        g_vestNext = now + 0.25;
        if (zoneMax(p, 1) > 0) {
            g_vestUntil = 0;
            refillArmour(p);
            util::notify("Armour %.0f", totalArmour(p));
        } else if (now > g_vestUntil) {
            g_vestUntil = 0;
            util::notify("No armour: the vest didn't go on (Jason or Lucia only)");
        }
    }

    if (v.a != 0) {
        if (g_nitrous) {
            if (!b8(call(0xCAC43A3DF62352DDull, v))) run(0xF8D9720AB9633C40ull, v, uint64_t(kNitrousKit));
            run(0xF8608BD96BB7A1E7ull, v, f(1.0f));
        }
        if (g_clean && slow) cleanCar(v);
    }
}

void reset() {
    g_armed = g_autoSkip = g_crimeLock = g_nitrous = g_clean = false;
    if (g_regen) { g_regen = false; setRecharge(game::me(), 1.0f); }
}

void survivalRows(ui::Menu& m) {
    persist::bind("extras_regen", g_regen);
    m.toggle("Fast Health Regeneration", &g_regen, "Health refills by itself, fast: 1.5 s after the last hit, from empty to full in about "
             "13 s. Also sets the game's health recharge multipliers to 8x.",
             [] { if (!g_regen) setRecharge(game::me(), 1.0f); else g_lastHp = ENTITY::GET_ENTITY_HEALTH(game::me()); }).exp()
        .action("Armour Vest", "Puts the armour vest on (Jason or Lucia, through the Wardrobe) and fills every armour zone. "
                "Already wearing one: just refills it.", [] {
            const Ped p = game::me();
            if (!p.valid()) return util::notify("No player character right now");
            if (zoneMax(p, 1) > 0) { refillArmour(p); return util::notify("Armour %.0f", totalArmour(p)); }
            wardrobe::testWear(PED::IS_PED_MALE(p) ? kVestMale : kVestFemale);
            g_vestUntil = util::now() + 15.0;  // the wardrobe dresses in a queued job that can take a while
            g_vestNext = 0;
        }).exp();
}

void policeRows(ui::Menu& m) {
    persist::bind("extras_criminal_status", g_crimeIdx, 0, 6);
    persist::bind("extras_lock_criminal", g_crimeLock);
    std::vector<std::string> tiers = {"None"};
    for (int i = 1; i <= 6; ++i) tiers.push_back(util::fmt(i == 1 ? "%d star" : "%d stars", i));
    m.info("Criminal Status", "The tier the law knows you by, as the game reads it now.", [] { return util::fmt("%d", tierOf(game::me())); })
        .list("Set Criminal Status", &g_crimeIdx, tiers, "Sets the tier the law faction knows you by (suspect stars).",
              [] { setTier(game::me(), g_crimeIdx); util::notify("Criminal status %d (reads %d)", g_crimeIdx, tierOf(game::me())); }).exp()
        .toggle("Lock Criminal Status", &g_crimeLock, "Keeps the criminal status above, whatever you do.",
                [] { if (g_crimeLock) setTier(game::me(), g_crimeIdx); }).exp();
}

void weaponRows(ui::Menu& m) {
    persist::bind("extras_weapons_anywhere", g_armed);
    m.toggle("Weapons Anywhere", &g_armed, "Lets you pick and fire weapons where the game normally blocks them.").exp();
}

void vehicleRows(ui::Menu& m) {
    persist::bind("extras_nitrous", g_nitrous);
    persist::bind("extras_always_clean", g_clean);
    m.toggle("Nitrous", &g_nitrous, "Fits nitrous to the vehicle you're in and keeps it topped up.").exp()
        .toggle("Always Clean", &g_clean, "Keeps the vehicle you're in free of dirt, mud and decals.").exp()
        .action("Make It Filthy", "Covers the vehicle you're in with dirt and mud.", [] {
            const Vehicle v = game::vehicle();
            if (v.a == 0) return util::notify("Get in a vehicle first");
            if (g_clean) { g_clean = false; util::notify("Always Clean switched off"); }
            filthyCar(v);
            util::notify("As filthy as it gets");
        }).exp();
}

void missionRows(ui::Menu& m) {
    persist::bind("extras_auto_skip", g_autoSkip);
    m.toggle("Auto-Skip When You Fail", &g_autoSkip, "When you're wasted or busted on a mission, presses the fail screen's "
             "skip option for you.").exp();
}

}  // namespace extras
