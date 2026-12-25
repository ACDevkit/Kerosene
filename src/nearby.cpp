// Kerosene - World > Traffic & Peds > Everyone Nearby (0.15.1): what everyone around you does, in one press (hands up,
// cower, drivers out, cars blown up) or for as long as it's set (their pace, the cash they carry), and one person
// restrained.
//
// Who is meant: the street's own people and what Kerosene spawned (game::streetEntity). Never you and yours (your
// character, your bodyguards, who rides with you), Jason or Lucia, a story mission's own, an animal, a child or the dead.
//
// The natives on 1.0.2.1:
//   SET_PED_MONEY and GET_PED_MONEY (ped, dollars, 16 bits) check the ped, but not the record they use, which only
//   people have.
//   SET_PED_MOVE_RATE_OVERRIDE (ped, rate) checks both and ignores a rate below 0 or above 1.15. It stays until
//   0xA61F8F084BE6748A (no name in the SDK) clears it.
//   SET_ENABLE_HANDCUFFS (ped, on, BOOL) checks the ped's parts only with its last argument TRUE. The bound ankles have
//   no such way, so they're left out.
//   TASK_LEAVE_VEHICLE checks the ped and the vehicle. The rest at 0 is an ordinary way out.
// Restrain Nearest Ped and Free Restrained Ped: the idea and the steps from Menyoo, MIT (release/THIRD-PARTY.txt).
#include "kerosene.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace nearby {
namespace {
// The natives behind the rows: a row whose native this game build doesn't have shows N/A.
namespace id {
constexpr uint64_t SET_PED_MONEY = 0x797B3E4A563769F1ull, GET_PED_MONEY = 0x45784518C096EBA4ull;
constexpr uint64_t SET_PED_MOVE_RATE_OVERRIDE = 0x5AF5C62EF7A407F0ull, CLEAR_PED_MOVE_RATE_OVERRIDE = 0xA61F8F084BE6748Aull;
constexpr uint64_t SET_ENABLE_HANDCUFFS = 0x2A9ABD0520E5074Aull, TASK_LEAVE_VEHICLE = 0x5B6F41FD2C24319Eull;
constexpr uint64_t EXPLODE_VEHICLE = 0x13A896288A231261ull, IS_THIS_MODEL_A_TRAIN = 0x3E120E8B03F73707ull;
}  // namespace id

constexpr float kKeepReach = 60.f, kLetGo = 80.f;  // metres: whose pace and cash are changed, and where they get their own back
constexpr float kRestrainReach = 14.f;
constexpr size_t kMost = 128;     // people or cars at once, the nearest first
constexpr int kTaskMs = 15000;    // hands up, cower
constexpr int kPocketCash = 5000; // dollars: four of them fill your wallet (the game's limit is $20,000)

// ---- who ----
enum class Who { Street, Mission, Spared };  // anyone; a story mission's or a scene's own; see the top
Who who(const Ped& p) {
    if (!game::exists(p) || world::isYours(p)) return Who::Spared;
    if (!engine::ped::isHuman(toHandle(p)) || engine::ped::isKilled(toHandle(p))) return Who::Spared;
    const uint64_t model = game::modelOf(p);
    const char body = wearlook::bodyOf(model);
    if (body == 'k' || body == 'i' || game::leadOfModel(model) >= 0) return Who::Spared;
    return game::streetEntity(p) ? Who::Street : Who::Mission;
}
// The street's people on foot within r. left: how many were left alone as a mission's own.
std::vector<Ped> onFoot(float r, int* left = nullptr) {
    std::vector<Ped> found, out;
    world::around(r, kMost, &found, nullptr);
    for (const Ped& p : found) {
        if (engine::ped::inAnyVehicle(toHandle(p))) continue;
        const Who w = who(p);
        if (w == Who::Street) out.push_back(p);
        else if (w == Who::Mission && left) ++*left;
    }
    return out;
}
Ped nearest(const std::vector<Ped>& from) {
    const Vector3 at = game::coords(game::me());
    Ped best;
    float least = 0;
    for (const Ped& p : from) {
        if (!game::exists(p)) continue;
        const float d = game::dist(game::coords(p), at);
        if (!best.valid() || d < least) best = p, least = d;
    }
    return best;
}

// ---- one press ----
int g_reach = 30;  // metres
void said(const char* what, int n, int left) {
    const std::string s = util::fmt(i18n::tr(what).c_str(), n);
    if (left) util::notify("%s (%d left alone: a mission's or yours)", s.c_str(), left);
    else util::notify("%s", s.c_str());
}
void handsUp() {
    int n = 0, left = 0;
    for (const Ped& p : onFoot(float(g_reach), &left)) TASK::TASK_HANDS_UP(p, kTaskMs, game::me(), -1, 0), ++n;
    said("Hands up: %d", n, left);
}
void cower() {
    int n = 0, left = 0;
    for (const Ped& p : onFoot(float(g_reach), &left)) TASK::TASK_COWER(p, kTaskMs, game::me(), 0), ++n;
    said("Cowering: %d", n, left);
}
void ejectDrivers() {
    std::vector<Vehicle> cars;
    world::around(float(g_reach), kMost, nullptr, &cars);
    int n = 0, left = 0;
    for (const Vehicle& v : cars) {
        if (!game::exists(v)) continue;
        const Ped driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
        const Who w = who(driver);
        if (w == Who::Spared) continue;
        if (w == Who::Mission) { ++left; continue; }
        TASK::TASK_LEAVE_VEHICLE(driver, v, 0, Entity{}, 0, 0);
        ++n;
    }
    said("Drivers getting out: %d", n, left);
}
// Never the one you're in (around() leaves it out) or were in last, a train, or one with someone in it who is to be left
// alone. 24 at most: each is an explosion in the same frame.
void blowUp() {
    std::vector<Vehicle> cars;
    world::around(float(g_reach), 24, nullptr, &cars);
    const Vehicle last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    int n = 0, left = 0;
    for (const Vehicle& v : cars) {
        if (!game::exists(v) || v == last || ENTITY::IS_ENTITY_DEAD(v)) continue;
        if (vh::invoke<uint64_t>(id::IS_THIS_MODEL_A_TRAIN, game::modelOf(v)) & 0xFF) continue;  // the full model key
        bool street = game::streetEntity(v);
        for (int seat = -1; seat < 3 && street; ++seat) {
            const Ped in = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            street = !game::exists(in) || who(in) == Who::Street;
        }
        if (!street) { ++left; continue; }
        VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{});
        ++n;
    }
    said("Vehicles blown up: %d", n, left);
}

// ---- Restrain Nearest Ped, Free Restrained Ped ----
std::vector<Ped> g_restrained;
void release(const Ped& p) {
    if (!game::exists(p)) return;
    PED::SET_ENABLE_HANDCUFFS(p, FALSE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);
}
void releaseAll() {
    for (const Ped& p : g_restrained) release(p);
    g_restrained.clear();
}
void restrain() {
    std::vector<Ped> found;
    for (const Ped& p : onFoot(kRestrainReach)) {
        const bool held = std::find(g_restrained.begin(), g_restrained.end(), p) != g_restrained.end();
        if (!held && wearlook::bodyOf(game::modelOf(p))) found.push_back(p);  // a body the data doesn't know could be a child's
    }
    const Ped p = nearest(found);
    if (!p.valid()) return util::notify("Nobody to restrain within 14 m");
    TASK::TASK_HANDS_UP(p, 60000, game::me(), -1, 0);
    PED::SET_ENABLE_HANDCUFFS(p, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    g_restrained.push_back(p);
    util::notify("Restrained: Free Restrained Ped lets them go");
}
void freeNearest() {
    const Ped p = nearest(g_restrained);
    release(p);
    auto done = [&p](const Ped& r) { return r == p || !game::exists(r); };
    g_restrained.erase(std::remove_if(g_restrained.begin(), g_restrained.end(), done), g_restrained.end());
    if (!p.valid()) return util::notify("Nobody is restrained");
    util::notify("Freed (%d still restrained)", int(g_restrained.size()));
}

// ---- People's Walk Speed, Rich NPC Pockets: who was changed, and their own cash (-1: not changed) ----
struct Changed {
    Ped p;
    bool paced = false;
    int cash = -1;
};
std::vector<Changed> g_changed;
float g_pace = 1.f;  // 1: everyone's own
bool g_rich = false;
double g_next = 0;
bool paceSet() { return std::fabs(g_pace - 1.f) > 0.001f; }

void ownPace(Changed& c) {
    if (c.paced && game::exists(c.p)) PED::_0xA61F8F084BE6748A(c.p);
    c.paced = false;
}
void ownCash(Changed& c) {  // taken or dropped since: left alone
    if (c.cash >= 0 && game::exists(c.p) && int(PED::GET_PED_MONEY(c.p)) == kPocketCash) PED::SET_PED_MONEY(c.p, c.cash);
    c.cash = -1;
}
void giveBack(bool all) {  // all: a plugin reload, where the options stay on
    for (Changed& c : g_changed) {
        if (all || !paceSet()) ownPace(c);
        if (all || !g_rich) ownCash(c);
    }
    auto own = [](const Changed& c) { return !c.paced && c.cash < 0; };
    g_changed.erase(std::remove_if(g_changed.begin(), g_changed.end(), own), g_changed.end());
    g_next = 0;
}
// ViceHook's unload handler (util::onPluginUnload): nobody left restrained, slowed or rich by a reload.
void unloadNow() {
    giveBack(true);
    releaseAll();
}
}  // namespace

// Once a second while one of the two is on: who is far away, gone or yours by now (recruited) is let go, who is new is
// changed. The dead keep the cash, for you to find.
void tick(double now) {
    if (now < g_next || (!paceSet() && !g_rich)) return;
    g_next = now + 1.0;
    const Ped me = game::me();
    if (!game::exists(me)) return;
    const Vector3 at = game::coords(me);
    for (size_t i = g_changed.size(); i-- > 0;) {
        Changed& c = g_changed[i];
        if (game::exists(c.p) && game::dist(game::coords(c.p), at) <= kLetGo && !world::isYours(c.p)) continue;
        ownPace(c);
        ownCash(c);
        g_changed.erase(g_changed.begin() + std::ptrdiff_t(i));
    }
    std::vector<Ped> found;
    world::around(kKeepReach, kMost, &found, nullptr);
    for (const Ped& p : found) {
        if (g_changed.size() >= kMost) break;
        const bool known = std::any_of(g_changed.begin(), g_changed.end(), [&p](const Changed& c) { return c.p == p; });
        if (!known && who(p) == Who::Street) g_changed.push_back(Changed{p});
    }
    for (Changed& c : g_changed) {
        if (paceSet()) {
            PED::SET_PED_MOVE_RATE_OVERRIDE(c.p, g_pace);
            c.paced = true;
        }
        if (g_rich && c.cash < 0) {
            c.cash = int(PED::GET_PED_MONEY(c.p));
            PED::SET_PED_MONEY(c.p, kPocketCash);
        }
    }
}

void reset() {
    g_pace = 1.f;
    g_rich = false;
    unloadNow();
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&unloadNow);
    (void)s_unloadHandler;
    const int page = ui::create("Everyone Nearby");
    ui::Menu& m = ui::get(page);
    m.newIn = "0.15.1";  // NEW on its link until it's opened
    auto needs = [&m](std::initializer_list<uint64_t> natives) {
        const bool ok = std::all_of(natives.begin(), natives.end(), [](uint64_t n) { return game::nativeOk(n); });
        if (ok) m.exp(); else m.na();
    };
    m.integer("Nearby Reach", &g_reach, 10, 60, 5, "%d m", "How far around you the next four rows reach. They leave you, your "
              "guards, Jason, Lucia, children and a story mission's own people alone.");
    m.action("Everyone Nearby: Hands Up", "Everyone on foot around you puts their hands up for 15 seconds.",
             [] { handsUp(); }).exp();
    m.action("Everyone Nearby: Cower", "Everyone on foot around you cowers for 15 seconds.", [] { cower(); }).exp();
    m.action("Eject Nearby Drivers", "Every driver around you gets out.", [] { ejectDrivers(); });
    needs({id::TASK_LEAVE_VEHICLE});
    m.action("Blow Up Cars Nearby", "Every vehicle around you explodes, with the people in it, but not the one you're in or "
             "drove last, your guards' or a mission's. The blasts hurt whoever is close, you too.", [] { blowUp(); });
    needs({id::EXPLODE_VEHICLE, id::IS_THIS_MODEL_A_TRAIN});
    m.action("Restrain Nearest Ped", "The nearest grown-up within 14 m puts their hands up, is handcuffed and can't move "
             "until you free them.", [] { restrain(); });
    needs({id::SET_ENABLE_HANDCUFFS});
    m.action("Free Restrained Ped", "Frees the nearest person you restrained.", [] { freeNearest(); });
    needs({id::SET_ENABLE_HANDCUFFS});
    m.real("People's Walk Speed", &g_pace, 0.5f, 1.15f, 0.05f, "x%.2f", "How fast the people within 60 m walk and run. x1.00 is "
           "their own pace, x1.15 the most the game allows.", [] { giveBack(false); });
    needs({id::SET_PED_MOVE_RATE_OVERRIDE, id::CLEAR_PED_MOVE_RATE_OVERRIDE});
    m.toggle("Rich NPC Pockets", &g_rich, "The people within 60 m carry $5,000 each. They get their own cash back when you're "
             "far from them, or when this is off.", [] { giveBack(false); });
    needs({id::SET_PED_MONEY, id::GET_PED_MONEY});
    return page;
}
}  // namespace nearby
