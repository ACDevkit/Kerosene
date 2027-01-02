// Kerosene - who is hostile (0.15.6): one rule for Ped ESP, the radar and minimap, Aim Assist and Bodyguards.
// On the engine (core.h + engine.h, no hook code).
//
// Each of them used to ask the game one question, "is this ped in combat with you", and that isn't who is hostile:
//  - the game says yes only while you are the very one that ped is after, so somebody shooting at your partner, a guard
//    or your car wasn't hostile, and the answer came and went during a chase;
//  - for a few peds it says yes whoever you name, so people who had nothing against you were marked;
//  - police were hostile or not by that alone, whether or not they were after you.
//
// What somebody does now counts first, the group they belong to only after that:
//  - attacking: they fight you, Jason or Lucia beside you, a guard or your vehicle, they fired a moment ago in such a
//    fight or in your direction, or they just hurt you. It holds a few seconds, so nobody flickers while they reload;
//  - an enemy who hasn't started: police while you're wanted, and a mission's own people whose group hates you.
// Never: you, Jason and Lucia, your guards and group, whoever is in your vehicle, the dead, somebody with their hands up,
// cuffed or knocked out, and somebody who only runs away.
//
// Everybody who's loaded can be asked about, 200 people in the city, so nobody is looked at every frame: a few a frame, in
// turn, and the answer is remembered.
// Never GET_CURRENT_TARGET_FOR_PED here: on some people it faults inside the game and the game freezes.
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace hostile {
namespace {
using engine::Handle;
namespace wd = engine::world;
namespace ent = engine::entity;
namespace pd = engine::ped;

constexpr int kLooksPerFrame = 8;                       // peds looked at in one frame; the others wait for their turn
constexpr double kSoon = 0.25, kLater = 0.5;            // s until the next look: somebody hostile, everybody else
constexpr double kFoughtHold = 4.0, kStruckHold = 6.0;  // s they stay hostile after they fought / shot at or hurt you
constexpr float kFiredWithin = 2.f;                     // s: "a moment ago"
constexpr float kShotReach = 200.f, kShotCone = 0.966f; // m, cos 15 degrees: "in your direction"
constexpr double kForget = 3.0;                         // s without a question about them
constexpr double kNever = -1000.0;
constexpr size_t kMost = 400;                           // as many as Visuals knows
constexpr int kDislike = 4, kHate = 5;                  // how a ped's group feels about yours, as in GTA V

bool g_animals = true, g_dislike = false;

struct Known {
    Handle ped;
    Level level = Level::None;
    bool you = false;                               // attacking you yourself, not only one of yours
    bool met = false, human = true, law = false;    // met: the other two are known (they don't change)
    bool onRecord = false;                          // the game had them down as having hurt you at the last look
    double asked = 0, next = 0;                     // the last question about them, the next look at them (0: never yet)
    double fought = kNever, struck = kNever;        // when they last fought / shot at or hurt one of you
    double foughtYou = kNever, struckYou = kNever;  // and you yourself
};
std::vector<Known> g_known;
size_t g_turn = 0;
int g_looks = kLooksPerFrame;  // left in this frame

void calm(Known& k) { k.fought = k.struck = k.foughtYou = k.struckYou = kNever; }

// What is the same whoever is looked at, read four times a second.
struct Side {
    double at = kNever;
    Handle me, story, lead[2], group, vehicle;
    std::vector<Handle> riders;  // whoever is in the vehicle you sit in, its driver too
    int wanted = 0;
    bool hurt = false;           // somebody is on the game's record of who hurt you
};

const Side& side(double now) {
    static Side s;
    const Handle me = wd::player();
    if (me == s.me && now - s.at < kSoon) return s;
    s.at = now;
    s.me = me;
    s.story = wd::storyCharacter();
    s.lead[0] = wd::lead(true);
    s.lead[1] = wd::lead(false);
    s.group = pd::groupOf(me);
    s.vehicle = pd::inAnyVehicle(me) ? wd::playerVehicle() : Handle{};
    s.riders.clear();
    for (int seat = -1; seat < 15 && s.vehicle.valid(); ++seat) {  // the seats the game takes a question about
        const Handle p = engine::vehicle::pedInSeat(s.vehicle, seat);
        if (p.valid()) s.riders.push_back(p);
    }
    s.wanted = wd::wantedLevel();
    s.hurt = ent::damagedByAnyPed(me);
    return s;
}

bool oneOfUs(const Side& s, const Handle& p) {
    return p == s.me || p == s.story || p == s.lead[0] || p == s.lead[1] || bodyguards::isBodyguard(p);
}
bool safe(const Side& s, const Handle& p) {
    return oneOfUs(s, p) || std::find(s.riders.begin(), s.riders.end(), p) != s.riders.end();
}

// Whom the game says they fight.
enum class Fight { Unknown, Others, Ours, You };

Fight fight(const Handle& p, const Side& s) {
    if (!pd::inCombatWith(p, Handle{})) return Fight::Unknown;  // nobody at all: where most people stop
    if (pd::inCombatWith(p, p)) return Fight::Unknown;          // yes even to itself: this one says yes to everything
    if (pd::inCombatWith(p, s.me) || (s.vehicle.valid() && pd::inCombatWith(p, s.vehicle))) return Fight::You;
    bool ours = bodyguards::fightsGuard(p);
    for (const Handle& l : s.lead) ours = ours || (l.valid() && l != s.me && pd::inCombatWith(p, l));
    return ours ? Fight::Ours : Fight::Others;
}

bool towards(const Handle& p, const Handle& to) {
    const engine::Vec3 a = ent::position(p), b = ent::position(to);
    const float d = engine::dist2d(a, b), h = ent::heading(p);
    return engine::dist(a, b) < kShotReach && std::cos(h) * (b.y - a.y) - std::sin(h) * (b.x - a.x) >= kShotCone * d;
}

// They shot at one of you or hurt you just now.
bool strikes(Known& k, const Side& s, Fight f, double now) {
    // The game's record names whoever hurt you for minutes: only being new on it is news.
    const bool was = k.onRecord || !k.met;
    k.onRecord = s.hurt && ent::hurtBy(s.me, k.ped);
    bool hit = k.onRecord && !was;
    if (hit) k.struck = k.struckYou = now;
    if (pd::shotRecently(k.ped, kFiredWithin)) {
        // The shot was for whoever they fight. If the game doesn't say, one in your direction counts, but not a police
        // officer's while you have no stars: that one is after somebody else.
        if (f == Fight::Unknown && (!k.law || s.wanted > 0)) {
            if (towards(k.ped, s.me)) f = Fight::You;
            for (const Handle& l : s.lead)
                if (f == Fight::Unknown && l.valid() && ent::exists(l) && towards(k.ped, l)) f = Fight::Ours;
        }
        if (f == Fight::You) k.struckYou = now;
        if (f == Fight::You || f == Fight::Ours) {
            k.struck = now;
            hit = true;
        }
    }
    return hit;
}

// An enemy before they start: what they are, so only people.
bool enemy(const Known& k, const Side& s) {
    if (!k.human) return false;
    if (k.law && s.wanted > 0) return true;
    const bool cast = ent::missionCast(k.ped);
    if (!cast && !g_dislike) return false;
    const int feels = pd::relationTo(k.ped, s.me);
    return feels == kHate || (g_dislike && feels == kDislike);
}

void look(Known& k, double now) {
    const Side& s = side(now);
    const Handle& p = k.ped;
    k.level = Level::None;
    k.you = false;
    k.next = now + kLater;
    if (safe(s, p) || ((!k.met || !k.human) && !ent::exists(p))) return calm(k);  // isDown below asks it for people
    if (!k.met) {
        static const uint32_t cop = util::joaat("COP");
        k.human = pd::isHuman(p);
        k.law = k.human && (pd::side(p) == cop || pd::homeSide(p) == cop);
    }
    // Down is for people: a small animal's full health is under that line.
    if ((k.human ? pd::isDown(p) : pd::isKilled(p)) || (!k.human && !g_animals)) return calm(k);
    const Fight f = fight(p, s);
    const bool hit = strikes(k, s, f, now);
    k.met = true;
    const bool fightCounts = !k.law || s.wanted > 0;  // no stars left: police only while they really shoot or hurt you
    if (fightCounts && f == Fight::You) k.fought = k.foughtYou = now;
    if (fightCounts && f == Fight::Ours) k.fought = now;
    const auto held = [&](double fought, double struck) {
        return now - struck < kStruckHold || (fightCounts && now - fought < kFoughtHold);
    };
    const bool attacking = held(k.fought, k.struck);
    if (!attacking && !enemy(k, s)) return;
    if (pd::gaveUp(p) || (!hit && pd::isFleeing(p)) || (s.group.valid() && pd::inGroup(p, s.group))) return calm(k);
    k.level = attacking ? Level::Attacking : Level::Enemy;
    k.you = attacking && held(k.foughtYou, k.struckYou);
    k.next = now + kSoon;
}

const Known* ask(const Handle& p) {
    if (!p.valid()) return nullptr;
    const double now = util::now();
    auto it = std::find_if(g_known.begin(), g_known.end(), [&](const Known& k) { return k.ped == p; });
    if (it == g_known.end()) {
        if (g_known.size() >= kMost) return nullptr;
        Known k;
        k.ped = p;
        it = g_known.insert(g_known.end(), k);
    }
    it->asked = now;
    if (it->next == 0 && g_looks > 0) {
        --g_looks;
        look(*it, now);
    }
    return &*it;
}
}  // namespace

void tick(double now) {
    g_looks = kLooksPerFrame;
    g_known.erase(std::remove_if(g_known.begin(), g_known.end(), [&](const Known& k) { return now - k.asked > kForget; }),
                  g_known.end());
    for (size_t n = g_known.size(); n > 0 && g_looks > 0; --n) {
        Known& k = g_known[g_turn++ % g_known.size()];
        if (now < k.next) continue;
        --g_looks;
        look(k, now);
    }
}

Level level(const Handle& p) {
    const Known* k = ask(p);
    return k ? k->level : Level::None;
}
bool isNow(const Handle& p) {
    g_looks = std::max(g_looks, 1);
    return is(p);
}
bool attacksYou(const Handle& p) {
    const Known* k = ask(p);
    return k && k->you;
}
bool yours(const Handle& p) {
    if (safe(side(util::now()), p)) return true;
    // The riders on that list are up to a quarter of a second old: somebody who has just got in is yours at once.
    const Handle mine = pd::inAnyVehicle(wd::player()) ? wd::playerVehicle() : Handle{};
    return mine.valid() && p.valid() && pd::inAnyVehicle(p) && pd::vehicleUsing(p) == mine;
}

void readDamage(double now) {
    const Side& s = side(now);
    for (Known& k : g_known) {
        if (!k.met || k.onRecord || !ent::hurtBy(s.me, k.ped)) continue;
        k.onRecord = true;
        k.struck = k.struckYou = now;
        k.next = 0;
    }
}

bool& animals() { return g_animals; }
bool& dislike() { return g_dislike; }
}  // namespace hostile
