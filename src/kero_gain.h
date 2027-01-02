// KERO volume mapping. 100% is the calibrated nominal loudness; 200%
// is twice the old unity level. Only the game mixer amplifies above unity.
#pragma once
#include <algorithm>
#include <cmath>
namespace kero_gain {
constexpr float nominal = 0.475f;
constexpr int maxPercent(bool native) { return native ? 200 : 100; }
struct Gain { float pcm, mixerDb; };
inline Gain native(float sliderRatio) {
    if (!(sliderRatio > 0)) return {0, 0}; // includes NaN
    const float slider = (std::min)(sliderRatio, 2.0f);
    const float target = slider <= 1 ? slider * nominal : nominal + (slider - 1) * (2.0f - nominal);
    return {(std::min)(target, 1.0f), target > 1 ? 20.f * std::log10(target) : 0.f};
}
inline float legacy(float sliderRatio) {
    return sliderRatio > 0 ? (std::min)(sliderRatio, 1.0f) : 0.0f;
}
} // namespace kero_gain
