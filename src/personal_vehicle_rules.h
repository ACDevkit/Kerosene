// Kerosene - Make It My Personal Vehicle: what comes next, by what the game's garage says (personal_vehicle.cpp). No game here:
// tests/personal_vehicle_test.cpp.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace personalVehicle {
// Numbers the game gives a registered vehicle, 0: none. equipped: the one its garage has as the lead's; tracked: the one the story follows.
struct State {
    uint32_t serial = 0;            // the vehicle you're in; 0 until the game registers it
    uint32_t equipped = 0, tracked = 0;
    uint32_t trackedBefore = 0;     // before anything was asked of the game
    bool asked = false;             // the game was asked to register it
    bool finished = false;          // and to follow it, on its own
    bool confirmed = false;         // the player said that it may take another one's place
    uint32_t sinceAskedMs = 0;
};
enum class Step { Wait, Confirm, Register, Follow, Done, Already, Another };
constexpr uint32_t kFollowAfterMs = 1000;  // the game gets that long to follow it by itself
inline Step next(const State& s) {
    const bool mine = s.serial && s.serial == s.equipped;
    if (mine && s.tracked == s.serial) return s.asked || s.finished ? Step::Done : Step::Already;
    if (!s.asked && !s.finished && !s.confirmed && ((s.equipped && !mine) || s.tracked)) return Step::Confirm;
    if (!mine) return s.asked || s.finished ? Step::Wait : Step::Register;
    if (s.finished || (s.asked && s.sinceAskedMs < kFollowAfterMs)) return Step::Wait;
    return s.tracked && s.tracked != s.trackedBefore ? Step::Another : Step::Follow;
}
// The one before was in the lead's garage and isn't any more.
inline bool lost(uint32_t had, const std::vector<uint32_t>& before, const std::vector<uint32_t>& after) {
    const auto in = [had](const std::vector<uint32_t>& v) { return std::find(v.begin(), v.end(), had) != v.end(); };
    return had && in(before) && !in(after);
}
}  // namespace personalVehicle
