// Kerosene - Damage Types (0.15.1, Player > Damage Types): protection from one kind of damage at a time, where God Mode
// stops everything.
//
// The proofs: the game keeps one flag per kind of damage on a person. SET_ENTITY_PROOFS takes them as a bit mask in this
// build (one bit each, in the order of GTA V's arguments), GET_ENTITY_PROOFS reads it back. The flag for "nothing damages
// this one" isn't in that mask, so God Mode and these rows never undo each other. Which flag stops what is from
// menyoo-dx12 (MIT), and so are the two ped flags of Never Drown. Damage You Take is the game's own number for a person: a
// hit from anyone who isn't a player is multiplied by it. No Fall Damage works as Super Jump's landing does: nothing can
// hurt you for as long as it takes.
//
// Everything is on the body you control and is read before it's changed. That body gets its own back when a row goes off,
// when you become someone else, with Turn Everything Off and before a reload. UI fiber.
#include "kerosene.h"

namespace damage {
namespace {
namespace id {
constexpr uint64_t GET_ENTITY_PROOFS            = 0x05EF7715930F2528ull;
constexpr uint64_t SET_ENTITY_PROOFS            = 0x9076F4470511F663ull;  // entity, mask, also after the game's clean-up
constexpr uint64_t GET_TOTAL_PED_DAMAGE_FROM_AI = 0xD60941296D371535ull;
constexpr uint64_t SET_TOTAL_PED_DAMAGE_FROM_AI = 0x46EC379F8C4906F8ull;
constexpr uint64_t GET_PED_CONFIG_FLAG          = 0x376D4AEC811ACEE7ull;
constexpr uint64_t SET_PED_CONFIG_FLAG          = 0x40BE3B9CE6EC01B3ull;
constexpr uint64_t GET_ENTITY_SPEED_VECTOR      = 0x95BE623A0D24F67Eull;
}  // namespace id

struct Proof {
    const char* row;
    const char* help;
    uint32_t bit;
    bool on;
};
Proof g_proofs[] = {
    {"Bulletproof", "Bullets don't hurt you.", 0x01, false},
    {"Explosion-Proof", "Explosions don't hurt you.", 0x04, false},
    {"Projectile-Proof", "Rockets, grenades and thrown weapons don't hurt you when they hit you. For their blast, "
     "use Explosion-Proof.", 0x80, false},
    {"Fireproof", "Fire doesn't hurt you.", 0x02, false},
    {"Melee-Proof", "Punches, kicks and melee weapons don't hurt you.", 0x10, false},
    {"Crash-Proof", "Crashes, hard knocks and being hit by a vehicle don't hurt you.", 0x08, false},
};
struct Drown {
    int flag;
    bool off;  // Never Drown took it off
};
Drown g_drowns[] = {{211, false}, {213, false}};  // ePedScriptConfigFlags: drowns in water, drowns in a sinking vehicle
constexpr float kFallSpeed = 6.f;  // m/s down: more than a normal jump's landing
constexpr double kLanding = 1.25;  // seconds after the last of the fall (Super Jump's own landing takes 1)

bool g_noFall = false, g_neverDrown = false;
float g_take = 1.f;  // Damage You Take, times the game's own

// The body it's all on, and what to give back to it.
Ped g_ped;
uint32_t g_bits = 0;  // the proofs these rows gave it (one it already had is the game's)
bool g_taking = false;
float g_takeOwn = 1.f, g_takeSet = 1.f;
double g_fallUntil = 0;
double g_next = 0;

bool have(uint64_t a, uint64_t b) { return game::nativeOk(a) && game::nativeOk(b); }
bool haveProofs() { return have(id::GET_ENTITY_PROOFS, id::SET_ENTITY_PROOFS); }
bool haveTake() { return have(id::GET_TOTAL_PED_DAMAGE_FROM_AI, id::SET_TOTAL_PED_DAMAGE_FROM_AI); }
bool haveDrowns() {  // the flags' numbers are this game build's
    return getGameVersion() == KEROSENE_GAME_BUILD && have(id::GET_PED_CONFIG_FLAG, id::SET_PED_CONFIG_FLAG);
}

void proofs(const Ped& p, uint32_t want) {
    if ((!want && !g_bits) || !haveProofs()) return;
    const uint32_t cur = vh::invoke<uint32_t>(id::GET_ENTITY_PROOFS, p);
    const uint32_t next = (cur & ~(g_bits & ~want)) | want;
    g_bits = (g_bits & want) | (want & ~cur);
    if (next != cur) vh::invoke<void>(id::SET_ENTITY_PROOFS, p, next, FALSE);
}

// A number the game sets itself in the meantime is its own from then on.
void take(const Ped& p, float times) {
    const bool want = times < 0.999f;
    if ((!want && !g_taking) || !haveTake()) return;
    const float cur = vh::invoke<float>(id::GET_TOTAL_PED_DAMAGE_FROM_AI, p);
    if (!g_taking || std::fabs(cur - g_takeSet) > 0.001f) g_takeOwn = cur;
    g_taking = want;
    g_takeSet = g_takeOwn * times;
    if (std::fabs(cur - g_takeSet) > 0.001f) vh::invoke<void>(id::SET_TOTAL_PED_DAMAGE_FROM_AI, p, g_takeSet);
}

void drowning(const Ped& p, bool never) {
    if (!haveDrowns()) return;
    for (Drown& d : g_drowns) {
        if (never ? vh::invoke<BOOL>(id::GET_PED_CONFIG_FLAG, p, d.flag) == FALSE : !d.off) continue;
        vh::invoke<void>(id::SET_PED_CONFIG_FLAG, p, d.flag, never ? FALSE : TRUE);
        d.off = never;
    }
}

void shield(const Ped& p, bool on) {
    if (!on && player::state().god) return;  // God Mode's from here
    ENTITY::SET_ENTITY_INVINCIBLE(p, on ? TRUE : FALSE);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, on ? FALSE : TRUE);
}
// IS_PED_FALLING reads false in 1.0.2.1 (player.cpp), so a fall is: off the ground and going down fast. The shield is set
// every frame of it: God Mode or Super Jump ending in the air doesn't end this one.
void fallTick(const Ped& p, double now) {
    if (g_noFall && ENTITY::IS_ENTITY_IN_AIR(p) && !game::vehicle().valid() && !noclip::active() &&
        vh::invoke<Vector3>(id::GET_ENTITY_SPEED_VECTOR, p, FALSE).z < -kFallSpeed) {
        g_fallUntil = now + kLanding;
        g_ped = p;
    }
    if (g_fallUntil <= 0) return;
    const bool falling = g_noFall && now < g_fallUntil;
    if (!falling) g_fallUntil = 0;
    shield(p, falling);
}

// Also ViceHook's unload handler (util::onPluginUnload): the rows stay as they are, the reloaded Kerosene sets them again.
void giveBack() {
    if (game::exists(g_ped)) {
        proofs(g_ped, 0);
        take(g_ped, 1.f);
        drowning(g_ped, false);
        if (g_fallUntil > 0) shield(g_ped, false);
    }
    g_ped = Ped{};
    g_bits = 0;
    g_taking = false;
    for (Drown& d : g_drowns) d.off = false;
    g_fallUntil = g_next = 0;
}
}  // namespace

void tick(double now) {
    const Ped me = game::me();
    if (g_ped.valid() && g_ped != me) giveBack();
    if (!game::exists(me)) return;
    if (g_noFall || g_fallUntil > 0) fallTick(me, now);
    if (now < g_next) return;
    g_next = now + 1.0;  // once a second, in case the game's scripts reset them
    uint32_t want = 0;
    for (const Proof& p : g_proofs) want |= p.on ? p.bit : 0u;
    if (want || g_neverDrown || g_take < 0.999f) g_ped = me;
    if (!g_ped.valid()) return;
    proofs(me, want);
    take(me, g_take);
    drowning(me, g_neverDrown);
}

void reset() {
    for (Proof& p : g_proofs) p.on = false;
    g_noFall = g_neverDrown = false;
    g_take = 1.f;
    giveBack();
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    const int page = ui::create("Damage Types", "damage_types");
    ui::Menu& m = ui::get(page);
    m.newIn = "0.15.1";  // NEW on the Damage Types link until it's opened
    auto now = [] { g_next = 0; };
    m.real("Damage You Take", &g_take, 0.1f, 1.0f, 0.1f, "%.1fx", "How much of the damage from other people's attacks you "
           "take. 1.0x is the game's own.", now);
    if (haveTake()) m.exp(); else m.na();
    for (Proof& p : g_proofs) {
        m.toggle(p.row, &p.on, p.help, now);
        if (haveProofs()) m.exp(); else m.na();
    }
    m.toggle("No Fall Damage", &g_noFall, "A fall can't hurt or kill you. Nothing else can either, from when you drop faster "
             "than a jump until a second after you land.").exp();
    m.toggle("Never Drown", &g_neverDrown, "You can stay under water, or in a sinking vehicle, as long as you like. Off: you "
             "need air again.", now);
    if (haveDrowns()) m.exp(); else m.na();
    return page;
}
}  // namespace damage
