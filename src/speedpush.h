// No Speed Limit's decisions (nolimit.cpp, 0.15.1): the speed a vehicle should have now, one call a frame.
//
// - It begins at the vehicle's own top speed as the game works it out (In::own), or where it stops gaining on a straight and
//   level way. Under that nothing is pushed. "Not gaining" alone isn't enough: in town that's also a corner, a hill or
//   traffic, and a push there sends the car off.
// - Past it the vehicle gains `gain` m/s a second, its own engine's share counted, less and less towards the chosen top. What
//   the air and the road take off is made up for; what a hit, a bump or a corner takes stays taken. Steering takes the push
//   away.
// - A leap (Speed Boost) isn't its engine's: it says nothing about its own top.
// - Past its top the air takes a lot off an aircraft (a Dodo, 70 m/s: 25 m/s each second at 130, 55 at 190). One without a
//   limit goes on from any speed its engine can't hold, not only from its top, so a boost's speed stays.
//
// No game, no Windows: tests/speedpush_test.cpp.
#pragma once
#include <algorithm>

namespace speedpush {
struct In {
    double now = 0;      // s, the game's time (it stands while the game is paused)
    float dt = 0;        // s since the last frame
    float speed = 0;     // m/s, ahead
    bool gas = false;    // the accelerator is all the way down and nothing speaks against it (brake, a slide)
    bool grip = true;    // false: a car in the air
    bool fair = true;    // straight and level: only there does not gaining mean it's at its top
    float steer = 0;     // 0 straight ... 1 all the way
    float own = 0;       // its own top speed by the game's number, m/s; 0: not known
    float least = 40;    // not known: nothing begins under this
    float gain = 3;      // m/s each second
    float extra = 0.5f;  // how far past its own top it may go (0.5: +50%); 0: no limit
    float stop = 1000;   // m/s, no further whatever `extra` says
    bool air = false;    // an aircraft: no traffic and no corners, only the air holds it back
};
struct Push {                   // one vehicle's; a new one for another vehicle
    double held = -1, on = -1;  // since when the accelerator is down, and since when this pushes; -1: not
    double seenAt = 0;          // the speed the gaining is measured from, and when it was
    float seen = 0;
    float best = 0;             // the most it gained by itself, m/s each second
    int calm = 0;               // measurements in a row in which it didn't gain
    float own = 0;              // its own top as the driving showed it (when the game's isn't known)
    float from = 0;             // where this push began
    float last = -1;            // its speed after the last frame's push; under 0: not seen yet
    float self = 0;             // what it gains without the push now (under 0: what the air takes off)
    double boosted = -1000;     // when something else than its engine last gave it speed
    double lostAt = 0;          // an aircraft: the speed its losing is measured from, and when
    float lost = 0;
};
constexpr float kLeast = 6.f;     // m/s: nothing is pushed under this
constexpr float kNear = 0.92f;    // this much of its own top counts as there
constexpr double kSettle = 0.25;  // s the accelerator is down before that
constexpr double kWindow = 2.4;   // s: gaining is measured over this, much longer than a gear change
constexpr float kUnder = 0.88f;   // under this much of its own top the push ends
constexpr double kRamp = 1.5;     // s until the full gain
constexpr float kSudden = 0.7f;   // m/s less from one frame to the next than usual: a hit, not the air
constexpr float kLeap = 1.5f;     // m/s more from one frame to the next: a boost, not its engine
constexpr double kKeep = 5.0;     // s: an aircraft goes on from a boost's speed if the throttle comes this soon after
constexpr double kLose = 0.3;     // s: an aircraft's losing is measured over this
constexpr float kOnlyAir = 12.f;  // m/s each second: more than a climb takes off, so it's the air, far past its own top
constexpr double kLevel = 1.5;    // s the throttle is down before losing less than that, level, says it's past its top

inline float part(float x, float a, float b) { return std::max(0.f, std::min(1.f, (x - a) / (b - a))); }  // 0 at a ... 1 at b

// The speed to give the vehicle now, never under the one it has; 0: leave it alone.
inline float step(Push* p, const In& i) {
    const float had = p->last < 0.f ? i.speed : p->last;
    const float by = i.speed - had;  // since the last frame: its engine's and the air's
    const bool boost = by > kLeap;
    if (boost) p->boosted = i.now;
    p->last = i.speed;
    if (!i.gas || i.speed < kLeast) {
        p->held = p->on = -1;
        return 0.f;
    }
    if (p->held < 0) {
        p->held = p->seenAt = p->lostAt = i.now;
        p->seen = p->lost = i.speed;
        p->calm = 0;
    }
    float losing = 0.f;  // m/s each second, once every kLose
    if (boost) {
        p->lostAt = i.now;
        p->lost = i.speed;
    } else if (i.now - p->lostAt >= kLose) {
        losing = (p->lost - i.speed) / float(i.now - p->lostAt);
        p->lostAt = i.now;
        p->lost = i.speed;
    }
    const bool free = i.extra <= 0.f;
    float own = i.own > 0.f ? i.own : p->own;
    const bool begins = p->on < 0;
    if (begins) {
        bool there = own > 0.f && i.speed >= own * kNear && i.now - p->held >= kSettle && i.grip;
        // An aircraft without a limit: on from what a boost gave it, or from a speed its own engine can't hold.
        if (!there && i.air && free && i.speed >= i.least)
            there = i.now - p->boosted < kKeep || losing > kOnlyAir ||
                    (i.fair && i.now - p->held >= kLevel && losing > 1.5f);
        if (!there) {
            if (boost || !i.fair || !i.grip) {
                p->seenAt = i.now;
                p->seen = i.speed;
                p->calm = 0;
                return 0.f;
            }
            const double window = i.now - p->seenAt;
            if (window < kWindow) return 0.f;
            const float gained = (i.speed - p->seen) / float(window);
            p->seen = i.speed;
            p->seenAt = i.now;
            p->best = std::max(p->best, gained);
            // Gaining: over a fifth of its best (a slow truck gains little all the way up). Losing: not its top either.
            if (gained > std::min(1.5f, std::max(0.5f, p->best * 0.2f)) || gained < -0.5f) {
                p->calm = 0;
                return 0.f;
            }
            ++p->calm;
            if (i.speed < own * (p->calm >= 3 ? 0.6f : 0.75f) || (i.own <= 0.f && i.speed < i.least)) return 0.f;
            if (i.own <= 0.f) own = p->own = std::max(p->own, i.speed);
        }
        p->on = i.now;
        p->from = i.speed;
        p->self = i.air ? -std::max(0.f, losing) : 0.f;
    }
    // Its own top isn't known when an aircraft began at a boost's speed: it goes on down to where nothing begins.
    if (i.speed < (own > 0.f ? std::min(p->from, own) * kUnder : i.least)) {
        p->on = -1;
        p->held = p->seenAt = i.now;
        p->seen = i.speed;
        p->calm = 0;
        return 0.f;
    }
    if (i.dt <= 0.f) return 0.f;
    if (!begins) {
        const bool hit = by < std::min(0.f, p->self) * 2.f * i.dt - kSudden;
        if (hit) p->on = i.now;  // gently on from the speed it has now
        // At another speed all at once the air takes another share: it goes with the square of the speed.
        if ((hit || boost) && p->self < 0.f && had > 1.f) p->self *= std::min(4.f, i.speed * i.speed / (had * had));
        if (!hit && !boost) p->self += (by / i.dt - p->self) * std::min(1.f, i.dt / 0.2f);
    }
    const float top = free ? i.stop : std::min(i.stop, own * (1.f + i.extra));
    if (top <= 0.f) {  // a limit was chosen on the way and its own top isn't known: it has to show first
        p->on = -1;
        return 0.f;
    }
    if (!i.grip) return 0.f;  // over a jump: on from the speed it has when it lands
    const float ramp = float(std::min(1.0, (i.now - p->on) / kRamp));
    const float want = i.gain * ramp * part(i.speed, top, top * 0.92f);  // less and less towards the top
    const float may = part(i.steer, 0.7f, 0.25f) * part(i.speed, top * 1.03f, top);  // past it: down by itself
    const float most = 30.f + 0.005f * i.speed * i.speed;  // the most of the air's share this makes up for
    const float push = std::min(most, std::max(0.f, want - p->self)) * may;
    if (push <= 0.f) return 0.f;
    p->last = std::min(i.stop, i.speed + push * i.dt);
    return p->last > i.speed ? p->last : 0.f;
}
}  // namespace speedpush
