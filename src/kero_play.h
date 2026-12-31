#pragma once
#include <cstdint>
namespace kero_play {
enum class Result { NoVehicle, Refused, Tuned };
struct Attempt {
    Result result;
    uint32_t previous;
};
template<class Current, class Tune>
Attempt request(bool hasVehicle, uint32_t target, Current current, Tune tune) {
    if (!hasVehicle) return {Result::NoVehicle, 0};
    const uint32_t previous = current();
    // Current station may be zero (off or unreported) in an actual car.
    // The tuning API validates that vehicle and may still accept the target.
    if (!tune(target)) return {Result::Refused, previous};
    return {Result::Tuned, previous};
}
} // namespace kero_play
