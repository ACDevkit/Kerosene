// Super Punch hit tests. A damage flag can remain set for many frames.
#pragma once
#include <algorithm>
#include <cmath>
#include "types.h"

namespace punch {

struct Vitals {
    float body = -1, engine = -1, tank = -1;
    bool player = false, touch = false;
};

// One history per nearby ped. A hold can briefly lose its game flags while switching animations.
struct Pairing {
    double stillSince = -1, until = -1;
    float distance = 0;
    bool blocked = false;

    void observe(double now, float d, float speed, bool locked, bool impact, bool paired) {
        // Fallback for builds where the paired-action flags arrive after the damage frame.
        // A standing punch also reaches 0.7 m, so short distance alone is not a grab.
        const bool steady = locked && d <= 0.78f && speed < 0.25f;
        if (!steady) stillSince = -1;
        else if (stillSince < 0 || std::fabs(d - distance) > 0.035f) {
            distance = d;
            stillSince = now;
        }
        const bool tackle = locked && impact && d <= 0.48f && speed >= 2.8f;
        blocked = paired || tackle || (steady && now - stillSince >= 0.40);
        if (blocked) until = now + 0.50;
        else if (d > 1.65f) until = -1;
        else if (now < until) {
            // The pair starts moving before it separates. While still interlocked, keep the grace period fresh.
            if (locked && d <= 0.45f) until = now + 0.50;
            blocked = true;
        }
    }
};

// Touch describes overlapping collision bounds. It does not establish an impact.
struct Contact {
    double until = -1;
    float entrySpeed = 0;
    bool collision = false;
};

struct Sample {
    Entity entity;
    int hp;
    Vitals v;
    double fired = -1;
    Pairing pair{};
    bool lightStrike = false;
    float vehicleSpeed = 0;
    Contact contact{};
    bool bumped = false;
};

struct Runner {
    Vector3 pos{};
    float speed = 0;
    double time = -1;
    bool onFoot = false;
    bool running = false, collided = false;
};

// Only a direct run into the same vehicle can start a candidate. Compare both player positions against
// the current vehicle box so motion of the car alone cannot count as a run-up.
inline void approach(Sample& cur, const Sample* prev, const Runner& old, const Runner& now, float oldGap, float gap) {
    cur.contact = {};
    cur.bumped = false;
    const double dt = now.time - old.time;
    if (!prev || !old.onFoot || !now.onFoot || !cur.v.touch || dt <= 0 || dt > .15 ||
        now.time - prev->fired < 1.0 || gap > .40f) return;
    const bool collision = now.collided && !old.collided;
    if (!prev->v.touch) {
        const float step = std::hypot(now.pos.x - old.pos.x, now.pos.y - old.pos.y);
        if (old.running && old.speed >= 3.8f && prev->vehicleSpeed <= .8f &&
            step >= 1.2 * dt && step < 1.8f && oldGap - gap >= .70f * step)
            cur.contact = {now.time + .15, old.speed, collision};
        return;  // never launch on the first touch
    }
    // A brush, releasing the controls near the vehicle, or a collision with something else is insufficient.
    if (now.time > prev->contact.until) return;
    cur.contact = prev->contact;
    cur.contact.collision |= collision;
    if (cur.contact.collision && now.speed <= .45f * cur.contact.entrySpeed) {
        cur.bumped = true;
        cur.contact = {};
    }
}

// Distance to a vehicle's oriented box, in vehicle coordinates. A bumper and a door have the same reach.
inline float gap(Vector3 p, Vector3 lo, Vector3 hi) {
    auto axis = [](float x, float a, float b) { return std::max(0.f, std::max(a - x, x - b)); };
    const float dx = axis(p.x, lo.x, hi.x), dy = axis(p.y, lo.y, hi.y), dz = axis(p.z, lo.z, hi.z);
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

constexpr float reach = 2.f;
inline bool fell(float oldValue, float value) {
    // Vehicle condition in this build is a float (typically 0..1), independent of integer entity HP.
    return oldValue >= 0 && value >= 0 && oldValue - value > 0.00001f;
}

inline bool landed(const Sample* previous, const Sample& current, bool vehicle, bool melee, bool target,
                   bool nearBody, bool recentShot, double now) {
    if (!previous) return false;
    const Vitals& v = current.v;
    const Vitals& old = previous->v;
    const bool lower = current.hp < previous->hp;
    const bool fresh = !old.player && v.player;
    if (vehicle) {
        // A panel may lose condition across multiple ticks for the same hit.
        if (recentShot || now - previous->fired < 0.30 || !(nearBody || v.touch || target)) return false;
        if (current.bumped) return true;
        const bool newHit = fresh && !old.touch && !v.touch;
        return v.player && (lower || newHit || fell(old.body, v.body) || fell(old.engine, v.engine) || fell(old.tank, v.tank));
    }
    if (!v.player || current.pair.blocked || now - previous->fired < 0.20) return false;
    if (lower) return melee || target || (nearBody && !recentShot);
    // A slap may register player damage without moving the health counter.
    return fresh && current.lightStrike && current.hp == previous->hp && melee && target && nearBody && !recentShot;
}

}  // namespace punch
