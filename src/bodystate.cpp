// Kerosene - Player > Body State (0.15.1): drunk, sweaty, soaked, see-through, or a fire on you put out. Your body only:
// nothing you wear is changed.
//
// The natives on 1.0.2.1:
//   _SET_PED_DRUNKNESS (ped, on, level) checks the ped and its drunkness record, and keeps the level within 0 to 1.
//   _GET_PED_DRUNKNESS gives the level (0 without a record), _IS_PED_DRUNK whether it's on.
//   SET_PED_SWEAT (ped, value) checks both too: 0 or more holds that value, below 0 leaves the sweat to the game again
//   (the value stays as it is). The SDK has no name for its getter, 0x3EBFABE9D5A7677E.
//   SET_PED_WETNESS_HEIGHT (ped, height, 1.99 at most) checks the ped, but not the wetness record it writes, which only
//   people have: called for you alone, and only while you're a person. Drying is Player > Clean Up's (player.cpp).
//   SET_ENTITY_ALPHA is Noclip's call; See-Through Me is an idea from Menyoo (MIT), whose slider does the same.
// Drunk, sweat and transparency go back to how the game had them when they're switched off, on a body you leave (a
// character switch, a new model), with Turn Everything Off and before a plugin reload.
#include "kerosene.h"

#include <algorithm>
#include <initializer_list>

namespace bodystate {
namespace {
// The natives behind the rows: a row whose native this game build doesn't have shows N/A.
namespace id {
constexpr uint64_t SET_PED_DRUNKNESS = 0xA4FB052CBF9330AAull, GET_PED_DRUNKNESS = 0xB965429790489BBDull, IS_PED_DRUNK = 0x10E774DDAF0EDB19ull;
constexpr uint64_t SET_PED_SWEAT = 0xA69C82E0D84FBFA0ull, GET_PED_SWEAT = 0x3EBFABE9D5A7677Eull;
constexpr uint64_t SET_PED_WETNESS_HEIGHT = 0x2DA8E55FBB349BB8ull;
constexpr uint64_t SET_ENTITY_ALPHA = 0xE2618458F20896D4ull, RESET_ENTITY_ALPHA = 0xB88626548BB4610Bull;
constexpr uint64_t STOP_ENTITY_FIRE = 0x3BF3E1677C6F8AE2ull, IS_ENTITY_ON_FIRE = 0x31DA83C1E4283C8Eull;
}  // namespace id

// ---- Drunk Mode ----
bool g_drunk = false;
float g_drunkLevel = 0.5f;
Ped g_drunkPed;  // who it's on, and how the game had them
bool g_drunkWas = false;
float g_drunkLevelWas = 0.f;

void drunkGiveBack() {
    if (game::exists(g_drunkPed)) PED::_SET_PED_DRUNKNESS(g_drunkPed, g_drunkWas, g_drunkWas ? g_drunkLevelWas : 0.f);
    g_drunkPed = Ped{};
}
void drunkApply() {
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (me != g_drunkPed) {
        drunkGiveBack();
        g_drunkWas = PED::_IS_PED_DRUNK(me);
        g_drunkLevelWas = PED::_GET_PED_DRUNKNESS(me);
        g_drunkPed = me;
    }
    PED::_SET_PED_DRUNKNESS(me, TRUE, g_drunkLevel);
}
// Set again only when you're someone else now, or the game sobered you up (a death, a cutscene, the story's own drink
// worn off). Sober is then how the game has you, so that's what goes back.
void drunkTick() {
    const Ped me = game::me();
    if (me == g_drunkPed && game::exists(me)) {
        if (PED::_IS_PED_DRUNK(me)) return;
        g_drunkWas = false;
    }
    drunkApply();
}

// ---- Sweat: 0 is the game's own ----
float g_sweat = 0.f;
Ped g_sweatPed;
float g_sweatWas = 0.f;

void sweatGiveBack() {
    if (game::exists(g_sweatPed)) {
        PED::SET_PED_SWEAT(g_sweatPed, std::max(0.f, g_sweatWas));  // the value it had...
        PED::SET_PED_SWEAT(g_sweatPed, -1.f);                       // ...and the game in charge of it
    }
    g_sweatPed = Ped{};
}
void sweatApply() {
    if (g_sweat <= 0.f) return sweatGiveBack();
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (me != g_sweatPed) {
        sweatGiveBack();
        g_sweatWas = PED::_0x3EBFABE9D5A7677E(me);
        g_sweatPed = me;
    }
    PED::SET_PED_SWEAT(me, g_sweat / 100.f);  // the row is in percent, the game keeps sweat as 0 to 1
}

// ---- See-Through Me. While Noclip flies you the transparency is Noclip's, and it takes its own off when it ends. ----
bool g_seeThrough = false;
int g_transparency = 50;  // percent
Ped g_seeThroughPed;

void seeThroughGiveBack() {
    const bool flying = noclip::active() && g_seeThroughPed == game::me();
    if (!flying && game::exists(g_seeThroughPed)) ENTITY::RESET_ENTITY_ALPHA(g_seeThroughPed);
    g_seeThroughPed = Ped{};
}
void seeThroughApply() {
    const Ped me = game::me();
    if (noclip::active() || !game::exists(me)) return;
    if (me != g_seeThroughPed) seeThroughGiveBack();
    ENTITY::SET_ENTITY_ALPHA(me, int(255.f * (1.f - float(g_transparency) / 100.f) + 0.5f), FALSE);
    g_seeThroughPed = me;
}

// ---- actions ----
void putOutFire() {
    const Ped me = game::me();
    if (!game::exists(me)) return;
    const bool burning = FIRE::IS_ENTITY_ON_FIRE(me);
    FIRE::STOP_ENTITY_FIRE(me, TRUE, TRUE);
    util::notify(burning ? "Fire put out" : "You weren't on fire");
}
// Grown-up people only: an animal has no wetness record (see above), and a child's clothes are left as they are (a child's
// look on Jason or Lucia too).
void wetClothes() {
    const Ped me = game::me();
    if (!game::exists(me)) return;
    auto child = [](uint64_t model) { const char body = wearlook::bodyOf(model); return body == 'k' || body == 'i'; };
    if (!engine::ped::isHuman(toHandle(me)) || child(game::modelOf(me)) || child(wearlook::model()))
        return util::notify("Only while you're a grown-up person");
    PED::SET_PED_WETNESS_HEIGHT(me, 1.99f);  // up to the neck
    util::notify("Soaked");
}

void giveBack() {
    drunkGiveBack();
    sweatGiveBack();
    seeThroughGiveBack();
}
}  // namespace

// Once a second: kept on you through whatever the game does to it.
void tick(double now) {
    static double next = 0;
    if (now < next) return;
    next = now + 1.0;
    if (g_drunk) drunkTick();
    if (g_sweat > 0.f) sweatApply();
    if (g_seeThrough) seeThroughApply();
}

void reset() {
    g_drunk = g_seeThrough = false;
    g_sweat = 0.f;
    giveBack();
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    const int page = ui::create("Body State");
    ui::Menu& m = ui::get(page);
    m.newIn = "0.15.1";  // NEW on its link until it's opened
    auto needs = [&m](std::initializer_list<uint64_t> natives) {
        const bool ok = std::all_of(natives.begin(), natives.end(), [](uint64_t n) { return game::nativeOk(n); });
        if (ok) m.exp(); else m.na();
    };
    m.toggle("Drunk Mode", &g_drunk, "You walk and see as if drunk, as much as Drunk Level says. Off: back to how the game had you.",
             [] { g_drunk ? drunkApply() : drunkGiveBack(); });
    needs({id::SET_PED_DRUNKNESS, id::GET_PED_DRUNKNESS, id::IS_PED_DRUNK});
    m.real("Drunk Level", &g_drunkLevel, 0.1f, 1.f, 0.05f, "%.2f", "Drunk Mode: how drunk you are, 1.00 the most the game allows.",
           [] { if (g_drunk) drunkApply(); });
    needs({id::SET_PED_DRUNKNESS, id::GET_PED_DRUNKNESS, id::IS_PED_DRUNK});
    m.real("Sweat", &g_sweat, 0.f, 100.f, 5.f, "%.0f%%", "How sweaty you look. 0: the game's own.", [] { sweatApply(); });
    needs({id::SET_PED_SWEAT, id::GET_PED_SWEAT});
    m.action("Wet Clothes", "Soaks your clothes as if you'd waded in up to your neck. They dry as they do in the game, or at "
             "once with Clean Up.", [] { wetClothes(); });
    needs({id::SET_PED_WETNESS_HEIGHT});
    m.toggle("See-Through Me", &g_seeThrough, "You're partly transparent, as much as Transparency says (while Noclip flies you, "
             "Noclip Transparency counts). Off: solid again.", [] { g_seeThrough ? seeThroughApply() : seeThroughGiveBack(); });
    needs({id::SET_ENTITY_ALPHA, id::RESET_ENTITY_ALPHA});
    m.integer("Transparency", &g_transparency, 10, 90, 5, "%d%%", "See-Through Me: how see-through you are.",
              [] { if (g_seeThrough) seeThroughApply(); });
    needs({id::SET_ENTITY_ALPHA, id::RESET_ENTITY_ALPHA});
    m.action("Put Out Fire", "Puts out the fire on you, if you're burning.", [] { putOutFire(); });
    needs({id::STOP_ENTITY_FIRE, id::IS_ENTITY_ON_FIRE});
    return page;
}
}  // namespace bodystate
