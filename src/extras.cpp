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

double g_nextSlow = 0;
}  // namespace

void tick(double) {
    const Ped p = game::me();
    if (!p.valid()) return;
    const double now = util::now();
    const bool slow = now >= g_nextSlow;
    if (slow) g_nextSlow = now + 0.5;

    if (g_regen && slow) regenTick(p, now);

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
}

void reset() {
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

}  // namespace extras
