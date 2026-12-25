// The clock the game's scripts are given while Pause Mission Timers is used (mtimers.cpp, 0.15.1): the arithmetic and the
// rules, apart from the game so that tests/script_clock_test.cpp can run them.
//
// It never goes back and never runs more than a quarter faster than the game's:
//   Hold     it stands still, so it falls behind the game's.
//   Keep     it runs with the game's, as far behind as it was: a countdown has the time it had.
//   CatchUp  it runs a quarter faster until it isn't behind any more.
// The scripts ask on several threads at once, so an ask changes nothing: the answer follows from the game's clock and a rule.
#pragma once
#include <algorithm>
#include <cstdint>

namespace scriptclock {
enum class Mode { Hold, Keep, CatchUp };
struct Rule {
    Mode mode = Mode::Keep;
    int32_t since = 0;   // the game's clock when this became the rule (ms)
    int64_t behind = 0;  // how far the scripts' was behind it then (ms)
};

// The game's clock began again (a load), so there's nothing to be behind of. An ask that comes a frame late isn't that.
inline bool again(const Rule& r, int32_t now) { return now < int64_t(r.since) - 1000; }
// How far the scripts' clock is behind when the game's says now, and what a script gets.
inline int64_t behind(const Rule& r, int32_t now) {
    if (again(r, now)) return 0;
    const int64_t gone = std::max<int64_t>(0, int64_t(now) - r.since);
    return r.mode == Mode::Hold ? r.behind + gone : r.mode == Mode::Keep ? r.behind : std::max<int64_t>(0, r.behind - gone / 4);
}
inline int32_t told(const Rule& r, int32_t now) {
    if (!again(r, now)) now = std::max(now, r.since);  // read just before this became the rule: what it began with, so not back
    return int32_t(now - behind(r, now));
}

// Another mode from now on, going on from what the scripts are told now. Also when the game's clock began again.
inline Rule next(const Rule& r, Mode mode, int32_t now) { return {mode, now, behind(r, now)}; }

// When it holds, keeps and catches up. Seconds of real time.
constexpr double kOver = 8;           // no mission for this long: it's over (a restart can take a moment)
constexpr double kUnseen = 600;       // held this long and no mission seen: long enough for a race or a challenge
constexpr double kKeepUnseen = 300;   // switched off and no mission seen: perhaps one the game's flag doesn't show
constexpr double kLongest = 1800;     // held at most: scripts wait by this clock
struct Watch {
    bool on = false;    // the switch at the last look
    bool seen = false;  // a mission ran since it was switched on
    double from = 0;    // when the switch last changed
    double quiet = -1;  // since when no mission runs, -1: one does
};
struct Step {
    Mode mode;
    bool goOff;  // the switch goes off by itself
};
inline Step step(Watch& w, bool on, bool mission, double now) {
    if (mission) w.quiet = -1;
    else if (w.quiet < 0) w.quiet = now;
    if (on != w.on) {
        w.on = on;
        w.from = now;
        if (on) w.seen = false;
    }
    if (mission) w.seen = true;
    const bool over = !mission && now - w.quiet >= kOver;
    bool goOff = false;
    if (on) {
        goOff = (w.seen && over) || now - w.from >= (w.seen ? kLongest : kUnseen);
        if (!goOff) return {Mode::Hold, false};
        w.on = false;
        w.from = now;
    }
    return {(w.seen ? !over : now - w.from < kKeepUnseen) ? Mode::Keep : Mode::CatchUp, goOff};
}
}  // namespace scriptclock
