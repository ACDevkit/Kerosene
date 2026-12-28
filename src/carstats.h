// Kerosene - a vehicle's performance as the game has it now, and next to the part that's only shown in the 3D Vehicle Workshop.
// Only sums here: vehshop.cpp reads the values, showroom.cpp draws them.
#pragma once
#include <algorithm>
#include <cmath>

namespace carstats {
enum { Speed, Brakes, Grip, Steering, Weight, Gears, kCount };
struct Info {
    const char* name;
    const char* about;
    float full;    // a full bar
    bool less;     // less is better
    float step;    // a smaller change doesn't show
};
constexpr Info kInfo[kCount] = {
    {"Top Speed", "How fast the game expects it to go.", 110.f, false, 0.14f},
    {"Brakes", "How hard its brakes bite.", 1.2f, false, 0.0005f},
    {"Grip", "How well its tires hold the road.", 2.f, false, 0.0005f},
    {"Steering", "How far its front wheels turn.", 1.f, false, 0.0008f},
    {"Weight", "Lighter pulls away and stops sooner.", 4000.f, true, 0.5f},
    {"Gears", "Forward gears.", 10.f, false, 0.5f},
};

struct Stats {
    float v[kCount] = {};
    bool has[kCount] = {};
    void set(int i, float x) {
        has[i] = std::isfinite(x) && x > 0.f && x < 1e6f;  // the game says 3.4e38 when it has none
        v[i] = has[i] ? x : 0.f;
    }
    bool any() const { return std::any_of(has, has + kCount, [](bool b) { return b; }); }
};
inline float bar(int i, float v) { return std::clamp(v / kInfo[i].full, 0.02f, 1.f); }
// 1 better, -1 worse, 0 the same.
inline int change(int i, const Stats& own, const Stats& now) {
    if (!own.has[i] || !now.has[i] || std::fabs(now.v[i] - own.v[i]) < kInfo[i].step) return 0;
    return (now.v[i] > own.v[i]) != kInfo[i].less ? 1 : -1;
}

// The vehicle's own values and the ones it has now. SHOWN: a part is on it that isn't kept yet.
struct Compare {
    Stats own, now;
    double settled = 0.;
    void read(const Stats& s, bool shown, double t) {
        now = s;
        if (shown) settled = t + 0.4;  // a part that goes back needs a moment
        else if (t >= settled || !own.any()) own = s;
    }
};
}  // namespace carstats
