// Kerosene - World > Loot (0.15.1): Loot Markers shows what lies around to pick up, Go to Nearest takes you there, Loot
// Vacuum brings it to your feet.
//
//   What counts   every object the game itself calls a pickup. The unnamed native 0xFC9F28BE7220A67E says so: it asks for the
//                 part of an object that SET_PICKUP_NOT_LOOTABLE and its neighbours change (read in the 1.0.2.1 executable;
//                 GTA V has it as IS_OBJECT_A_PICKUP, and that's its place in the game's list too, which goes by name).
//   What doesn't  what somebody holds or that's fixed to something, hidden or looted, and a mission's own: what a script owns,
//                 or of population type 7 or 8 (the types IS_ENTITY_A_MISSION_ENTITY says yes to).
//   What it is    a weapon if it has the part weapons have (0xEAD93914F4F2AE6F), else by its model's name (kNames, from
//                 data\objects.txt). The rest is an "Item".
//
// The objects are Kerosene's own list of what's loaded (entities.h), read anew every few seconds. Twice a second it's gone
// through, a few hundred a frame, and what was found is kept until the next round. All these natives answer no for an object
// that's gone. Loading, dying and character switches stop it for ten seconds, like the ESP: that's when natives fault.
#include "kerosene.h"
#include "entities.h"
#include "vhx.h"

#include <cmath>
#include <unordered_map>

namespace loot {
namespace {
constexpr uint64_t kIsPickup = 0xFC9F28BE7220A67Eull, kWeaponPart = 0xEAD93914F4F2AE6Full;
constexpr int kPerFrame = 300, kDrawn = 30, kAtOnce = 3;
constexpr double kEvery = 0.5, kSettle = 10.0;

enum Kind : uint8_t { CASH, VALUABLE, CONTRABAND, WEAPON, AMMO, HEALTH, COLLECTIBLE, ITEM };
struct KindInfo { const char* name; uint32_t colour; int group; };  // group: Loot to Show's choice it belongs to
const KindInfo kKinds[] = {{"Cash", 0x4CE06AFF, 1},   {"Valuables", 0xFFE14AFF, 1},      {"Contraband", 0xA66BFFFF, 1},  {"Weapon", 0xFF9A2EFF, 2},
                           {"Ammo", 0xFF9A2EFF, 2},   {"Health & Armor", 0xFF6BC8FF, 2}, {"Collectible", 0x3EE0F0FF, 3}, {"Item", 0xFFFFFFFF, 0}};
// The first of these that a model's name has in it.
const struct { const char* part; Kind kind; } kNames[] = {
    {"_com_cash_", CASH},          {"_goldcoin_", VALUABLE},      {"_jewel_watch_", VALUABLE},   {"_jewel_necklace_", VALUABLE},
    {"_jewel_earring_", VALUABLE}, {"_excon_watch_", VALUABLE},   {"_wallet_", VALUABLE},        {"_smartphone_", VALUABLE},
    {"_laptop_", VALUABLE},        {"_com_drugs_", CONTRABAND},   {"_coke_ba", CONTRABAND},      {"_weed_bag_", CONTRABAND},
    {"_gun_boxed_", WEAPON},       {"_hardcase_pistol_", WEAPON}, {"_ammo_", AMMO},              {"_player_armour_", HEALTH},
    {"_firstaid_", HEALTH},        {"_com_pills_", HEALTH},       {"_card_", COLLECTIBLE},       {"_collect_", COLLECTIBLE}};

bool g_markers = false, g_vacuum = false;
int g_show = 0, g_distance = 50, g_reach = 5;

struct Loot { Entity e; Vector3 at; Kind kind; float d; };
std::vector<Loot> g_loot, g_found;  // the last round's, nearest first; this round's so far
std::vector<Entity> g_all;          // this round's objects
size_t g_at = 0;                    // the next of them to look at
int g_pickups = 0;
bool g_said = false;                // the log line about the first round
bool g_go = false;                  // Go to Nearest: when this round is through
double g_next = 0;
Ped g_me;
std::vector<Entity> g_brought;      // the vacuum brings each only once

bool nativesOk() { return game::nativeOk(kIsPickup) && game::nativeOk(kWeaponPart); }

Kind kindOf(const Entity& e) {
    alignas(16) uint64_t guid[2] = {};
    if (_UNNAMED::_0xEAD93914F4F2AE6F(e, Any(reinterpret_cast<uintptr_t>(guid)))) return WEAPON;
    static const std::unordered_map<uint64_t, Kind> models = [] {
        std::unordered_map<uint64_t, Kind> m;
        for (const std::string& line : util::readLines(util::dataDir() + L"objects.txt")) {
            const std::vector<std::string> p = util::split(util::trim(line), '|');  // category|name
            if (p.size() < 2 || p[0][0] == '#') continue;
            for (const auto& n : kNames)
                if (p[1].find(n.part) != std::string::npos) { m[util::modelKey(p[1])] = n.kind; break; }
        }
        return m;
    }();
    const auto it = models.find(game::modelOf(e));
    return it == models.end() ? ITEM : it->second;
}

void look(const Entity& e, const Vector3& me) {
    if (!OBJECT::_0xFC9F28BE7220A67E(e)) return;  // scenery, nearly always
    ++g_pickups;
    if (!game::exists(e) || !ENTITY::IS_ENTITY_VISIBLE(e) || ENTITY::IS_ENTITY_ATTACHED(e) || ENTITY::_IS_ENTITY_FULLY_LOOTED(e)) return;
    const uint32_t population = ENTITY::GET_ENTITY_POPULATION_TYPE(e);
    if (population == 7 || population == 8 || ENTITY::GET_ENTITY_SCRIPT(e)) return;
    const Vector3 at = game::coords(e);
    const Kind kind = kindOf(e);
    if (!g_show || kKinds[kind].group == g_show) g_found.push_back({e, at, kind, game::dist(at, me)});
}

// The nearest few within reach, side by side on the ground in front of you.
void bring(const Ped& me) {
    if (!PED::IS_PED_ON_FOOT(me) || PED::IS_PED_DEAD_OR_DYING(me, TRUE) || noclip::active() || freecam::active()) return;
    int n = 0;
    for (Loot& l : g_loot) {
        if (l.d > float(g_reach) || n == kAtOnce) break;
        if (l.d < 1.5f || std::find(g_brought.begin(), g_brought.end(), l.e) != g_brought.end() || !game::exists(l.e)) continue;
        l.at = game::offset(me, 0.4f * float(n++ - 1), 0.5f, 0.f);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.e, l.at, FALSE, FALSE, FALSE, -1.0f);
        OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY(l.e, FALSE, FALSE);
        if (g_brought.size() >= 200) g_brought.erase(g_brought.begin());
        g_brought.push_back(l.e);
    }
}

// Go to Nearest: the nearest one you aren't at already. On foot to its own height, because the ground search looks down from
// above and would find the roof of a building; a vehicle to the ground there, or the street beside the building.
void goThere() {
    g_go = false;
    const auto l = std::find_if(g_loot.begin(), g_loot.end(), [](const Loot& x) { return x.d >= 2.f; });
    if (l == g_loot.end()) return util::notify("No loot to go to is loaded: the game only loads what's within a few hundred metres of you");
    teleport::Request r;
    r.to = l->at;
    r.mode = game::isPed(game::mover()) ? teleport::Mode::Exact : teleport::Mode::Ground;
    r.onSurface = r.street = r.streetBelow = true;
    r.label = util::fmt(i18n::tr("%s (it was %.0f m away, %d more loaded)").c_str(), i18n::tr(kKinds[l->kind].name).c_str(), l->d, int(g_loot.size()) - 1);
    teleport::go(r);
}

void again(double next = 0) {
    g_loot.clear();
    g_found.clear();
    g_brought.clear();
    g_all.clear();
    g_at = 0;
    g_said = g_go = false;
    g_next = next;
    g_me = game::me();
}

// Looks around first, also while both rows are off.
void goNearest() {
    if (teleport::busy()) return util::notify("Still teleporting");
    if (!g_markers && !g_vacuum) again();
    if (!game::exists(g_me) || PED::IS_PED_DEAD_OR_DYING(g_me, TRUE) || g_next > util::now() + kEvery) return util::notify("Can't teleport right now");
    g_next = 0;
    g_go = true;
}
}  // namespace

void tick(double now) {
    if (!g_markers && !g_vacuum && !g_go) return;
    const Ped me = game::me();
    if (!game::exists(me) || me != g_me || PED::IS_PED_DEAD_OR_DYING(me, TRUE)) return again(now + kSettle);
    if (g_at >= g_all.size()) {
        if (now < g_next || !nativesOk()) return;
        g_next = now + kEvery;
        g_all.clear();
        if (const auto* all = entities::all(VH_WORLD_OBJECTS))
            for (const entities::Seen& s : *all) g_all.push_back(s.e);
        g_at = 0;
        g_pickups = 0;
        g_found.clear();
    }
    const Vector3 at = game::coords(me);
    for (int i = 0; i < kPerFrame && g_at < g_all.size(); ++i) look(g_all[g_at++], at);
    if (g_at < g_all.size()) return;
    if (!g_said) util::log("loot: %d objects, %d of them pickups, %d that count", int(g_all.size()), g_pickups, int(g_found.size()));
    g_said = true;
    std::sort(g_found.begin(), g_found.end(), [](const Loot& a, const Loot& b) { return a.d < b.d; });
    g_loot = g_found;
    if (g_go) goThere();
    else if (g_vacuum) bring(me);
}

void draw() {
    if (!g_markers || ui::hidden()) return;
    int n = 0;
    for (const Loot& l : g_loot) {
        float x, y;
        if (l.d > float(g_distance) || ++n > kDrawn) break;
        if (!engine::screen::project({l.at.x, l.at.y, l.at.z + 0.2f}, &x, &y)) continue;
        const uint32_t colour = kKinds[l.kind].colour;
        ui::rect(x - ui::PX(4), y - ui::PY(4), ui::PX(8), ui::PY(8), 0x000000C0);
        ui::rect(x - ui::PX(3), y - ui::PY(3), ui::PX(6), ui::PY(6), colour);
        const std::string text = i18n::tr(kKinds[l.kind].name) + util::fmt("  %.0f m", l.d);
        ui::text(text, x + ui::PX(1), y - ui::PY(13), 0.0125f, 0x000000C0, 1);
        ui::text(text, x, y - ui::PY(14), 0.0125f, colour, 1);
    }
}

void reset() {
    g_markers = g_vacuum = false;
    again();
}

int buildMenu() {
    const int id = ui::create("Loot");
    auto fresh = [] { again(); };
    const auto offIf = [why = vhx::why(vhx::Feature::WorldList), ok = nativesOk()](ui::Menu& m) {
        m.offIf(why);
        if (!ok) m.na();
    };
    ui::Menu& m = ui::get(id);
    m
        .toggle("Loot Markers", &g_markers, "A small marker and a name on things you can pick up near you: cash, valuables, weapons, ammo, "
                                            "collectibles. Never a mission's things, or what somebody holds.", fresh).markNew("0.15.1").exp();
    offIf(m);
    m
        .integer("Loot Distance", &g_distance, 10, 200, 10, "%d m", "How far away loot still gets a marker.").markNew("0.15.1")
        .list("Loot to Show", &g_show, {"Everything", "Cash & Valuables", "Guns & Ammo", "Collectibles"},
              "What gets a marker, and what the vacuum brings.", fresh).markNew("0.15.1")
        .action("Go to Nearest", "Teleports you to the nearest loot of the kind Loot to Show is set to, also with the markers off. Undo "
                                 "Last Teleport brings you back.", goNearest).markNew("0.15.1").exp();
    offIf(m);
    m
        .toggle("Loot Vacuum", &g_vacuum, "Brings loot near you to your feet while you're on foot, each thing once. You still pick it up "
                                          "yourself.", fresh).markNew("0.15.1").exp();
    offIf(m);
    m.integer("Vacuum Reach", &g_reach, 2, 15, 1, "%d m", "How near loot has to be for the vacuum to bring it.").markNew("0.15.1");
    return id;
}
}  // namespace loot
