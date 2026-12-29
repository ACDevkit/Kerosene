// Kerosene - what a vehicle opens in the 3D Vehicle Workshop: its doors, hood, trunk and windows. What the workshop opened is
// shut again when it closes; what was open before stays. Not a window that was down before: no known native says it is, so it
// goes up with the others, if the workshop rolled them down. No natives here: showroom.cpp passes them in (tests\ has its own).
#pragma once
#include <algorithm>

namespace vdoors {
// The game's door numbers (in game: a side at a time, not front and rear as in GTA V), and the bone each hangs on (none: the
// vehicle has no such door).
struct Door { const char* name; const char* bone; };
constexpr Door kDoors[] = {{"Driver's Door", "door_dside_f"}, {"Rear Left Door", "door_dside_r"}, {"Passenger's Door", "door_pside_f"},
                           {"Rear Right Door", "door_pside_r"}, {"Hood", "bonnet"}, {"Trunk", "boot"}};
constexpr int kCount = int(sizeof(kDoors) / sizeof(kDoors[0]));

struct Game {  // on the workshop's vehicle
    bool (*has)(int door);
    bool (*isOpen)(int door);
    void (*move)(int door, bool open);
    void (*windows)(bool down);
};

class Doors {
public:
    // The vehicle's doors as they are: read once, when the workshop opens on it.
    void begin(const Game& g) {
        *this = Doors{};
        m_game = g;
        for (int i = 0; i < kCount; ++i) {
            m_has[i] = g.has(i);
            m_open[i] = m_was[i] = m_has[i] && g.isOpen(i);
        }
        m_on = true;
    }
    bool on() const { return m_on; }
    bool has(int i) const { return m_on && i >= 0 && i < kCount && m_has[i]; }
    bool open(int i) const { return has(i) && m_open[i]; }
    int count() const { int n = 0; for (int i = 0; i < kCount; ++i) n += has(i); return n; }
    int openCount() const { int n = 0; for (int i = 0; i < kCount; ++i) n += open(i); return n; }
    bool windowsDown() const { return m_on && m_windows; }

    void set(int i, bool on, double now) {
        if (!has(i)) return;
        m_open[i] = on;
        m_checkAt[i] = now + kCheck;
        m_tries[i] = 0;
        m_game.move(i, on);
    }
    void all(bool on, double now) { for (int i = 0; i < kCount; ++i) if (open(i) != on) set(i, on, now); }
    void windows(bool down) {
        if (!m_on || m_windows == down) return;
        m_windows = down;
        m_game.windows(down);
    }
    // A new hood or door comes on shut: one that should be open is opened again. A few tries, then it's believed shut.
    void tick(double now) {
        if (!m_on) return;
        for (int i = 0; i < kCount; ++i) {
            if (!open(i) || now < m_checkAt[i]) continue;
            m_checkAt[i] = now + kCheck;
            if (m_game.isOpen(i)) { m_tries[i] = 0; continue; }
            if (++m_tries[i] > kTries) m_open[i] = false;
            else m_game.move(i, true);
        }
    }
    // HERE: the vehicle is still there.
    void end(bool here) {
        if (m_on && here) {
            for (int i = 0; i < kCount; ++i)  // as told, and as it is: a new part comes on shut
                if (has(i) && (m_open[i] != m_was[i] || m_game.isOpen(i) != m_was[i])) m_game.move(i, m_was[i]);
            if (m_windows) m_game.windows(false);
        }
        *this = Doors{};
    }

private:
    static constexpr double kCheck = 1.5;  // a door takes about a second to open
    static constexpr int kTries = 3;
    Game m_game{};
    bool m_on = false, m_windows = false, m_has[kCount] = {}, m_open[kCount] = {}, m_was[kCount] = {};
    double m_checkAt[kCount] = {};
    int m_tries[kCount] = {};
};
}  // namespace vdoors