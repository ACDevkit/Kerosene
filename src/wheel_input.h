// Kerosene - a pad gesture on top of the game's weapon wheel. No game calls. See tests/wheel_input_test.cpp.
#pragma once
#include <cmath>
#include <cstdint>

namespace wheel {
constexpr int kOpen = 0x100, kBack = 0x2000, kDown = 2, kLeft = 4, kRight = 8;  // XInput layout
constexpr int kCancel = kBack | 0x200 | 0x10 | 0x20;  // B, item tab, pause or map

// Sticks are in XInput coordinates, up positive. Keep the last sector as the stick returns to centre.
inline int sector(int x, int y, int previous) {
    if (double(x) * x + double(y) * y < 14000.0 * 14000.0) return previous;
    const double angle = std::atan2(double(x), double(y)) * (4.0 / 3.141592653589793);
    return int(std::floor(angle + 8.5)) % 8;
}

struct Event {
    bool visible = false, release = false, add = false;
    int slot = -1, step = 0;
};

struct Gesture {
    double start = 0, last = 0, repeat = 0;
    int before = 0, slot = -1;
    bool blocked = true, visible = false;

    // A disconnected pad, missing frames, a menu or a button combination must never look like a release.
    // Wait for a neutral shoulder after any interruption, including enabling this option mid-gesture.
    Event poll(double now, bool valid, int buttons, int x, int y, bool nativeWheel) {
        const bool held = (buttons & kOpen) != 0;
        const bool lost = now < last || now - last > 0.45;
        const int prev = before;
        last = now;
        before = buttons;
        if (!valid || lost || (buttons & kCancel) || (buttons & (kLeft | kRight)) == (kLeft | kRight)) blocked = true;
        if (!held || blocked) {
            Event out;
            out.release = visible && !blocked && sector(x, y, slot) == slot;
            visible = false;
            blocked = !valid || held;
            slot = -1;
            return out;
        }
        if (!(prev & kOpen)) start = now;
        // On some layers the action is not reported. A longer deliberate hold still works there and in missions.
        if (!visible && now - start < (nativeWheel ? 0.18 : 0.60)) return {};
        visible = true;
        Event out;
        out.visible = true;
        out.slot = sector(x, y, slot);
        const int nav = buttons & 15;
        const bool fresh = nav != (prev & 15);
        if (nav == kLeft || nav == kRight) {
            if (fresh || (out.slot == slot && now >= repeat)) {
                out.step = nav == kLeft ? -1 : 1;
                repeat = now + (fresh ? 0.38 : 0.11);
            } else if (out.slot != slot) {
                repeat = INFINITY;  // changing sector disarms a held direction until pressed again
            }
        }
        out.add = nav == kDown && fresh;
        slot = out.slot;
        return out;
    }
};

// The physical place is the game's choice. A stick direction identifies only the kind. An ordinary take may
// exchange a verified gun in hand; an explicit add or a new grant with space must not displace one.
enum class Room { Stop, Free, Swap };
inline Room room(int count, int cap, bool add, bool grant, bool identified) {
    if (cap < 1 || cap > 2 || count < 0 || count > cap) return Room::Stop;
    if (count < cap && (!count || add || grant || !identified)) return Room::Free;
    return !add && identified ? Room::Swap : Room::Stop;
}

// Retrying a delayed draw does not request a second copy. Yield to a different weapon selected by the player.
struct Draw {
    uint32_t target = 0, before = 0;
    int tries = 0;
    double next = 0;
    enum class Step { Wait, Request, Done, Cancel };
    Step poll(double now, uint32_t hand, uint32_t unarmed, bool sameGuid) {
        if (hand == target && sameGuid) return Step::Done;
        if (hand && hand != unarmed && hand != target && hand != before) return Step::Cancel;
        if (now < next) return Step::Wait;
        next = now + (++tries < 3 ? 0.24 : 1.0);
        return Step::Request;
    }
};
}  // namespace wheel
