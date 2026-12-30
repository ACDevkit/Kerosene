// Stop Time Except You: who and what stands still. No game here: tests/pose_hold_test.cpp.
#pragma once
#include <algorithm>

namespace stoptime {
enum class Part { Free, Pose, Whole };  // left alone; held in its pose only (it goes where its vehicle goes); and pinned in place

struct Someone {
    bool you = false;          // you, your story character while you're another ped, another player
    bool withYou = false;      // holding you or held by you (a grab, a takedown)
    bool inVehicle = false;
    bool yourRide = false;     // the vehicle you're getting into: whoever sits there has to make room
};
inline Part person(const Someone& s) {
    if (s.you || s.withYou || (s.inVehicle && s.yourRide)) return Part::Free;
    return s.inVehicle ? Part::Pose : Part::Whole;
}

// A vehicle you drive is yours. One you only ride in, or are still getting into, stands still like the rest. A parked one is
// left alone: it isn't going anywhere.
inline bool vehicleStops(bool youDrive, bool hasDriver, float speed) { return !youDrive && (hasDriver || speed > 0.1f); }

// Stop Time Area: metres around you, 0 for everyone the game has loaded. Who is held already stays so a little past the edge, or somebody
// standing right on it would stop and go.
inline bool inside(float area, float metres, bool held) { return area <= 0 || metres <= area + (held ? std::max(3.f, area * 0.05f) : 0.f); }

// Who moved although pinned is pinned again: near you each frame, far away less often. There the game often moves them without
// a body FREEZE_ENTITY_POSITION could hold, and asking 150 of them each frame did nothing but cost time.
inline double pinAgainAfter(float metres) { return metres < 150.f ? 0 : metres < 400.f ? 0.25 : 1; }

// Things: what flies or rolls, not what's near enough to be in your hands. The game's own unmoving props stay as they are.
inline bool thingStops(bool attached, float speed, float metres) { return !attached && speed > 0.5f && metres > 1.5f; }

// The copy of Kerosene that stopped a vehicle went before it could be sure the vehicle has its speed again (stoptime.cpp, Left): the next copy
// gives it once more, but only to one that still stands where it was let go. One that moved has it, or its driver goes on by itself.
inline bool stillThere(float metres, double seconds) { return metres < 1.f && seconds >= 0 && seconds < 10; }
}  // namespace stoptime
