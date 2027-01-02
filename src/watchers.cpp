// Kerosene - Visuals > Who Can See You (0.15.1): how many people see you now, and a mark over each of them. On the engine
// (core.h + engine.h only, no hook code).
//
// While one of the two rows is on, the people near you are judged five times a second. Somebody sees you when you're no
// farther off than the game says they see (45 m on a game build that doesn't say), within 60 degrees to either side of
// where they face or right beside them, and nothing stands between their eyes and your chest. That line is the one Aim
// Assist uses. It costs the most, so it comes last: at most eight a look, whoever has waited longest first. An answer counts
// until they're asked again, after half a second or, in a crowd, a little later.
//
// That's all it goes by. It doesn't know about darkness, bushes, crouching or disguises, or whether they care.
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace watchers {
namespace {
using engine::Handle;
using engine::Vec3;
namespace ent = engine::entity;
namespace pd = engine::ped;
namespace wd = engine::world;

constexpr size_t kMaxPeople = 128, kLinesALook = 8;
constexpr float kReach = 80.f, kUsualSight = 45.f, kBeside = 3.f;  // metres
constexpr float kHalfView = 0.5f;                                  // the cosine of 60 degrees
constexpr float kEyes = 0.62f, kChest = 0.3f, kOverHead = 1.15f;   // above a ped's origin, about its middle
constexpr double kLookEvery = 0.2, kKeep = 0.5, kSettle = 10.0, kNever = -1000.0;
constexpr uint32_t kGreen = 0x4CE06AFF, kOrange = 0xFF9A2EFF, kRed = 0xFF4848FF;  // as in Visuals' palette

struct Watcher {
    Handle ped;
    bool law = false;     // police, soldiers, guards
    bool facing = false;  // near enough and turned your way
    bool clear = false;   // nothing was in between when last asked
    bool sees = false;
    double askedAt = kNever, sawAt = kNever;
};

bool g_count = false, g_marks = false;  // the two rows
std::vector<Watcher> g_people;          // the living people near you who aren't on your side
int g_seen = 0, g_seenLaw = 0;
bool g_looked = false;                  // there's an answer to show
Handle g_me;
double g_nextLook = 0, g_lookFrom = 0;

void forget() {
    g_people.clear();
    g_looked = false;
}

// How far they see: the game's own number, when it's there and makes sense.
float sight(const Handle& p) {
    const float r = pd::seeingRange(p);
    return r > 1.f && r < 300.f ? r : kUsualSight;
}

bool rides(const Handle& p, const Handle& car) { return car.valid() && pd::inAnyVehicle(p) && pd::vehicleUsing(p) == car; }

// Is nothing between their eyes and your chest? Whoever sits in a car looks out of it: the line leaves that car alone and
// starts in front of their own head.
bool reaches(const Handle& p, const Handle& me, const Vec3& at, const Handle& car) {
    Vec3 from = ent::position(p);
    const Vec3 to{at.x, at.y, at.z + kChest};
    from.z += kEyes;
    Handle ignore = p;
    if (pd::inAnyVehicle(p)) {
        ignore = pd::vehicleUsing(p);
        const float k = 0.4f / std::max(1.f, engine::dist(from, to));
        from = {from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, from.z + (to.z - from.z) * k};
    }
    Vec3 hitAt;
    Handle hit;
    switch (wd::probe(from, to, ignore, &hitAt, &hit)) {
    case wd::Probe::Clear:
        return true;
    case wd::Probe::Hit:  // you, your car or somebody in it. No wall gets within 0.3 m of your middle: that's you too
        return hit == me || hit == p || (car.valid() && hit == car) || (hit.valid() && rides(hit, car)) ||
               engine::dist(hitAt, to) < 0.3f;
    default: {
        static bool s_said = false;
        if (!s_said) util::log("who can see you: the game gave no line-of-sight answer; walls aren't seen");
        s_said = true;
        return true;
    }
    }
}

void look(double now, const Handle& me) {
    const Vec3 at = ent::position(me);
    const Handle car = pd::inAnyVehicle(me) ? wd::playerVehicle() : Handle{};
    const Handle yours[] = {me, wd::storyCharacter(), wd::lead(true), wd::lead(false)};
    std::vector<Watcher> before;
    before.swap(g_people);
    std::vector<size_t> due;  // they face you, and their line has to be asked again
    auto add = [&](const Handle& p) {
        if (g_people.size() >= kMaxPeople || !p.valid()) return;
        for (const Handle& y : yours)
            if (p == y) return;
        for (const Watcher& w : g_people)
            if (w.ped == p) return;
        if (!ent::exists(p) || bodyguards::isBodyguard(p)) return;
        const Vec3 pos = ent::position(p);
        const float d = engine::dist(pos, at);
        if (!(d <= kReach)) return;
        Watcher w;
        const auto known = std::find_if(before.begin(), before.end(), [&](const Watcher& o) { return o.ped == p; });
        if (known != before.end()) {
            w = *known;
        } else {
            if (visuals::isAnimal(p)) return;
            w.ped = p;
            w.law = visuals::isLaw(p);
        }
        const float h = ent::heading(p), dx = at.x - pos.x, dy = at.y - pos.y;  // in a car: the way the car faces
        const bool turned = dy * std::cos(h) - dx * std::sin(h) >= kHalfView * std::sqrt(dx * dx + dy * dy);
        w.facing = d <= kBeside || (turned && d <= sight(p));
        if ((w.facing || w.sees) && (pd::isDown(p) || pd::isRagdoll(p) || rides(p, car))) return;
        if (w.facing && now - w.askedAt >= kKeep) due.push_back(g_people.size());
        if (!w.facing && now - w.sawAt > kKeep) {  // turned away: asked anew when they turn back
            w.clear = false;
            w.askedAt = kNever;
        }
        g_people.push_back(w);
    };
    const std::vector<Handle> around = wd::nearbyPeds(kReach, int(2 * kMaxPeople));  // animals among them don't count
    for (const Handle& p : around) add(p);
    for (const Watcher& w : before) add(w.ped);  // once found, they stay until they're gone or out of reach
    // On a ViceHook that can't list everybody who's loaded, the game's list of who's near you is short (about 16 people).
    // When it's full, those of its farthest few reach further.
    if (around.size() >= 12)
        for (size_t i = around.size() - 4; i < around.size() && g_people.size() < kMaxPeople; ++i)
            for (const Handle& p : wd::pedsNear(around[i], 16)) add(p);

    std::stable_sort(due.begin(), due.end(), [](size_t a, size_t b) { return g_people[a].askedAt < g_people[b].askedAt; });
    if (due.size() > kLinesALook) due.resize(kLinesALook);
    for (size_t i : due) {
        Watcher& w = g_people[i];
        w.askedAt = now;
        w.clear = reaches(w.ped, me, at, car);
        if (!w.clear) w.sawAt = kNever;  // something's in between: that counts at once
    }
    g_seen = g_seenLaw = 0;
    for (Watcher& w : g_people) {
        if (w.facing && w.clear) w.sawAt = now;
        w.sees = now - w.sawAt <= kKeep;  // half a second longer, so the count doesn't flicker at the edge of their view
        if (!w.sees) continue;
        ++g_seen;
        if (w.law) ++g_seenLaw;
    }
    g_looked = true;
}

// A small eye: a bar with a dark edge, thicker in the middle, and a dark pupil.
void eye(float x, float y, uint32_t c) {
    const float u = 0.0017f, v = u / ui::winAspect(), a = visuals::opacity();
    auto bar = [&](float halfW, float halfH, uint32_t rgb) {
        ui::rect(x - halfW * v, y - halfH * u, 2.f * halfW * v, 2.f * halfH * u, (rgb & 0xFFFFFF00u) | uint32_t(255.f * a));
    };
    bar(6.5f, 1.8f, 0x101018FF);
    bar(4.5f, 3.2f, 0x101018FF);
    bar(5.8f, 1.1f, c);
    bar(3.8f, 2.5f, c);
    bar(1.2f, 1.8f, 0x101018FF);
}
}  // namespace

int buildMenu() {
    const int id = ui::create("Who Can See You");
    ui::get(id).newIn = "0.15.1";
    ui::get(id)
        .toggle("Count Who Sees You", &g_count,
                "A line at the top of the screen: how many people within 80 m see you now, red when police, soldiers or guards "
                "are among them. It goes by how far they see, where they face and what stands in between. It doesn't know about "
                "darkness, bushes, crouching or disguises, or whether they care.")
        .toggle("Mark Who Sees You", &g_marks,
                "A small eye over everyone who sees you now: red for police, soldiers and guards, orange for the others.");
    return id;
}

void tick(double now) {
    if (!g_count && !g_marks) {  // nothing is asked of the game
        forget();
        g_me = {};
        g_nextLook = g_lookFrom = 0;
        return;
    }
    if (now < g_nextLook) return;
    g_nextLook = now + kLookEvery;
    const Handle me = wd::player();
    const bool here = me.valid() && !ent::isDead(me);
    // No player, dying or another character: the game gets the ten seconds it takes to settle, as with the other visuals.
    if (!here || (g_me.valid() && me != g_me)) g_lookFrom = now + kSettle;
    g_me = here ? me : Handle{};
    // A cutscene, or any other camera but Kerosene's own: nobody to hide from.
    if (now < g_lookFrom || !(wd::ownView() || freecam::active())) return forget();
    look(now, me);
}

void draw() {
    if (!g_looked || visuals::hidden()) return;
    if (g_count) {
        std::string s = i18n::tr("Nobody can see you");
        if (g_seenLaw) s = util::fmt(i18n::tr("Seen by %d (%d police)").c_str(), g_seen, g_seenLaw);
        else if (g_seen) s = util::fmt(i18n::tr("Seen by %d").c_str(), g_seen);
        visuals::text(s, 0.5f, 0.06f, g_seenLaw ? kRed : g_seen ? kOrange : kGreen);
    }
    if (!g_marks) return;
    for (const Watcher& w : g_people) {
        if (!w.sees || !ent::exists(w.ped)) continue;
        const Vec3 p = ent::position(w.ped);
        float x, y;
        if (engine::screen::project({p.x, p.y, p.z + kOverHead}, &x, &y)) eye(x, y, w.law ? kRed : kOrange);
    }
}

void off() { g_count = g_marks = false; }
}  // namespace watchers
