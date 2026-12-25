// Kerosene - your car's trunk (0.15.1): every weapon into it, and its weapons onto your body.
//
// After Menyoo's "Unlock All Weapons in Trunk / Stash" and "Pull Trunk Weapons to Hand" (menyoo-dx12 4.3.1, MIT;
// release/THIRD-PARTY.txt). Taken from it: a car's trunk is an inventory of its own, reached from the car and filled the way
// yours is. The code is Kerosene's.
//  * The car is the one you're in, else your last one. A native without a name (0xE4281958371DFEEC) gives the id of its
//    trunk's inventory: read in the game file, it goes from the car to its inventory part and returns that one's id, or -1
//    when any of it is missing. The game's item count native takes that id as it takes yours.
//  * Into the trunk: the transaction Add All to Wardrobe books its pieces with, here on the trunk's inventory
//    (wallet::addItemIn). One weapon to a transaction, and the next one only when the count shows the last, 0.6 s later: Add
//    All to Wardrobe crashed the game with 0.25 s between its transactions and ran through with 0.6 s (wardrobe.cpp). The
//    first weapon that isn't there after 3 s ends the run.
//  * Onto your body: Give Weapons' own give, one after the other and only into a free place (weapons::giveFree).
// Only as Jason or Lucia, and only after a Yes on its page: what's added is saved with your game.
#include "kerosene.h"

#include <algorithm>
#include <string>
#include <vector>

namespace trunkguns {
std::function<int(int inventory, uint32_t weapon)> simAdd;

namespace {
constexpr uint64_t kTrunkOf = 0xE4281958371DFEECull;  // INVENTORY::_0xE4281958371DFEEC(vehicle) -> inventory id
bool g_running = false, g_stop = false;
int g_done = 0, g_total = 0;   // the fill, for its row
std::vector<uint32_t> g_late;  // weapons that never showed up in the trunk: tried last from then on

struct Trunk { int inv = -1; std::string car, why; };  // why: there's no trunk to use

Trunk find() {
    Trunk t;
    if (game::transformed() || wardrobe::inventoryOf(game::me()) == -1) { t.why = i18n::tr("Only as Jason or Lucia"); return t; }
    Vehicle v = game::vehicle();
    if (!game::exists(v)) v = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    if (!game::exists(v)) { t.why = i18n::tr("You're in no car and have no last one"); return t; }
    t.car = models::vehicleName(game::modelOf(v));
    if (t.car.empty()) t.car = i18n::tr("Your car");
    if (!game::nativeOk(kTrunkOf)) { t.why = i18n::tr("not available on this game build"); return t; }
    t.inv = INVENTORY::_0xE4281958371DFEEC(v);
    if (t.inv == 0 || t.inv == -1) t.why = util::fmt(i18n::tr("%s: no trunk for weapons").c_str(), t.car.c_str());
    return t;
}
bool holds(const Trunk& t, uint32_t w) { return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(t.inv, w, FALSE) > 0; }

// One weapon in, and waited for. 1 it's in the trunk, 0 the trunk has no place for it, -1 it isn't there after 3 s or the
// game didn't take it, -2 this build has no transaction code.
int put(const Trunk& t, uint32_t w) {
    util::log("trunk: adding %s (%08X)", weapons::label(w).c_str(), w);
    int r = 0;
    for (int tries = 0; tries < 20; ++tries) {
        r = wallet::addItemIn(t.inv, w);
        if (r == -3 && simAdd) r = simAdd(t.inv, w);
        if (r != 2 || g_stop) break;
        WAIT(600);  // no transaction to have right now: the same weapon again in a moment
    }
    const double until = util::now() + 3.0;
    while (r == 0 && !holds(t, w) && util::now() < until) WAIT(0);
    if (r == 0 && holds(t, w)) return 1;
    util::log("trunk: %s", r == 0 ? "it isn't there after 3 s" : r == 5 ? "no place for it" : util::fmt("not added (%d)", r).c_str());
    return r == 5 ? 0 : r == -1 || r == -3 ? -2 : -1;
}

void fill() {
    const Trunk t = find();
    if (!t.why.empty()) return util::notify("%s", t.why.c_str());
    const Ped me = game::me();
    std::vector<uint32_t> todo;
    int had = 0, noPlace = 0;
    for (uint32_t w : weapons::catalog(true)) {
        if (holds(t, w)) ++had;
        else todo.push_back(w);
    }
    std::stable_partition(todo.begin(), todo.end(), [](uint32_t w) { return std::find(g_late.begin(), g_late.end(), w) == g_late.end(); });
    g_total = int(todo.size());
    std::string ended;
    for (uint32_t w : todo) {
        if (g_stop) ended = i18n::tr("Stopped");
        else if (game::me() != me || find().inv != t.inv) ended = i18n::tr("Stopped: another car or another character");
        if (!ended.empty()) break;
        const int r = put(t, w);
        if (r == -2) return util::notify("%s: not available in this game build", i18n::tr("Unlock All Weapons in Trunk").c_str());
        if (r < 0) {
            g_late.push_back(w);
            ended = g_stop ? i18n::tr("Stopped") : util::fmt(i18n::tr("Stopped: the game didn't take the %s").c_str(), weapons::label(w).c_str());
            break;
        }
        if (r) ++g_done;
        else ++noPlace;
        WAIT(r ? 600 : 100);
    }
    util::notify("%s: %d weapons added to the trunk, %d were in it, %d have no place in it", t.car.c_str(), g_done, had, noPlace);
    if (!ended.empty()) util::notify("%s", ended.c_str());
}

void pull() {
    const Trunk t = find();
    if (!t.why.empty()) return util::notify("%s", t.why.c_str());
    const Ped me = game::me();
    int held = 0, got = 0, missed = 0;
    uint32_t first = 0;
    for (uint32_t w : weapons::catalog(false)) {
        if (g_stop || missed == 3 || game::me() != me) break;
        if (!holds(t, w)) continue;
        ++held;
        const int r = weapons::giveFree(me, w);
        if (r > 0 && !first) first = w;
        got += r > 0;
        missed += r < 0;
        WAIT(0);
    }
    if (first) weapons::equip(me, first);
    if (!held) util::notify("%s: no weapons in the trunk", t.car.c_str());
    else util::notify("%s: %d weapons from the trunk are on you now", t.car.c_str(), got);
}

void start(const char* label, void (*job)()) {
    if (g_running) return util::notify("Still working on the last request");
    g_running = true;
    g_stop = false;
    g_done = g_total = 0;
    if (!jobs::post(label, [job] { job(); g_running = false; })) g_running = false;
}
void stop() {
    if (!g_running) return util::notify("Nothing is running");
    g_stop = true;
}
// The car and what its trunk holds, for the pages: read once a second.
std::string carText() {
    static double s_at = -1;
    static std::string s_text;
    const double now = util::now();
    if (s_at >= 0 && now >= s_at && now - s_at < 1.0) return s_text;
    s_at = now;
    const Trunk t = find();
    int n = 0;
    if (t.why.empty()) for (uint32_t w : weapons::catalog(false)) n += holds(t, w);
    return s_text = t.why.empty() ? util::fmt(i18n::tr("%s: %d weapons").c_str(), t.car.c_str(), n) : t.why;
}
}  // namespace

void rows(ui::Menu& m) {
    const int fillPage = ui::create("Unlock All Weapons in Trunk"), pullPage = ui::create("Pull Trunk Weapons to Hand");
    ui::get(fillPage)
        .info("Your Car", "The car you're in, or your last one, and how many weapons its trunk holds.", carText)
        .action("Yes, Fill the Trunk", "Adds every weapon from pistols to bats and tools that isn't in it, one after the other. "
                "It takes about a minute. Once the game saves, they stay in.", [] { start("Filling the trunk", fill); })
        .val([] { return g_total ? util::fmt("%d / %d", g_done, g_total) : std::string(); })
        .exp()
        .action("Stop", "Stops after the weapon it's working on. What's done stays.", stop);
    ui::get(pullPage)
        .info("Your Car", "The car you're in, or your last one, and how many weapons its trunk holds.", carText)
        .action("Yes, Take Them", "Fills your free places: 2 long guns, 2 handguns, a melee weapon and a throwable. Nothing you "
                "carry is swapped or dropped, and the trunk keeps its own.", [] { start("Taking weapons from the trunk", pull); })
        .exp()
        .action("Stop", "Stops after the weapon it's working on. What's done stays.", stop);
    ui::get(fillPage).newIn = ui::get(pullPage).newIn = "0.15.1";
    m.link("Unlock All Weapons in Trunk", fillPage, "Puts every weapon into your car's trunk, since you can carry only six. Opens a "
           "page that asks first.")
        .exp()
        .markNew("0.15.1")
        .link("Pull Trunk Weapons to Hand", pullPage, "Puts weapons from your car's trunk on you, into your free places. Opens a page "
              "that asks first.")
        .exp()
        .markNew("0.15.1");
}
void off() { g_stop = true; }
}  // namespace trunkguns
