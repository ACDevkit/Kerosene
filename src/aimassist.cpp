// Kerosene - Weapons > Aim Assist (0.12.1): your shots go to the person nearest your crosshair, inside a circle around it.
//
// From selebate's pull request #29 (github.com/selebate), which he tested in game on LarpCity: the two silent-aim modes,
// the target filters, the FOV circle and lock indicator, the head and chest aim points, the line-of-sight check on the
// few people nearest the crosshair, and the bullet mode's check that the bullet landed. Reworked on merge:
//  - on the engine (core.h + engine.h, no hook code), as bodyguards, the speedometer and Visuals are;
//  - the options are kept by Remember Options like every other page (no settings.ini keys of its own), so Turn
//    Everything Off, Forget Remembered Options, Reset Kerosene and Key Bindings treat it like the rest;
//  - who's nearest the crosshair is worked out 15 times a second and on the frame you fire (the lock just follows its
//    target in between); only the people inside the circle are checked further (dead, bodyguard, in your vehicle, the
//    filter), and only those left get a line-of-sight test (three at most). The scan of who's around runs 4 times a
//    second, keeps what it knew of each ped, and reaches past your own short list through 4 others' (#29 asked every
//    ped's list, every scan);
//  - nothing at all while the weapon in your hands isn't a gun (the circle hides too), and no lock is looked for when
//    neither the circle nor the indicator is shown, except on the frame you fire;
//  - the bullet mode checks each shot 0.15 s after it (#29 checked the next frame, before a bullet had always landed,
//    so a hit could be counted twice), keeps up to 16 shots in flight (a fast gun replaced #29's one), and a missed
//    shot made up for lowers what the next checks expect;
//  - the line-of-sight test ignores your vehicle while you're in one, counts a hit on the target's vehicle as seeing it,
//    and doesn't block every lock if the game gives no answer;
//  - "Police & Gangs" uses the ped list's real categories (police, SWAT, military, security, gangs, criminals);
//  - the log says when it starts and what a fallback did, not every shot.
// 0.14.0: shots with the menu open count (they were skipped, so it seemed to do nothing while you set it up), and the
// log says when Mode is changed.
// 0.15.6: who is hostile is hostile.cpp's rule, the one Ped ESP and the radar show; an animal is a target while it attacks
// you, and your partner never is. And from there:
//  - the aim points are the body's own bones, so they fit somebody crouching, sitting in a car or lying down;
//  - who's nearest the crosshair is judged by the whole body, not by the head or chest alone: the one you point at wins;
//  - somebody whose wanted part is hidden is aimed at where they show, one seen a moment ago is still a target, and cover
//    close to somebody hides them (within 0.65 m of the aim point it didn't count);
//  - bullets go to where a moving target will be when they get there;
//  - Camera mode: your own gun shoots, and the game's camera turns to the target while you aim.
// Not taken: "Force Native Lock-On (Pad)" (SET_PLAYER_TARGETING_MODE changes the game's own targeting setting, with no
// way back from the menu, and its arguments aren't confirmed for GTA VI).
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace aimassist {
namespace {
using engine::Handle;
using engine::Vec3;
namespace eng = engine;

enum Mode { kOff, kBullet, kDirect, kCamera };
enum Part { kHead, kChest, kStomach, kLegs, kNearestPart };
enum Filter { kHostile, kHostileLawGangs, kAll };
enum Priority { kCrosshair, kAttackers, kClosest };
constexpr int kMaxCandidates = 64, kMaxInFlight = 16;
constexpr int kMaxProbes = 3, kShotProbes = 6;  // line-of-sight tests in one look, and on the frame you fire
constexpr double kScanEvery = 0.25, kSelectEvery = 1.0 / 15.0, kShotGap = 0.05, kBulletCheck = 0.15, kForgetAnimals = 5.0;
constexpr double kSeenFor = 0.25;                    // somebody who showed that long ago still counts as in sight
constexpr double kYourTurnFor = 0.15;                // Camera mode waits this long after you turned the camera yourself
constexpr float kYourTurn = 0.15f;                   // the stick or mouse moved this much (of 1) is you turning it
constexpr float kBulletSpeed = 1000.f;               // m/s, about a rifle's: the game doesn't say
constexpr float kHeadUp = 0.62f;                     // the head above the ped's origin (Visuals' proportions)

// Where on the body a shot can go: between two of its bones, `past` metres beyond the second one. `up`: how far above the
// ped's origin that is when the bones can't be read.
struct Place {
    const char *from, *to;
    float share, past, up;
};
enum { kAtHead, kAtChest, kAtStomach, kAtLeftLeg, kAtRightLeg, kPlaces };
constexpr Place kBody[kPlaces] = {
    {"skel_neck1", "skel_head", 1.f, 0.09f, kHeadUp},  // the head bone is where the skull starts
    {"skel_neck1", "skel_pelvis", 0.35f, 0.f, 0.22f},
    {"skel_neck1", "skel_pelvis", 0.75f, 0.f, 0.f},
    {"skel_l_thigh", "skel_l_calf", 0.6f, 0.f, -0.4f},
    {"skel_r_thigh", "skel_r_calf", 0.6f, 0.f, -0.4f},
};

int g_mode = kOff, g_part = kHead, g_filter = kHostileLawGangs, g_fov = 12, g_maxDist = 100, g_damage = 100;
int g_smooth = 10, g_priority = kCrosshair, g_lead = 100;
bool g_los = true, g_showFov = true, g_showLock = true, g_keep = false;

struct Candidate {
    Handle ped;
    uint64_t model = 0;
    bool lawOrGang = false, animal = false;
    int place = kAtHead, next = 0;     // line of sight: the place on them that showed last, and which is tested next
    double seen = -1.0, tested = 0;    // when it showed; when they were tested last
};
struct Lock {
    Handle ped;
    uint64_t model = 0;
    bool animal = false;
    int place = kAtHead;
    Vec3 aim;                                    // that place on their body, now
    float sx = 0, sy = 0, distance = 0, radius = -1;  // on the screen; -1: off it
};
struct Shot {
    Handle target;
    uint32_t weapon = 0;
    int hpBefore = 0, damage = 0;
    Vec3 dir;
    double due = 0;
};

std::vector<Candidate> g_candidates;
std::vector<Handle> g_animals;  // not people: only one that attacks you is a target (0.15.6); asked again after kForgetAnimals
Lock g_lock;
std::vector<Shot> g_inFlight;
double g_nextScan = 0, g_nextSelect = 0, g_nextShot = 0, g_nextMissLog = 0, g_nextFallbackLog = 0, g_forgetAt = 0;
double g_lastTick = 0, g_handsOffUntil = 0;
float g_frame = 1.f / 60.f;  // the last frame's time
uint32_t g_weapon = 0;
bool g_armed = false, g_probeWarned = false, g_logged = false, g_cameraWarned = false;

void clearTracking() {
    g_lock = {};
    g_inFlight.clear();
    g_candidates.clear();
    g_animals.clear();
    g_nextScan = g_nextSelect = g_nextShot = 0;
    g_armed = false;
    g_weapon = 0;
}

bool lawOrGangCategory(const std::string& c) {
    for (const char* k : {"Police & Law", "SWAT & Tactical", "Military & Coast Guard", "Security & Guards", "Gangs",
                          "Criminals & Prisoners"})
        if (c == k) return true;
    return false;
}

// Who's around (4 times a second): living people within reach, not you, not your story character. What doesn't change
// about a ped (its model, category, being a person) is kept from the last scan, so a ped seen before costs one check.
void scan(double now, Handle me) {
    g_weapon = eng::weapon::held(me);
    g_armed = eng::weapon::isGun(g_weapon);
    std::vector<Candidate> prev;
    prev.swap(g_candidates);
    if (!g_armed) return;
    if (now >= g_forgetAt) {
        g_animals.clear();
        g_forgetAt = now + kForgetAnimals;
    }
    const Handle story = eng::world::storyCharacter();
    const Vec3 origin = eng::entity::position(me);
    const float reach = float(g_maxDist) + 15.f;
    auto add = [&](const Handle& p, bool inReach) {  // inReach: from your own list, already checked to be there and near
        if (int(g_candidates.size()) >= kMaxCandidates || !p.valid() || p == me || p == story) return;
        for (const Candidate& c : g_candidates)
            if (c.ped == p) return;
        const auto was = std::find_if(prev.begin(), prev.end(), [&](const Candidate& c) { return c.ped == p; });
        const bool animal = (was != prev.end() && was->animal) || std::find(g_animals.begin(), g_animals.end(), p) != g_animals.end();
        if (animal && !hostile::is(p)) return;
        if (!inReach && (!eng::entity::exists(p) || eng::dist(eng::entity::position(p), origin) > reach)) return;
        if (eng::entity::isDead(p)) return;
        if (was != prev.end()) {
            g_candidates.push_back(*was);
            return;
        }
        Candidate c{p, eng::entity::model(p), false, animal};
        const models::Model* m = models::find(models::PEDS, c.model);
        if (!animal && (!eng::ped::isHuman(p) || (m && m->category.rfind("Animals", 0) == 0))) {
            if (g_animals.size() < 128) g_animals.push_back(p);
            if (!hostile::is(p)) return;
            c.animal = true;
        }
        c.lawOrGang = !c.animal && m && lawOrGangCategory(m->category);
        g_candidates.push_back(c);
    };
    const std::vector<Handle> around = eng::world::nearbyPeds(float(g_maxDist), 4 * kMaxCandidates);  // the dead and animals among them don't count
    for (const Handle& p : around) add(p, true);
    // Your own nearby list is short (about 16 people). When it's full, the lists of the farthest few on it reach further.
    if (around.size() >= 12)
        for (size_t i = around.size() - 4; i < around.size() && int(g_candidates.size()) < kMaxCandidates; ++i)
            for (const Handle& p : eng::world::pedsNear(around[i], 16)) add(p, false);
}

// From the crosshair, in screen heights. false: not on the screen.
bool onScreen(Vec3 at, float* x, float* y) {
    float sx, sy;
    if (!eng::screen::project(at, &sx, &sy)) return false;
    *x = (sx - 0.5f) * ui::winAspect();
    *y = sy - 0.5f;
    return true;
}

// How far beside somebody's body the crosshair is (0: on it), in screen heights; -1: outside the circle for sure. The body
// is a line from the head through the hips (the ped's origin) to as far below, a third as wide to each side as it's long
// above the hips. An animal's origin is in its body: just that point. `zoom` is how many screen heights a metre is from a
// metre away; the first body tells, and those that can't reach the circle then cost one projection instead of two.
float beside(Vec3 hips, bool animal, float depth, float circle, float* zoom) {
    float x, y, hx, hy;
    const bool mid = onScreen(hips, &x, &y);
    const float off = mid ? std::hypot(x, y) : 0.5f;  // off the screen: half a screen height at least
    if (animal) return mid ? off : -1.f;
    if (*zoom > 0.f && off - circle > 1.2f * *zoom / std::max(depth, 0.5f)) return -1.f;
    const bool top = onScreen({hips.x, hips.y, hips.z + kHeadUp}, &hx, &hy);
    if (!mid || !top) return mid ? off : top ? std::hypot(hx, hy) : -1.f;
    const float dx = x - hx, dy = y - hy, len = std::hypot(dx, dy);
    const float t = len > 0.f ? std::clamp(-(hx * dx + hy * dy) / (len * len), 0.f, 2.f) : 0.f;
    *zoom = len * depth / kHeadUp;
    return std::max(0.f, std::hypot(hx + dx * t, hy + dy * t) - 0.35f * len);
}

Vec3 placeOn(const Handle& ped, bool animal, int place, Vec3 hips) {
    if (animal) return hips;
    const Place& p = kBody[place];
    Vec3 a, b;
    if (!eng::entity::bone(ped, p.from, &a) || !eng::entity::bone(ped, p.to, &b) || eng::dist(b, hips) > 3.f)
        return {hips.x, hips.y, hips.z + p.up};
    const float share = p.share + p.past / std::max(eng::dist(a, b), 0.02f);
    return {a.x + (b.x - a.x) * share, a.y + (b.y - a.y) * share, a.z + (b.z - a.z) * share};
}

// The three places to try on somebody, the wanted one first (Aim Part).
std::array<int, 3> placesFor(const Handle& ped, bool animal, Vec3 hips) {
    if (g_part == kHead) return {kAtHead, kAtChest, kAtStomach};
    if (g_part == kChest || animal) return {kAtChest, kAtHead, kAtStomach};
    if (g_part == kStomach) return {kAtStomach, kAtChest, kAtHead};
    float off[kPlaces];
    std::array<int, kPlaces> order{};
    for (int i = 0; i < kPlaces; ++i) {
        float x, y;
        order[size_t(i)] = i;
        off[i] = onScreen(placeOn(ped, animal, i, hips), &x, &y) ? std::hypot(x, y) : 9.f;
        if (g_part == kLegs && i < kAtLeftLeg) off[i] += 10.f;  // after both legs
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return off[a] != off[b] ? off[a] < off[b] : a < b; });
    return {order[0], order[1], order[2]};
}

bool visible(const Handle& ped, Vec3 aim, Vec3 cam, Handle ignore) {
    Vec3 at;
    Handle hit;
    switch (eng::world::probe(cam, aim, ignore, &at, &hit)) {
    case eng::world::Probe::Clear:
        return true;
    case eng::world::Probe::Hit:  // themselves, right at the aim point, what they wear or carry, or their vehicle
        return hit == ped || eng::dist(at, aim) <= 0.2f ||
               (hit.valid() && (eng::entity::attachedTo(hit, ped) ||
                                (eng::ped::inAnyVehicle(ped) && eng::ped::vehicleUsing(ped) == hit)));
    default:
        if (!g_probeWarned) {
            g_probeWarned = true;
            util::log("aim assist: the game gave no line-of-sight answer; targets aren't checked for walls");
        }
        return true;
    }
}

// Tests somebody's places, the wanted one first, until one shows (true). Out of tests: the next look goes on from there.
bool lookAt(double now, Candidate* c, Vec3 hips, Vec3 cam, Handle ignore, int* tests) {
    const std::array<int, 3> places = placesFor(c->ped, c->animal, hips);
    const int n = c->animal ? 1 : int(places.size());
    int i = std::min(c->next, n - 1);
    c->tested = now;
    c->next = 0;
    for (; i < n && *tests > 0; ++i) {
        --*tests;
        const int place = places[size_t(i)];
        if (!visible(c->ped, placeOn(c->ped, c->animal, place, hips), cam, ignore)) continue;
        c->place = place;
        c->seen = now;
        return true;
    }
    if (i < n) c->next = i;
    return false;
}

void aimAt(Lock* l, Vec3 hips) {
    l->aim = placeOn(l->ped, l->animal, l->place, hips);
    float x, y;
    l->radius = -1.f;
    if (!onScreen(l->aim, &x, &y)) return;
    l->sx = 0.5f + x / ui::winAspect();
    l->sy = 0.5f + y;
    l->radius = std::hypot(x, y);
}

// Who's picked: inside the circle, past the filter and (with the check on) in sight, the best by Priority. The one
// locked now stays unless somebody else is clearly better, so the lock doesn't jump between two people side by side.
Lock select(double now, Handle me, Vec3 cam, int tests) {
    if (!g_armed || g_candidates.empty()) return {};
    struct Near {
        Candidate* who;
        Vec3 hips;
        float distance, key;
        int rank;
    };
    const Vec3 origin = eng::entity::position(me);
    const float maxRadius = float(g_fov) * 0.01f;
    float zoom = 0.f;
    Near in[kMaxCandidates];
    int n = 0;
    for (Candidate& c : g_candidates) {
        const Vec3 hips = eng::entity::position(c.ped);  // one gone since the scan reads as far away
        const float d = eng::dist(hips, origin);
        if (!(d <= float(g_maxDist))) continue;
        const float off = beside(hips, c.animal, eng::dist(hips, cam), maxRadius, &zoom);
        if (!(off >= 0.f && off <= maxRadius)) continue;
        Near t{&c, hips, d, g_priority == kClosest ? d : off, 0};
        if (g_priority == kAttackers && !hostile::attacksYou(c.ped)) t.rank = 1;
        if (c.ped == g_lock.ped) {
            t.key = t.key * 0.7f - (g_priority == kClosest ? 0.5f : 0.01f);
            if (g_keep) t.rank = -1;
        }
        in[n++] = t;
    }
    std::sort(in, in + n, [](const Near& a, const Near& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        if (a.key != b.key) return a.key < b.key;
        return a.distance < b.distance;  // the crosshair on both: the one in front
    });
    auto wanted = [](const Candidate& c) {
        if (!eng::entity::exists(c.ped) || eng::entity::isDead(c.ped) || hostile::yours(c.ped)) return false;
        return (!c.animal && (g_filter == kAll || (g_filter == kHostileLawGangs && c.lawOrGang))) || hostile::is(c.ped);
    };
    if (g_los) {
        // The one locked now is looked at first, so it keeps its lock; then whoever waited longest, so people behind cover
        // don't keep the others from their turn. Once somebody shows, only those who'd be picked before them matter.
        const Handle myVeh = eng::ped::inAnyVehicle(me) ? eng::world::playerVehicle() : Handle{};
        Near* turn[kMaxCandidates];
        for (int i = 0; i < n; ++i) turn[i] = &in[i];
        std::stable_sort(turn, turn + n, [](const Near* a, const Near* b) {
            const bool x = a->who->ped == g_lock.ped, y = b->who->ped == g_lock.ped;
            return x != y ? x : a->who->tested < b->who->tested;
        });
        const Near* best = in + n;
        for (int i = 0; i < n && tests > 0; ++i) {
            const Near* t = turn[i];
            if (t < best && wanted(*t->who) && lookAt(now, t->who, t->hips, cam, myVeh.valid() ? myVeh : me, &tests)) best = t;
        }
    }
    for (int i = 0; i < n; ++i) {
        const Candidate& c = *in[i].who;
        if ((g_los && now - c.seen >= kSeenFor) || !wanted(c)) continue;
        Lock l{c.ped, c.model, c.animal, g_los ? c.place : placesFor(c.ped, c.animal, in[i].hips)[0]};
        l.distance = in[i].distance;
        aimAt(&l, in[i].hips);
        return l;
    }
    return {};
}

// Between full looks (15 a second) the lock just follows its target.
bool follow() {
    const Vec3 hips = eng::entity::position(g_lock.ped);
    if (!(eng::dist(hips, g_lock.aim) < 10.f)) return false;  // one that's gone reads as far away
    aimAt(&g_lock, hips);
    return true;
}

// How somebody moves: as their vehicle does while they sit in one.
Vec3 motion(const Handle& ped) {
    const Handle veh = eng::ped::inAnyVehicle(ped) ? eng::ped::vehicleUsing(ped) : Handle{};
    return eng::entity::velocity(veh.valid() ? veh : ped);
}

// Where the aim point will be in that many seconds (Lead Targets).
Vec3 ahead(Vec3 v, float seconds) {
    const float t = seconds * float(g_lead) * 0.01f;
    return {g_lock.aim.x + v.x * t, g_lock.aim.y + v.y * t, g_lock.aim.z + v.z * t};
}

// The way from one point to another, length 1; false: they're at the same place.
bool towards(Vec3 from, Vec3 to, Vec3* dir) {
    const float len = eng::dist(from, to);
    if (!(len > 0.001f) || !std::isfinite(len)) return false;
    *dir = {(to.x - from.x) / len, (to.y - from.y) / len, (to.z - from.z) / len};
    return true;
}

// Camera mode, each frame you aim: the camera turns to the target, slower the closer it gets, and on top as fast as the
// target crosses your view, so it can keep up. Turning the camera yourself stops it for a moment.
void turnCamera(double now, Handle me, Vec3 cam) {
    if (eng::world::lookInput() > kYourTurn) g_handsOffUntil = now + kYourTurnFor;
    if (now < g_handsOffUntil) return;
    const Vec3 a = motion(g_lock.ped), b = motion(me), v{a.x - b.x, a.y - b.y, a.z - b.z};
    Vec3 dir;
    if (!towards(cam, ahead(a, g_frame + g_lock.distance / kBulletSpeed), &dir)) return;
    const Vec3 look = eng::screen::gameplayCameraForward();
    const float left = std::acos(std::clamp(look.x * dir.x + look.y * dir.y + look.z * dir.z, -1.f, 1.f));
    const float along = v.x * dir.x + v.y * dir.y + v.z * dir.z;
    const float across = std::sqrt(std::max(0.f, v.x * v.x + v.y * v.y + v.z * v.z - along * along));
    if (!eng::screen::turnGameplayCamera(dir, left / (0.025f * float(g_smooth)) + across / std::max(g_lock.distance, 1.f)) &&
        !g_cameraWarned) {
        g_cameraWarned = true;
        util::notify("Aim Assist's Camera mode needs a native this game build doesn't have");
    }
}

void hit(Handle me, const Shot& s, int hp, bool fallback) {
    const int next = hp > s.damage ? hp - s.damage : 0;
    eng::entity::setHealthBy(s.target, next, me);
    if (next == 0) {
        eng::entity::push(s.target, Vec3{s.dir.x * 6.f, s.dir.y * 6.f, s.dir.z * 2.f + 1.5f});
        if (g_lock.ped == s.target) g_lock = {};
    }
    if (!fallback) return;
    // Shots still in flight at this target expect its health from before this one: lower them by what it took.
    for (Shot& o : g_inFlight)
        if (o.target == s.target) o.hpBefore -= hp - next;
    const double now = util::now();
    if (now >= g_nextFallbackLog) {
        g_nextFallbackLog = now + 5.0;
        util::log("aim assist: a bullet (weapon %08X) didn't hurt its target; %d health taken instead (%d -> %d)",
                  s.weapon, hp - next, hp, next);
    }
}

// Bullets fired kBulletCheck ago: one that didn't hurt its target is made up for.
void settle(double now, Handle me) {
    for (size_t i = 0; i < g_inFlight.size();) {
        if (now < g_inFlight[i].due) {
            ++i;
            continue;
        }
        const Shot s = g_inFlight[i];
        g_inFlight.erase(g_inFlight.begin() + long(i));
        if (!eng::entity::exists(s.target) || eng::entity::isDead(s.target)) continue;
        const int hp = eng::entity::health(s.target);
        if (hp < s.hpBefore) continue;  // it landed
        hit(me, s, hp, true);
    }
}

void fire(double now, Handle me, Vec3 cam) {
    g_nextShot = now + kShotGap;
    if (!g_lock.ped.valid()) {
        if (now >= g_nextMissLog) {
            g_nextMissLog = now + 10.0;
            util::log("aim assist: a shot with nobody locked (%d people around, filter %d, circle %d%%, line of sight %s)",
                      int(g_candidates.size()), g_filter, g_fov, g_los ? "on" : "off");
        }
        return;
    }
    // The game moves the bullet, and its target, with the next frame.
    const Vec3 to = g_mode == kBullet && g_lead > 0 ? ahead(motion(g_lock.ped), g_frame) : g_lock.aim;
    Vec3 dir{0, 1, 0};
    towards(cam, to, &dir);
    const Shot s{g_lock.ped, g_weapon, eng::entity::health(g_lock.ped), g_lock.place == kAtHead ? g_damage * 2 : g_damage, dir,
                 now + kBulletCheck};
    if (!g_logged) {
        g_logged = true;
        util::log("aim assist: first shot this session (%s, weapon %08X, %.0f m)",
                  g_mode == kDirect ? "direct hit" : "bullet", g_weapon, g_lock.distance);
    }
    if (g_mode == kDirect) {
        hit(me, s, s.hpBefore, false);
        return;
    }
    // From just before the aim point to just past it, so the bullet crosses the target's body.
    const Vec3 from{to.x - dir.x * 0.60f, to.y - dir.y * 0.60f, to.z - dir.z * 0.60f};
    const Vec3 through{to.x + dir.x * 1.20f, to.y + dir.y * 1.20f, to.z + dir.z * 1.20f};
    eng::weapon::fireBullet(from, through, s.damage, g_weapon, me);
    if (int(g_inFlight.size()) < kMaxInFlight) g_inFlight.push_back(s);
}

void dot(float x, float y, float w, float h, uint32_t colour) { ui::rect(x - w * 0.5f, y - h * 0.5f, w, h, colour); }

void drawRing(float aspect) {
    constexpr float kTau = 6.2831853f;
    const float radius = float(g_fov) * 0.01f;
    const float size = std::max(ui::PY(1.5f), 0.0018f);
    const int segments = std::clamp(int(kTau * radius / (3.f * size)), 32, 96);
    const uint32_t colour = g_lock.ped.valid() ? 0x91DDC695u : 0xE1E8EF68u;
    const float step = kTau / float(segments), c = std::cos(step), s = std::sin(step);
    float x = radius, y = 0;
    for (int i = 0; i < segments; ++i) {
        dot(0.5f + x / aspect, 0.5f + y, size / aspect, size, colour);
        const float nx = x * c - y * s;
        y = x * s + y * c;
        x = nx;
    }
}

void drawLock(float aspect) {
    const float x = g_lock.sx, y = g_lock.sy;
    const float half = std::max(ui::PY(4.f), 0.0045f), side = half * 2.f;
    const float stroke = std::max(ui::PY(1.f), 0.0012f);
    if (g_lock.radius > half * 1.5f) {  // a dotted line from the crosshair to the box
        const float end = 1.f - half * 1.5f / g_lock.radius;
        for (int i = 1; i <= 12; ++i) {
            const float t = end * float(i) / 13.f;
            dot(0.5f + (x - 0.5f) * t, 0.5f + (y - 0.5f) * t, stroke / aspect, stroke, 0x91DDC678u);
        }
    }
    const uint32_t colour = 0x91DDC6E8u;
    const float left = x - half / aspect, top = y - half;
    ui::rect(left, top, side / aspect, stroke, colour);
    ui::rect(left, top + side - stroke, side / aspect, stroke, colour);
    ui::rect(left, top + stroke, stroke / aspect, side - 2.f * stroke, colour);
    ui::rect(left + (side - stroke) / aspect, top + stroke, stroke / aspect, side - 2.f * stroke, colour);
}

bool paused() { return freecam::active() || noclip::active() || spooner::active(); }
}  // namespace

int buildMenu() {
    const int id = ui::create("Aim Assist");
    ui::get(id).newIn = "0.12.1";
    ui::get(id)
        .list("Mode", &g_mode, {"Off", "Silent Aim (Bullet)", "Silent Aim (Direct Hit)", "Turns Camera"},
              "Your shots hit the person nearest the crosshair inside the circle. Bullet fires a real bullet at "
              "them; Direct Hit takes the damage straight off. Camera turns your aim to them while you aim, and your "
              "own gun does the rest.",
              [] {
                  clearTracking();
                  g_logged = false;  // the next shot says it went through
                  util::log("aim assist: %s (filter %d, circle %d%%, %d m, line of sight %s)",
                            g_mode == kOff      ? "off"
                            : g_mode == kDirect ? "on, direct hit"
                            : g_mode == kCamera ? "on, camera"
                                                : "on, bullet",
                            g_filter, g_fov, g_maxDist, g_los ? "on" : "off");
              })
        .integer("Smooth Camera", &g_smooth, 1, 20, 1, "%d",
                 "How gently the Camera mode turns your aim: higher is slower. Turning the camera yourself always comes first.")
        .exp().markNew("0.15.6")
        .list("Aim Part", &g_part, {"Head", "Chest", "Stomach", "Legs", "Near Crosshair"},
              "Where the shots go, on the body as it stands, sits or lies now. If that part is hidden, another one that "
              "shows. Head shots deal double damage.")
        .list("Target Filter", &g_filter, {"Hostile Only", "Hostile, Police & Gangs", "All Living Peds"},
              "Who it can lock on to: only who is hostile (Only Hostile on the Ped ESP page says who counts), also police "
              "and gangs, or anyone. Never you, your partner, your guards or your passengers; animals only while they "
              "attack you.")
        .list("Priority", &g_priority, {"Near Crosshair", "Attackers First", "Nearest to You"},
              "Who it picks when there are several people in the circle.")
        .exp().markNew("0.15.6")
        .toggle("Keep Target", &g_keep,
                "Stays with the same person until they're down, hidden or out of the circle. Off, it goes over to somebody "
                "who is clearly the better pick.")
        .exp().markNew("0.15.6")
        .integer("FOV Radius", &g_fov, 3, 35, 1, "%d%%", "The circle around your crosshair, as a share of the screen's height.")
        .integer("Max Distance", &g_maxDist, 20, 300, 10, "%d m", "The farthest a target can be from you.")
        .integer("Damage", &g_damage, 20, 500, 20, "%d",
                 "Damage per shot: the bullet's damage in Bullet mode, the health taken in Direct Hit mode. Camera mode "
                 "leaves your gun's own damage.")
        .integer("Lead Targets", &g_lead, 0, 200, 10, "%d%%",
                 "Aims ahead of people who run or drive, to where they'll be when the bullet gets there. 0% aims right at "
                 "them; go higher if your shots land behind them.")
        .exp().markNew("0.15.6")
        .toggle("Line-of-Sight Check", &g_los, "Only people you can see: somebody behind cover isn't a target until a part of them shows.")
        .toggle("Show FOV Circle", &g_showFov, "The circle around your crosshair, while you hold a gun.")
        .toggle("Show Lock Indicator", &g_showLock, "A box on the aim point and a dotted line to it.")
        .info("Locked Target", "Who your shots go to now, and how far away.", [] {
            if (!g_lock.ped.valid()) return i18n::tr("None");
            const std::string name = peds::nameOf(g_lock.model);
            return util::fmt(i18n::tr("%.0f m  %s").c_str(), g_lock.distance, name.c_str());
        });
    return id;
}

void tick(double now) {
    if (g_mode == kOff) return;
    g_frame = float(std::clamp(now - g_lastTick, 0.002, 0.1));
    g_lastTick = now;
    const Handle me = eng::world::player();
    if (paused() || !eng::entity::exists(me) || eng::entity::isDead(me)) {
        if (!g_candidates.empty() || g_lock.ped.valid() || !g_inFlight.empty()) clearTracking();
        return;
    }
    settle(now, me);
    if (now >= g_nextScan) {
        scan(now, me);
        g_nextScan = now + kScanEvery;
    }
    if (!g_armed) {
        g_lock = {};
        return;
    }
    // A shot counts with the menu open too (0.14.0): IS_PED_SHOOTING says the game fired your gun, so the menu didn't
    // take that press, and skipping it made Aim Assist look dead while you set it up.
    const bool camera = g_mode == kCamera && eng::world::playerAiming();
    const bool shot = g_mode != kCamera && now >= g_nextShot && eng::world::playerShooting();
    if (!shot && !camera && !g_showFov && !g_showLock && !g_keep) {  // Keep Target follows them between shots, drawn or not
        g_lock = {};
        return;
    }
    if (shot || now >= g_nextSelect) {
        const Vec3 cam = eng::screen::gameplayCameraPosition();
        g_lock = select(now, me, cam, shot ? kShotProbes : kMaxProbes);
        g_nextSelect = now + kSelectEvery;
        if (shot) fire(now, me, cam);
    } else if (g_lock.ped.valid() && !follow()) {
        g_lock = {};
        g_nextSelect = 0;  // look again next frame
    }
    if (camera && g_lock.ped.valid()) turnCamera(now, me, eng::screen::gameplayCameraPosition());
}

void draw() {
    if (g_mode == kOff || !g_armed || ui::hidden() || paused()) return;
    const float aspect = ui::winAspect();
    if (g_showFov) drawRing(aspect);
    if (g_showLock && g_lock.ped.valid() && g_lock.radius >= 0.f) drawLock(aspect);
}

void off() {
    g_mode = kOff;
    clearTracking();
}

void testSet(int mode, int part, int filter, int fov, int maxDist, int damage, bool los) {
    g_mode = mode;
    g_part = part;
    g_filter = filter;
    g_fov = fov;
    g_maxDist = maxDist;
    g_damage = damage;
    g_los = los;
    clearTracking();
}
void testMore(int smooth, int priority, bool keep, int lead) {
    g_smooth = smooth;
    g_priority = priority;
    g_keep = keep;
    g_lead = lead;
}
uint64_t testLocked() { return g_lock.ped.a; }
int testPlace() { return g_lock.ped.valid() ? g_lock.place : -1; }
int testInFlight() { return int(g_inFlight.size()); }
}  // namespace aimassist
