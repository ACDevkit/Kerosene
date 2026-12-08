// Kerosene - WorldSmith Extras.
//
// Features whose method comes from "worldsmith by worldsmithh" (https://github.com/worldsmithh/WorldSmithTrainerVI,
// GPL-3.0-or-later; core/src/wanted.rs, character.rs, mission.rs, toggles.rs). The native ids, their arguments and
// the order of the calls are worldsmith's findings; this C++ is Kerosene's own. Not ported: worldsmith's Skip
// Checkpoint (it submits the mission script's own event from that script's thread, and ViceHook runs plugins on one
// fixed thread) and its armour vest request (an async outfit task from another thread): the vest goes on through
// Kerosene's wardrobe instead.
//
// Options are remembered across restarts (persist.cpp) and re-applied the way worldsmith does: each frame, or twice a second.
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
bool g_focus = false, g_regen = false, g_armed = false;
constexpr float kRegenMult = 8.0f;
constexpr uint32_t kVestMale = 0x63EEBFA8u, kVestFemale = 0xAA9DECEFu;  // the armour vest items (wardrobe catalog: armortorso)
double g_vestUntil = 0, g_vestNext = 0;

// Fast health regeneration. Worldsmith sets the GTA V-era player multiplier (SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER),
// which did nothing in game here (2026-12-09). GTA VI also has a per-ped one (_SET_HEALTH_RECHARGE_MULTIPLIER), set
// too; and since neither is proven, Kerosene tops health up itself: 1.5 s after the last hit, 4% of max health every
// half second (empty to full in about 13 s), never while dead or dying.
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
    const int hp = ENTITY::GET_ENTITY_HEALTH(p), max = PED::GET_PED_MAX_HEALTH(p);  // as worldsmith's heal
    if (hp < g_lastHp) g_regenAt = now + kRegenDelay;  // just hit: wait, as the game's own regeneration does
    g_lastHp = hp;
    if (hp <= 0 || max <= 0 || hp >= max || now < g_regenAt || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return;
    const int next = std::min(max, hp + std::max(1, max / 25));
    ENTITY::SET_ENTITY_HEALTH(p, next, Entity{}, TRUE, TRUE);  // worldsmith's heal passes 1, 1
    g_lastHp = next;
}

// Fast Run (fastrun.cpp): worldsmith holds 1.5.
const float kRunMults[] = {0.0f, 1.25f, 1.5f, 2.0f};
int g_runIdx = 0;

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

// ---- Story: Jason & Lucia's relationship -----------------------------------------------------
const char* const kStates[4] = {"Running on Empty", "Not So Hot", "Crazy in Love", "Hot Together"};
constexpr uint32_t kStateKeys[4] = {0x2948DE57u, 0x8D39A637u, 0x7B63028Au, 0xF1ACEF1Cu};
int g_bondIdx = 0;          // 0: the game decides; 1-4: held at kStates[idx - 1]
int g_bondWas = 0;          // the hold pickBond() last applied (0: none yet, e.g. a hold remembered from last time)
bool g_haveOrig = false;
float g_orig = 0;
int64_t stat(uint32_t key) { return int32_t(uint32_t(call(0x3BD829C2732F126Aull, uint64_t(key)))); }
bool flowFlag(uint32_t name) { return b8(call(0xD0D3FDB70A5FEE95ull, uint64_t(name))); }
int bondState() { return int(uint32_t(call(0x079CC8ACD422F8FDull)) % 4); }
float bondValue() { return tof(call(0x90E741FD01D39097ull)); }
std::string bondLabel() {
    if (b8(call(0xD91F18C8268DCF73ull))) return "Breakdown";
    const int s = bondState();
    if (s == 1 && flowFlag(util::joaat("flowchapter1complete"))) return "Partners in Crime";
    return kStates[s];
}
void forceBond(int s) {
    run(0x1801667A89FC9FD1ull);  // clear the upper bound
    run(0x415CCE4D7FD22084ull);  // and the lower one
    run(0xE511D254B392363Dull, u(stat(kStateKeys[s])), uint64_t(0));
    run(0x3F29BC097139E9E0ull, u(s));
}
void releaseBond() {  // put the story's bounds back and let the value pick the state
    if (!flowFlag(0xF5E93497u) && !flowFlag(0xFE86C6B5u)) run(0xB73A05ABFF4ED420ull, u(stat(0x6C5A40F2u)));
    if (!flowFlag(util::joaat("flowchapter2complete"))) run(0x2A5FB5EBF1CD7145ull, u(stat(0x403BB5C0u)));
    const float v = bondValue();
    int s = 0;
    for (int k = 1; k < 4; ++k) if (v >= float(stat(kStateKeys[k]))) ++s;
    run(0x3F29BC097139E9E0ull, u(s));
}
void pickBond() {
    int& was = g_bondWas;
    const int k = g_bondIdx;
    if (k != 0 && was == 0) { g_orig = bondValue(); g_haveOrig = true; }
    if (k == 0) {
        if (was != 0) {
            if (g_haveOrig) {
                run(0x1801667A89FC9FD1ull);
                run(0x415CCE4D7FD22084ull);
                run(0xE511D254B392363Dull, u(uint32_t(int32_t(std::lround(g_orig)))), uint64_t(0));
                g_haveOrig = false;
            }
            releaseBond();
        }
        was = 0;
        return util::notify("Relationship: the game decides (%s)", bondLabel().c_str());
    }
    was = k;
    forceBond(k - 1);
    util::notify("Relationship held at %s (reads %s)", kStates[k - 1], bondLabel().c_str());
}

// ---- Story: Jason's and Lucia's criminal profile ---------------------------------------------
// Worldsmith's character.rs (force_temper / pick_temper_for / tick). Each lead has a temper value (a float the
// game's story moves); the profile shown in game is the band it falls in (temper level 2 Psycho, 4 Violent,
// 5 Hardened, 7 Professional), and a condition (1-2 Psycho cracked, 3 Irredeemable) overrides it. Holding a
// profile clears the condition and walks the value in steps of 10 until the level is the one picked; the value
// that worked is kept for next time. Natural puts back the value and condition the game had before.
// Works by character, not by ped: Jason's profile can be held while you play Lucia.
constexpr uint32_t kLeads[2] = {0x257E5BACu, 0x2FE5AF54u};  // Jason, Lucia
const char* const kTempers[4] = {"Psycho", "Violent", "Hardened", "Professional"};
constexpr int kTemperLevels[4] = {2, 4, 5, 7};
float g_temperTarget[4] = {-86.0f, -56.0f, -26.0f, 4.0f};
int g_temper[2] = {0, 0};          // 0: Natural; 1-4: held at kTempers[k - 1]
bool g_temperHave[2] = {false, false};
float g_temperOrig[2] = {0, 0};    // the game's value and condition before the first hold
int g_temperOrigCond[2] = {0, 0};

int temperLevel(int c) { return int32_t(uint32_t(call(0x6FD083FFCF8D1155ull, uint64_t(kLeads[c])))); }
int temperCond(int c) { return int32_t(uint32_t(call(0x8E7E5529D775CC9Full, uint64_t(kLeads[c])))); }
float temperValue(int c) { return tof(call(0xDBC5FD94E329B1B7ull, uint64_t(kLeads[c]))); }
void setTemperValue(int c, float v) { run(0x4FA3A918D3A62600ull, uint64_t(kLeads[c]), f(v)); }
void setTemperCond(int c, int cond) { run(0xB99BA0E3611EFFBBull, uint64_t(kLeads[c]), u(cond)); }

const char* temperLabel(int c) {
    const int cond = temperCond(c);
    if (cond == 3) return "Irredeemable";
    if (cond == 1 || cond == 2) return "Psycho (cracked)";
    const int lv = temperLevel(c);
    for (int k = 0; k < 4; ++k) if (kTemperLevels[k] == lv) return kTempers[k];
    return "none";
}

int forceTemper(int c, int k) {
    if (temperCond(c) != 0) setTemperCond(c, 0);
    float v = g_temperTarget[k];
    int lv = 6;
    for (int i = 0; i < 60; ++i) {
        setTemperValue(c, v);
        lv = temperLevel(c);
        int r = -1;
        for (int j = 0; j < 4; ++j) if (kTemperLevels[j] == lv) r = j;
        if (r < 0) break;
        if (r == k) { g_temperTarget[k] = v; break; }
        v += r > k ? -10.0f : 10.0f;
    }
    return lv;
}

void keepTemperOrig(int c) {
    if (g_temperHave[c]) return;
    g_temperOrig[c] = temperValue(c);
    g_temperOrigCond[c] = temperCond(c);
    g_temperHave[c] = true;
}

void pickTemper(int c) {
    const char* who = c ? "Lucia" : "Jason";
    const int k = g_temper[c];
    if (k == 0) {
        if (g_temperHave[c]) {
            setTemperValue(c, g_temperOrig[c]);
            setTemperCond(c, g_temperOrigCond[c]);
            g_temperHave[c] = false;
        }
        return util::notify("%s's criminal profile: the game decides (%s)", who, temperLabel(c));
    }
    keepTemperOrig(c);
    const int lv = forceTemper(c, k - 1);
    util::notify("%s's criminal profile: %s held (reads %s, level %d)", who, kTempers[k - 1], temperLabel(c), lv);
}

void temperTick() {
    for (int c = 0; c < 2; ++c) {
        const int k = g_temper[c];
        if (k <= 0) continue;
        if (!g_temperHave[c]) keepTemperOrig(c);  // a hold remembered from last time, without its original
        if (temperLevel(c) != kTemperLevels[k - 1] || temperCond(c) != 0) forceTemper(c, k - 1);
    }
}

// ---- Story: auto-skip when you fail ---------------------------------------------------------
// Down or arrested arms it for 30 s; once the screen has faded out, the fail screen's skip button
// (INPUT_GAME_MENU_OPTION) is pressed in pulses until the window ends.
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
    if (!g_faded && b8(call(0x20D007B80AB8D37Full))) g_faded = true;
    if (!g_faded) return;
    const int t = int((now - g_failAt) * 1000.0) % 1000;
    if (t % 500 < 200) run(0x045C4FA1175DA798ull, uint64_t(t < 500 ? 0 : 2), uint64_t(0xFBD7B3E6u), f(1.0f));
}

// ---- Vehicle ---------------------------------------------------------------------------------
bool g_fuel = false, g_nitrous = false, g_clean = false;
constexpr uint32_t kNitrousKit = 0x587B20F4u;
const uint64_t kDirtLevels[4] = {0x116EA2F58A73CB9Full, 0x9B34CD75B2EA1B68ull, 0x5575CDEB38C8B5A0ull, 0x9042E078A5544F60ull};  // dirt, mud, interior, wet
void refuel(const Vehicle& v) { run(0x27AF2B2CB362AC7Bull, v, f(1.0f)); }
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

    if (g_focus) run(0x74C5D2DAF356C98Eull, p, uint64_t(0), f(1.0f));
    if (g_regen && slow) regenTick(p, now);
    fastrun::tick(now, kRunMults[std::max(0, std::min(g_runIdx, 3))]);
    if (g_armed) {
        if (b8(call(0x1DCC2C16FEAFF6BFull, p, uint64_t(0)))) run(0xF3EC1BE581569450ull, p, uint64_t(0));
        run(0x2A060376D68F6D60ull, player, uint64_t(0));  // DISABLE_PLAYER_FIRING(player, false)
    }
    if (g_autoSkip) failTick(p);
    if (slow && g_crimeLock && tierOf(p) != g_crimeIdx) setTier(p, g_crimeIdx);
    if (slow && g_bondIdx > 0 && g_bondWas == 0) pickBond();  // a hold remembered from last time: keep the original to give back
    if (slow && g_bondIdx > 0 && bondState() != g_bondIdx - 1) forceBond(g_bondIdx - 1);
    if (slow) temperTick();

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
        if (g_fuel && slow) refuel(v);
        if (g_nitrous) {
            if (!b8(call(0xCAC43A3DF62352DDull, v))) run(0xF8D9720AB9633C40ull, v, uint64_t(kNitrousKit));
            run(0xF8608BD96BB7A1E7ull, v, f(1.0f));
        }
        if (g_clean && slow) cleanCar(v);
    }
}

void reset() {
    g_focus = g_armed = g_autoSkip = g_crimeLock = g_fuel = g_nitrous = g_clean = false;
    if (g_regen) { g_regen = false; setRecharge(game::me(), 1.0f); }
    g_runIdx = 0;
    fastrun::off();
    if (g_bondIdx != 0) { g_bondIdx = 0; pickBond(); }
    for (int c = 0; c < 2; ++c) if (g_temper[c] != 0) { g_temper[c] = 0; pickTemper(c); }
}

int buildMenu() {
    const int id = ui::create("WorldSmith Extras", "extras");
    persist::bind("extras_criminal_status", g_crimeIdx, 0, 6);
    persist::bind("extras_lock_criminal", g_crimeLock);
    persist::bind("extras_relationship", g_bondIdx, 0, 4);
    for (int c = 0; c < 2; ++c) {  // the profile picks, and the game's own values to give back on Natural
        const char* who = c ? "lucia" : "jason";
        persist::bind(util::fmt("extras_profile_%s", who).c_str(), g_temper[c], 0, 4);
        persist::bind(util::fmt("extras_profile_%s_have", who).c_str(), g_temperHave[c]);
        persist::bind(util::fmt("extras_profile_%s_orig", who).c_str(), g_temperOrig[c], -100000.f, 100000.f);
        persist::bind(util::fmt("extras_profile_%s_orig_cond", who).c_str(), g_temperOrigCond[c], 0, 3);
    }
    persist::bind("extras_auto_skip", g_autoSkip);
    persist::bind("extras_focus", g_focus);
    persist::bind("extras_regen", g_regen);
    persist::bind("extras_fast_run", g_runIdx, 0, 3);
    persist::bind("extras_weapons_anywhere", g_armed);
    persist::bind("extras_infinite_fuel", g_fuel);
    persist::bind("extras_nitrous", g_nitrous);
    persist::bind("extras_always_clean", g_clean);
    const char* credit = " Method from worldsmith by worldsmithh.";
    std::vector<std::string> tiers = {"None"};
    for (int i = 1; i <= 6; ++i) tiers.push_back(util::fmt("%d star%s", i, i == 1 ? "" : "s"));
    std::vector<std::string> bonds = {"Natural (game decides)"};
    for (const char* s : kStates) bonds.push_back(s);
    std::vector<std::string> profiles = {"Natural (game decides)"};
    for (const char* s : kTempers) profiles.push_back(s);

    ui::get(id)
        // Police & story
        .info("Criminal Status", "The tier the law knows you by, as the game reads it now.", [] { return util::fmt("%d", tierOf(game::me())); })
        .list("Set Criminal Status", &g_crimeIdx, tiers, std::string("Sets the tier the law faction knows you by (suspect stars).") + credit,
              [] { setTier(game::me(), g_crimeIdx); util::notify("Criminal status %d (reads %d)", g_crimeIdx, tierOf(game::me())); }).exp()
        .toggle("Lock Criminal Status", &g_crimeLock, std::string("Keeps the criminal status above, whatever you do.") + credit,
                [] { if (g_crimeLock) setTier(game::me(), g_crimeIdx); }).exp()
        .info("Relationship", "Jason & Lucia's relationship state as the game reads it.", [] { return bondLabel(); })
        .list("Hold Relationship", &g_bondIdx, bonds, std::string("Sets Jason & Lucia's relationship and keeps it there whatever the story does. "
              "Natural gives it back to the game.") + credit, [] { pickBond(); }).exp()
        .info("Jason's Criminal Profile", "Jason's criminal profile as the game reads it now.", [] { return std::string(temperLabel(0)); })
        .list("Hold Jason's Profile", &g_temper[0], profiles, std::string("Sets Jason's criminal profile (Psycho, Violent, Hardened, "
              "Professional) and keeps it there whatever he does; works while you play Lucia too. Natural gives the game back the "
              "profile it had.") + credit, [] { pickTemper(0); }).exp()
        .info("Lucia's Criminal Profile", "Lucia's criminal profile as the game reads it now.", [] { return std::string(temperLabel(1)); })
        .list("Hold Lucia's Profile", &g_temper[1], profiles, std::string("Sets Lucia's criminal profile (Psycho, Violent, Hardened, "
              "Professional) and keeps it there whatever she does; works while you play Jason too. Natural gives the game back the "
              "profile it had.") + credit, [] { pickTemper(1); }).exp()
        .toggle("Auto-Skip When You Fail", &g_autoSkip, std::string("When you're wasted or busted on a mission, presses the fail screen's skip "
                "option for you.") + credit).exp()
        // Player
        .toggle("Unlimited Focus", &g_focus, std::string("Keeps the special ability (focus) meter full.") + credit).exp()
        .toggle("Fast Health Regeneration", &g_regen, "Health refills by itself, fast: 1.5 s after the last hit, from empty to full in about "
                "13 s. Also sets the game's health recharge multipliers to 8x (method from worldsmith by worldsmithh).",
                [] { if (!g_regen) setRecharge(game::me(), 1.0f); else g_lastHp = ENTITY::GET_ENTITY_HEALTH(game::me()); }).exp();
    {
        std::string why;
        const bool ok = fastrun::supported(&why);
        ui::get(id).list("Fast Run", &g_runIdx, {"Off", "1.25x", "1.5x (worldsmith)", "2x"},
                         ok ? std::string("Runs and sprints faster on foot: sets the run multiplier on your character's movement "
                                          "component, held once a second; Off puts the game's own value back. The Player menu's Run "
                                          "Speed tops out around +15-20%; this doesn't. Game build 1.0.2.1 only.") + credit
                            : "Not available: " + why + ".",
                         [] { if (g_runIdx == 0) fastrun::off(); });
        if (ok) ui::get(id).exp(); else ui::get(id).na();
    }
    ui::get(id)
        .toggle("Weapons Anywhere", &g_armed, std::string("Lets you pick and fire weapons where the game normally blocks them.") + credit).exp()
        .action("Armour Vest", std::string("Puts the armour vest on (Jason or Lucia, through the Wardrobe) and fills every armour zone. "
                "Already wearing one: just refills it.") + credit, [] {
            const Ped p = game::me();
            if (!p.valid()) return util::notify("No player character right now");
            if (zoneMax(p, 1) > 0) { refillArmour(p); return util::notify("Armour %.0f", totalArmour(p)); }
            wardrobe::testWear(PED::IS_PED_MALE(p) ? kVestMale : kVestFemale);
            g_vestUntil = util::now() + 5.0;
            g_vestNext = 0;
        }).exp()
        // Vehicle
        .action("Refuel", std::string("Fills the tank of the vehicle you're in.") + credit, [] {
            const Vehicle v = game::vehicle();
            if (v.a == 0) return util::notify("Get in a vehicle first");
            refuel(v);
            util::notify("Tank full");
        }).exp()
        .toggle("Infinite Fuel", &g_fuel, std::string("Keeps the tank of the vehicle you're in full.") + credit).exp()
        .toggle("Nitrous", &g_nitrous, std::string("Fits nitrous to the vehicle you're in and keeps it topped up.") + credit).exp()
        .toggle("Always Clean", &g_clean, std::string("Keeps the vehicle you're in free of dirt, mud and decals.") + credit).exp()
        .action("Make It Filthy", std::string("Covers the vehicle you're in with dirt and mud.") + credit, [] {
            const Vehicle v = game::vehicle();
            if (v.a == 0) return util::notify("Get in a vehicle first");
            if (g_clean) { g_clean = false; util::notify("Always Clean switched off"); }
            filthyCar(v);
            util::notify("As filthy as it gets");
        }).exp()
        .action("Skip Checkpoint", "Not ported: worldsmith sends the mission script's own skip event from that script's thread, and "
                "ViceHook runs plugins on one fixed thread.", {}).na();
    return id;
}

}  // namespace extras
