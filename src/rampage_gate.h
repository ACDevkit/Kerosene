#pragma once
#include <cstdint>
#include <cmath>

// Per-script-frame gate for the optional GTA VI Rampage-style game effect.
// A held button may never restart after a menu, focus loss, or weapon switch.
namespace rampagegate {
struct Gate {
    bool released = false, armed = false;
    uint32_t weapon = 0;
    void reset() { released = armed = false; weapon = 0; }
    bool tick(bool enabled, bool eligible, bool held, bool gameAttack, uint32_t current) {
        if (!enabled || !eligible || !current) { reset(); return false; }
        if (!held) { released = true; armed = false; weapon = 0; return false; }
        if (!released) return false;
        if (armed && current != weapon) { reset(); return false; }
        if (!armed) { if (!gameAttack) return false; armed = true; weapon = current; }
        return true;
    }
};
inline bool eligibleCategory(int cat) {
    return cat >= 0 && cat <= 8;
}
inline bool validRay(float x,float y,float z,float dx,float dy,float dz) {
    const float norm=dx*dx+dy*dy+dz*dz;
    return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z)&&
        std::isfinite(norm)&&norm>.9f&&norm<1.1f;
}
}
