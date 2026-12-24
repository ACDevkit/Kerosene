// Body Shape: which body controls Kerosene keeps putting back, and which it leaves to the game (#415).
//
// A control the game sets back again and again is usually one its animation drives, and holding it makes the body twitch,
// so after kFights corrections within kWindow it's left alone. But while a save loads the game can write its own body for
// a while as well: the controls were then left to the game until a slider was moved. So a control left alone is tried
// again a few times, further and further apart. Such a try ends after kTrialFights corrections, so an animated control
// twitches for a few frames at most, and after kTries it stays the game's (until a slider moves or the ped changes).
//
// Again: when the values are written once more although they're already there. A value written while the character is
// still loading can stay in the game's store without showing on the body, which is what #415 looks like (a slider moved
// and put back shows it; not proven in game). So after a load, a character switch or a change of look, each value is
// moved a hair for one frame and put back, a few times as things settle.
//
// No game, no Windows: tests/body_hold_test.cpp.
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>

namespace bodyhold {

constexpr double kWindow = 3.0;       // s the corrections are counted over
constexpr int kFights = 45;           // corrections in it before a control is left to the game
constexpr int kTrialFights = 5;       // the same for one that was left before
constexpr int kTries = 8;             // times it's tried again
constexpr double kFirstWait = 5.0;    // s before the first of them, twice as long each time
constexpr double kMostWait = 60.0;    // s, the longest
constexpr double kForgiven = 60.0;    // s held after a try: as if it had never been left

enum class Do { Write, Leave, LeftNow };  // put it back; it's the game's for now; left to the game just now

class Holds {
public:
    // A control isn't at the value Kerosene set, at time now (s): what to do about it.
    Do off(uint32_t id, double now) {
        Control& c = m_controls[id];
        if (c.left) {
            if (c.times > kTries || now < c.until) return Do::Leave;
            c.left = false;
            c.triedAt = c.since = now;
            c.fights = 0;
        } else if (c.times && now - c.triedAt > kForgiven) {
            c.times = 0;
        }
        if (now - c.since > kWindow) {
            c.since = now;
            c.fights = 0;
        }
        if (++c.fights <= (c.times ? kTrialFights : kFights)) return Do::Write;
        c.left = true;
        c.until = now + std::min(kMostWait, kFirstWait * double(1 << std::min(c.times, 10)));
        ++c.times;
        return Do::LeftNow;
    }
    // How often this control has been left to the game (1: the first time; over kTries: for good).
    int times(uint32_t id) const {
        const auto it = m_controls.find(id);
        return it == m_controls.end() ? 0 : it->second.times;
    }
    // A slider moved, another ped or character: every control from the start.
    void clear() { m_controls.clear(); }

private:
    struct Control {
        int fights = 0, times = 0;
        double since = 0, until = 0, triedAt = 0;
        bool left = false;
    };
    std::map<uint32_t, Control> m_controls;
};

constexpr double kLookEvery = 0.5;                // s between two looks at the game
constexpr double kAgainAfter[] = {1.0, 4.0, 10.0};  // s after the last change
constexpr int kAgains = int(sizeof kAgainAfter / sizeof *kAgainAfter);
constexpr float kNudge = 0.02f;                   // how far a value moves for that frame (a slider's step is 0.05)

class Again {
public:
    // Time to look at the game (due() next)?
    bool look(double now) const { return now >= m_next; }
    // unsettled: a fade or a character switch; body: what the ped is made of (its store, skeleton and pieces), as one
    // number. True when the values should be written again now.
    bool due(double now, bool unsettled, uint64_t body) {
        m_next = now + kLookEvery;
        if (unsettled || !m_seen || body != m_body) {
            m_seen = true;
            m_body = body;
            m_since = now;
            m_done = 0;
            return false;
        }
        if (m_done >= kAgains || now - m_since < kAgainAfter[m_done]) return false;
        ++m_done;
        return true;
    }
    void reset() { *this = Again{}; }

private:
    double m_next = 0, m_since = 0;
    uint64_t m_body = 0;
    int m_done = 0;
    bool m_seen = false;
};
// Toward zero, so a value at its limit stays inside it.
inline float nudged(float v) { return v > 0.f ? v - kNudge : v + kNudge; }

}  // namespace bodyhold
