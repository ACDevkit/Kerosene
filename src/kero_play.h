#pragma once
#include <cstdint>
namespace kero_play {
enum class Result { NoVehicle, Refused, Tuned, AlreadyTuned };
struct Attempt {
    Result result;
    uint32_t previous;
};
template<class Current, class Tune, class RadioOn>
Attempt request(bool hasVehicle, uint32_t target, Current current, Tune tune, RadioOn radioOn) {
    if (!hasVehicle) return {Result::NoVehicle, 0};
    const uint32_t previous = current();
    if (previous == target && radioOn()) return {Result::AlreadyTuned, previous};
    // Current station may be zero (off or unreported) in an actual car.
    // The tuning API validates that vehicle and may still accept the target.
    if (!tune(target)) return {Result::Refused, previous};
    return {Result::Tuned, previous};
}
template<class Current, class Tune>
Attempt request(bool hasVehicle, uint32_t target, Current current, Tune tune) {
    return request(hasVehicle, target, current, tune, [] { return false; });
}
// Only a station registered by our native backend may use native tuning.
template<class Standard, class Native>
bool tune(bool native, uint32_t hash, Standard standard, Native local) {
    return native ? local(hash) : standard(hash);
}
} // namespace kero_play
