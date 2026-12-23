#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "../src/steal_cars.h"

struct Id {
    int id = 0;
    bool valid() const { return id != 0; }
    bool operator==(Id x) const { return id == x.id; }
    bool operator!=(Id x) const { return id != x.id; }
};
struct Test {
    Id who{1}, door{}, target{}, seat{}, last{};
    bool hit = false, live = true, relocked = false, blocked = false;
    int playerCalls = 0, probes = 0, enters = 0, writes = 0, started = 0, retries = 0;
    bool press(double) const { return hit; }
    Id player() {
        ++playerCalls;
        return who;
    }
    bool ready(Id) const { return !blocked; }
    bool seated(Id) const { return seat.valid(); }
    bool driving(Id, Id v) const { return v == seat; }
    bool valid(Id, Id v) const { return live && v.valid(); }
    Id entering(Id) {
        ++enters;
        return door;
    }
    Id focus(Id) {
        ++probes;
        return target;
    }
    bool locked(Id) const { return relocked; }
    void unlock(Id, Id v, bool again, bool) {
        last = v;
        ++writes;
        retries += again;
        relocked = false;
    }
    void start(Id) { ++started; }
};

// A retry can miss on the input frame. Stop writes while looking, but keep the
// identity and original deadline until the new selection is confirmed.
static void delayedRetry(double pressedAt, int resolvedId, bool expectRetry) {
    caraccess::Attempt<Id> a;
    Test t;
    t.hit = true;
    t.target = {7};
    a.tick(t, 1, true);
    t.hit = false;
    a.tick(t, 1.1, true);
    t.hit = true;
    t.target = {};
    t.relocked = true;
    a.tick(t, pressedAt, true);
    t.hit = false;
    a.tick(t, pressedAt + .1, true);
    assert(!a.car.valid() && t.writes == 1 && t.relocked);
    t.target = {resolvedId};
    a.tick(t, pressedAt + .15, true);
    assert(t.writes == 2 && t.last.id == resolvedId && t.retries == int(expectRetry));
}

static void changedDoorTarget() {
    caraccess::Attempt<Id> a;
    Test t;
    t.hit = true;
    t.target = {7};
    a.tick(t, 1, true);
    // A late door task points elsewhere. Neither vehicle should get another write.
    t.hit = false;
    t.door = {8};
    t.relocked = true;
    a.tick(t, 1.15, true);
    a.tick(t, 1.4, true);
    assert(t.writes == 1 && t.last.id == 7 && t.relocked && !a.car.valid());
    t.hit = true;
    a.tick(t, 1.5, true);
    assert(t.writes == 2 && t.last.id == 8 && t.retries == 0);
}

int main() {
    caraccess::EntryButton button;
    assert(button.press(true, true, 0));
    assert(button.press(true, false, 1));
    assert(!button.press(false, true, 1.023));
    assert(button.press(false, true, 2));
    assert(!button.press(true, false, 2.022));
    assert(button.press(true, false, 3));
    assert(button.press(true, false, 3.05));
    assert(button.press(false, true, 3.2));
    assert(button.press(false, true, 3.25));
    delayedRetry(2, 7, true);
    delayedRetry(2, 8, false);
    delayedRetry(4.95, 7, false); // resolution crosses the original four-second deadline
    changedDoorTarget();
    using A = caraccess::Attempt<Id>;
    A a;
    Test t;
    t.seat = {6};
    for (int f = 0; f < 1000000; f++) a.tick(t, f / 120., true);
    assert(!t.probes && !t.enters && !t.playerCalls && !t.writes);
    t.hit = true;
    a.tick(t, 1, true);
    assert(!t.probes && !t.writes);
    t.seat = {};
    t.target = {7};
    a.tick(t, 2, false);
    assert(!t.writes);
    t.blocked = true;
    a.tick(t, 3, true);
    assert(!t.writes);
    t.blocked = false;
    a.tick(t, 4, true);
    assert(t.writes == 1 && t.last.id == 7 && !t.retries);
    t.hit = false;
    t.relocked = true;
    a.tick(t, 4.14, true);
    assert(t.writes == 1);
    a.tick(t, 4.16, true);
    assert(t.writes == 2 && !t.relocked);
    t.hit = true;
    a.tick(t, 4.7, true);
    assert(t.writes == 3 && t.retries == 1);
    t.hit = false;
    t.seat = {7};
    a.tick(t, 5, true);
    assert(t.started == 1);
    a.tick(t, 5.1, true);
    assert(t.started == 1);
    t.seat = {};
    t.hit = true;
    t.door = {8};
    a.tick(t, 6, true);
    assert(t.last.id == 8 && t.writes == 4);
    t.hit = false;
    t.who = {2};
    t.relocked = true;
    a.tick(t, 6.6, true);
    assert(t.writes == 4);
    t.hit = true;
    a.tick(t, 7, true);
    t.live = false;
    t.hit = false;
    t.relocked = true;
    a.tick(t, 7.3, true);
    assert(t.writes == 5);
    t.live = true;
    t.hit = true;
    a.tick(t, 8, true);
    t.hit = false;
    t.seat = {2};
    a.tick(t, 8.2, true);
    assert(t.started == 1);
    for (int fps : {15, 30, 60, 90, 120, 165, 240}) {
        Test b;
        A state;
        for (int i = 0; i < fps * 10; i++) {
            b.hit = i == 0;
            b.door = {9};
            state.tick(b, double(i) / fps, true);
        }
        assert(b.writes == 1 && !state.car.valid());
        b = {};
        state = {};
        for (int i = 0; i < fps * 2; i++) {
            b.hit = i == 0;
            state.tick(b, double(i) / fps, true);
        }
        assert(!b.writes && b.probes <= 2 && b.enters <= fps / 4 + 1);
        b = {};
        state = {};
        for (int i = 0; i < fps * 2; i++) {
            b.hit = i == 0;
            if (i == 1) b.door = {4};
            state.tick(b, double(i) / fps, true);
        }
        assert(b.writes == 1 && b.last.id == 4);
        b.relocked = true;
        state.tick(b, 2.1, false);
        state.tick(b, 2.3, true);
        assert(b.writes == 1);
    }
    puts("PASS 1M idle frames, 7 frame rates, missing/late targets, relock, retry, passenger/driver, despawn, switch "
         "and timeouts");
}
