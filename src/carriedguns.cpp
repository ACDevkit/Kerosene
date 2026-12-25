// Kerosene - Hide Carried Guns and No Auto-Holster (Weapons). 0.15.1.
//
// A ped carries its weapons on 18 spots, and _SET_PED_WEAPON_ATTACH_POINT_VISIBILITY (ped, spot, shown) keeps one bit for
// each, all shown at first (read in the game file, 1.0.2.1). Spots 0 and 1 are the hands and never touched: the gun you
// draw is there, and out of sight again once it's back in its place. No native reads the bits, so "shown" is what goes back.
//
// No Auto-Holster is ped flag 108, PCF_DisablePlayerAutoHolster in the game's own list of flags, as Menyoo sets it (MIT,
// release/THIRD-PARTY.txt). One that was set already is the game's and stays.
#include "kerosene.h"

namespace carriedguns {
namespace {
constexpr uint64_t kShowSpot = 0xA3F368F3981DE533ull;
constexpr int kFirstSpot = 2, kSpots = 18, kNoAutoHolster = 108;

bool g_hide = false, g_keepOut = false;
double g_next = 0;
Ped g_hidden, g_keeper;  // whose guns are out of sight, and who has Kerosene's flag

void show(const Ped& p, bool shown) {
    for (int spot = kFirstSpot; spot < kSpots; ++spot)
        WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY(p, spot, shown ? TRUE : FALSE);
}
void gunsBack() {
    if (game::exists(g_hidden)) show(g_hidden, true);
    g_hidden = Ped{};
}
void flagBack() {
    if (game::exists(g_keeper)) PED::SET_PED_CONFIG_FLAG(g_keeper, kNoAutoHolster, FALSE);
    g_keeper = Ped{};
}
void giveBack() {
    gunsBack();
    flagBack();
}
}  // namespace

void rows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);  // a reload: the next copy starts from the game's own
    (void)s_unloadHandler;
    m.toggle("Hide Carried Guns", &g_hide, "The guns on your back and in your holsters aren't shown. The one in your hand is, "
             "and you keep them all. Off: they show again.", [] {
                 if (!g_hide || game::nativeOk(kShowSpot)) return;
                 g_hide = false;
                 util::notify("%s: not available in this game build", i18n::tr("Hide Carried Guns").c_str());
             })
        .exp()
        .markNew("0.15.1")
        .toggle("No Auto-Holster", &g_keepOut, "Your weapon stays in your hands instead of being put away by itself. Off: the "
                "game puts it away as usual.")
        .exp()
        .markNew("0.15.1");
}

void tick(double now) {
    if (!g_hide && !g_keepOut && !g_hidden.valid() && !g_keeper.valid()) return;
    const Ped me = game::me();
    if (g_hidden.valid() && (!g_hide || g_hidden != me)) gunsBack();
    if (g_keeper.valid() && (!g_keepOut || g_keeper != me)) flagBack();
    if (!game::exists(me)) return;
    if (g_keepOut && !PED::GET_PED_CONFIG_FLAG(me, kNoAutoHolster)) {  // set already: ours, or the game's
        PED::SET_PED_CONFIG_FLAG(me, kNoAutoHolster, TRUE);
        g_keeper = me;
    }
    if (g_hide && now >= g_next) {  // twice a second, in case a new gun or outfit shows them again
        g_next = now + 0.5;
        show(me, false);
        g_hidden = me;
    }
}

void reset() {
    g_hide = g_keepOut = false;
    giveBack();
}
}  // namespace carriedguns
