// Kerosene - The game's own flags, held on you (0.15.1): Unflinchable, No Melee Knockout and Never Lose Hat (Player > Health
// & Abilities), Force Stealth Stance (Player > Movement).
//
// The game keeps a few hundred yes-or-no flags on every person (ePedScriptConfigFlags; SET_PED_CONFIG_FLAG). Each row holds
// some of them on the body you control. The idea and which flags are from menyoo-dx12 (MIT); every number was looked up by
// its name in the game's own list for 1.0.2.1. A flag is read before it's set: one that's right already is the game's and
// left alone, one these rows changed goes back when no row wants it any more, when you become someone else, with Turn
// Everything Off and before a reload. UI fiber.
#include "kerosene.h"

namespace pedflags {
namespace {
bool g_unflinch = false, g_noKnockout = false, g_keepHat = false, g_stealth = false;

struct Held {
    int flag;
    bool want;            // what the rows hold it at
    const bool* rows[2];  // whose it is
    bool ours;            // it was the other way: that's what goes back
};
Held g_held[] = {
    {26, true, {&g_unflinch}, false},                  // DisableMeleeHitReactions
    {47, true, {&g_unflinch}, false},                  // PedIgnoresAnimInterruptEvents
    {59, true, {&g_unflinch}, false},                  // DisableExplosionReactions
    {198, false, {&g_unflinch}, false},                // StopWeaponFiringOnImpact
    {209, true, {&g_unflinch}, false},                 // NoCriticalHits
    {210, true, {&g_unflinch}, false},                 // UpperBodyDamageAnimsOnly
    {227, true, {&g_unflinch}, false},                 // BlockEventMotivationImpacts
    {272, true, {&g_unflinch}, false},                 // DisableLethalMeleeActions
    {273, true, {&g_unflinch}, false},                 // DisableAllMeleeTakedowns
    {317, true, {&g_unflinch}, false},                 // DisableFatallyWoundedBehaviour
    {242, true, {&g_unflinch, &g_noKnockout}, false},  // DisableMeleeKnockout
    {310, false, {&g_unflinch, &g_keepHat}, false},    // CanLosePropsOnDamage
    {123, true, {&g_stealth}, false},                  // RequestStealthMovement
};
Ped g_ped;  // whose flags they are
double g_next = 0;

bool supported() {  // the numbers are this game build's
    static const bool ok = getGameVersion() == KEROSENE_GAME_BUILD && game::nativeOk(0x376D4AEC811ACEE7ull) &&
                           game::nativeOk(0x40BE3B9CE6EC01B3ull);  // GET_PED_CONFIG_FLAG, SET_PED_CONFIG_FLAG
    return ok;
}
bool wanted(const Held& h) {
    for (const bool* row : h.rows)
        if (row && *row) return true;
    return false;
}

void hold(const Ped& p, bool letGo) {
    for (Held& h : g_held) {
        const bool want = !letGo && wanted(h);
        if (!want && !h.ours) continue;
        const bool there = (PED::GET_PED_CONFIG_FLAG(p, h.flag) != FALSE) == h.want;
        if (want && !there) {
            PED::SET_PED_CONFIG_FLAG(p, h.flag, h.want ? TRUE : FALSE);
            h.ours = true;
        } else if (!want) {
            if (there) PED::SET_PED_CONFIG_FLAG(p, h.flag, h.want ? FALSE : TRUE);  // else the game has changed it since
            h.ours = false;
        }
    }
}

// Also ViceHook's unload handler (util::onPluginUnload): the rows stay as they are, the reloaded Kerosene sets them again.
void giveBack() {
    if (game::exists(g_ped)) hold(g_ped, true);
    for (Held& h : g_held) h.ours = false;
    g_ped = Ped{};
    g_next = 0;
}

void row(ui::Menu& m, const char* label, bool* on, const char* help) {
    m.toggle(label, on, help, [] { g_next = 0; }).markNew("0.15.1");
    if (supported()) m.exp(); else m.na();
}
}  // namespace

void healthRows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    row(m, "Unflinchable", &g_unflinch, "Hits, blasts and punches don't make you flinch or stagger. You still take the damage.");
    row(m, "No Melee Knockout", &g_noKnockout, "Punches and kicks can't knock you out.");
    row(m, "Never Lose Hat", &g_keepHat, "Your hat and glasses stay on when you're hit.");
}
void stanceRow(ui::Menu& m) {
    row(m, "Force Stealth Stance", &g_stealth, "You move in the game's stealth stance all the time. Off: you walk normally "
        "again.");
}

void tick(double now) {
    const Ped me = game::me();
    if (g_ped.valid() && g_ped != me) giveBack();
    if (now < g_next) return;
    g_next = now + 0.5;  // again, in case the game's scripts changed them
    if (!(g_unflinch || g_noKnockout || g_keepHat || g_stealth || g_ped.valid())) return;
    if (!supported() || !game::exists(me)) return;
    g_ped = me;
    hold(me, false);
}

void reset() {
    g_unflinch = g_noKnockout = g_keepHat = g_stealth = false;
    giveBack();
}
}  // namespace pedflags
