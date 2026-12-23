#pragma once

// Track one entry attempt. The game may reject a locked car before it creates a door task,
// or a script may relock it while the player is still walking to the door.
namespace caraccess {
template <class Handle> struct Attempt {
    Handle player{}, car{};
    double until = 0, probeUntil = 0, nextProbe = 0, nextCheck = 0;
    void clear() { *this = Attempt{}; }

    // All decisions below run on the script fiber. The adapter verifies the
    // entity and range again before each write (including after a relock).
    template <class Scene> void tick(Scene& s, double now, bool enabled) {
        if (!enabled) {
            clear();
            return;
        }
        const bool pressed = s.press();
        if (car.valid() && now > until) clear();
        if (!pressed && !car.valid() && (probeUntil <= 0 || now > probeUntil)) return;
        const Handle who = s.player();
        if (!who.valid()) {
            clear();
            return;
        }
        if (player != who) {
            clear();
            if (!pressed) return;
            player = who;
        }
        if (s.seated(who)) {
            if (car.valid() && now <= until && s.driving(who, car) && s.valid(who, car)) s.start(car);
            clear();
            return;
        }
        if (!s.ready(who)) {
            clear();
            return;
        }
        if (pressed) {
            probeUntil = now + .25;
            nextProbe = now;
        }
        // The game's own door task has priority over camera and focus hints.
        // On a refused car this task may never start in the first place.
        Handle selected = s.entering(who);
        const bool direct = selected.valid();
        if (!direct && probeUntil > 0 && now <= probeUntil && now >= nextProbe) {
            selected = s.focus(who);
            nextProbe = now + .14;
        }
        if (selected.valid()) {
            probeUntil = 0;
            if (selected != car || pressed) {
                const bool again = selected == car;
                if (!s.valid(who, selected)) {
                    clear();
                    return;
                }
                car = selected;
                until = now + 4.0;
                nextCheck = now + .15;
                s.unlock(who, car, again, direct);
                return;
            }
        }
        if (pressed) car = {}; // never keep working on a previous unconfirmed target
        if (!car.valid() || now < nextCheck) return;
        if (!s.valid(who, car)) {
            clear();
            return;
        }
        nextCheck = now + .15;
        if (s.locked(car)) s.unlock(who, car, false, direct);
    }
};
} // namespace caraccess
