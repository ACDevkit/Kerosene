// Kerosene - Enemies (0.15.6, NPC Inspector > Enemies): the health and the aim of everybody hostile to you, and an end to
// the fight. On the engine (core.h + engine.h, no hook code).
//
// Who is hostile: hostile.cpp, as for the ESP and Aim Assist, so never you, Jason and Lucia, your guards or your passengers.
//
// Enemy Health changes somebody once, when they first are hostile: their health now and their most by the same share. Somebody
// already hurt isn't healed by it. Enemies Can't Aim sets their accuracy (SET_PED_ACCURACY) to 0. A fight starting can set
// it again, so it's looked at every half second, and what the game set is what they get back. Both are given back when the row
// goes off, when they are no longer hostile (their aim), with Turn Everything Off and before a reload.
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace enemies {
namespace {
using engine::Handle;
namespace eng = engine;

constexpr float kReach = 100.f, kDefeatReach = 80.f;  // m
constexpr int kMost = 256;                            // people looked at, the nearest first; 0.15.0 finds everybody who's loaded
constexpr int kPercent[] = {100, 25, 50, 200, 400};
const char* const kPercentNames[] = {"Normal", "25%", "50%", "200%", "400%"};

int g_health = 0;  // into kPercent
bool g_cantAim = false;
double g_next = 0;

struct Changed {
    Handle ped;
    int own = 0, ours = 0;  // their most health before and after; for the aim: their accuracy
    int had = 0, left = 0;  // their health before and after
};
std::vector<Changed> g_healths, g_aims;

Changed* find(std::vector<Changed>& all, const Handle& p) {
    for (Changed& c : all)
        if (c.ped == p) return &c;
    return nullptr;
}

void healthBack(const Changed& c) {
    if (!eng::entity::exists(c.ped) || eng::entity::isDead(c.ped) || eng::entity::maxHealth(c.ped) != c.ours) return;  // the game's since
    const int now = eng::entity::health(c.ped);
    eng::entity::setHealth(c.ped, c.own);  // their most, and full
    const int share = int(std::lround(double(now) * c.own / c.ours));
    eng::entity::setHealthBy(c.ped, now == c.left ? c.had : std::clamp(share, 1, c.own), Handle{});
}
void aimBack(const Changed& c) {
    if (eng::entity::exists(c.ped) && eng::ped::accuracy(c.ped) == 0) eng::ped::setAccuracy(c.ped, c.own);
}
void healthsBack() {
    for (const Changed& c : g_healths) healthBack(c);
    g_healths.clear();
}
void aimsBack() {
    for (const Changed& c : g_aims) aimBack(c);
    g_aims.clear();
}

// Also ViceHook's unload handler (util::onPluginUnload): the rows stay as they are, the reloaded Kerosene does it again.
void giveBack() {
    healthsBack();
    aimsBack();
    g_next = 0;
}

// atOnce: for a key press. Somebody nobody has asked about yet is looked at right away, not when their turn comes.
std::vector<Handle> around(float reach, bool atOnce = false) {
    std::vector<Handle> out;
    for (const Handle& p : eng::world::nearbyPeds(reach, kMost))
        if ((atOnce ? hostile::isNow(p) : hostile::is(p)) && eng::entity::exists(p) && !eng::ped::isKilled(p)) out.push_back(p);
    return out;
}

void healthOf(const Handle& p) {
    if (find(g_healths, p)) return;
    const int most = eng::entity::maxHealth(p), now = eng::entity::health(p);
    if (most <= 0 || now <= 0) return;
    // Somebody on their feet stays above the line under which people count as down, however badly hurt they are.
    const int up = eng::ped::downHealth() + 1, ours = std::max(up, most * kPercent[g_health] / 100);
    const int left = std::clamp(int(std::lround(double(now) * ours / most)), std::min(now, up), ours);
    eng::entity::setHealth(p, ours);
    if (left < ours) eng::entity::setHealthBy(p, left, Handle{});
    g_healths.push_back({p, most, ours, now, left});
}

void aimOf(const Handle& p) {
    if (!eng::ped::isHuman(p)) return;
    const int now = eng::ped::accuracy(p);
    Changed* c = find(g_aims, p);
    if (now <= 0) return;  // ours already, or no aim to begin with
    if (c) c->own = now;   // the game set its own since: that's theirs from now on
    else g_aims.push_back({p, now, 0});
    eng::ped::setAccuracy(p, 0);
}

void defeat() {
    int n = 0;
    for (const Handle& p : around(kDefeatReach, true)) {
        eng::entity::setHealthBy(p, 0, Handle{});
        ++n;
    }
    util::log("enemies: %d defeated", n);
    if (n) util::notify("Enemies defeated: %d", n);
    else util::notify("Nobody hostile to you is near");
}
}  // namespace

void tick(double now) {
    if ((!g_health && !g_cantAim) || now < g_next) return;
    g_next = now + 0.5;
    for (size_t i = 0; i < g_aims.size();) {  // gone, or not hostile any more: their own aim back
        if (hostile::is(g_aims[i].ped) && eng::entity::exists(g_aims[i].ped)) {
            ++i;
            continue;
        }
        aimBack(g_aims[i]);
        g_aims.erase(g_aims.begin() + long(i));
    }
    g_healths.erase(std::remove_if(g_healths.begin(), g_healths.end(), [](const Changed& c) { return !eng::entity::exists(c.ped); }),
                    g_healths.end());
    for (const Handle& p : around(kReach)) {
        if (g_health) healthOf(p);
        if (g_cantAim) aimOf(p);
    }
}

void reset() {
    g_health = 0;
    g_cantAim = false;
    giveBack();
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    const int page = ui::create("Enemies", "enemies");
    ui::get(page).newIn = "0.15.6";
    ui::get(page)
        .list("Enemy Health", &g_health, std::vector<std::string>(std::begin(kPercentNames), std::end(kPercentNames)),
              "How much health people hostile to you have, against their own: less for easier fights, more for harder ones. "
              "Normal: theirs again.",
              [] {
                  healthsBack();
                  g_next = 0;
              })
        .exp()
        .toggle("Enemies Can't Aim", &g_cantAim, "People hostile to you miss nearly every shot. Off, or once they aren't "
                "hostile any more, they aim as before.",
                [] {
                    if (g_cantAim) g_next = 0;
                    else aimsBack();
                })
        .exp()
        .action("Defeat Nearby Enemies", "Everybody hostile to you within 80 m drops, a mission's enemies too.", defeat)
        .exp();
    return page;
}
}  // namespace enemies
