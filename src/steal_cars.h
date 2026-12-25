#pragma once

namespace caraccess {
// A single press can reach the pad/keyboard sample and GTA's Enter action one frame apart.
// Ignore only the matching echo. Repeated presses from the same source still count.
struct EntryButton {
    enum Source { None, Physical, Game };
    Source expected = None;
    double until = 0;
    bool press(bool physical, bool game, double now) {
        if (!physical && !game) return false;
        if (physical && game) {
            expected = None;
            return true;
        }
        const Source source = physical ? Physical : Game;
        if (expected == source && now <= until) {
            expected = None;
            return false;
        }
        expected = physical ? Game : Physical;
        until = now + .075;
        return true;
    }
};

// Track one entry attempt. The game may reject a locked car before it creates a door task,
// or a script may relock it while the player is still walking to the door.
template <class Handle> struct Attempt {
    Handle player{}, car{}, lastConfirmed{};
    double until = 0, probeUntil = 0, nextProbe = 0, nextCheck = 0;
    void clear() { *this = Attempt{}; }

    // All decisions below run on the script fiber. The adapter verifies the
    // entity and range again before each write (including after a relock).
    template <class Scene> void tick(Scene& s, double now, bool enabled) {
        if (!enabled) {
            clear();
            return;
        }
        const bool pressed = s.press(now);
        // Expiring a previous selection must not cancel a newer input's pending search.
        if (lastConfirmed.valid() && now > until) {
            car = {};
            lastConfirmed = {};
        }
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
            // Stop watching the old target immediately. Only a confirmed match can retry it.
            car = {};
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
            if (car.valid() && selected != car) {
                // This press already unlocked a vehicle. A different door task cancels the watch.
                car = {};
                return;
            }
            if (!car.valid()) {
                if (!s.valid(who, selected)) {
                    clear();
                    return;
                }
                const bool again = selected == lastConfirmed;
                lastConfirmed = car = selected;
                until = now + 4.0;
                nextCheck = now + .15;
                s.unlock(who, car, again, direct);
                return;
            }
        }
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
