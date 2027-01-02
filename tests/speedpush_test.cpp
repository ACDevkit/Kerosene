// No Speed Limit's decisions (src/speedpush.h, 0.15.1) on simulated drives and flights at 30, 60 and 144 fps.
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\speedpush_test.cpp /Fe:build\speedpush_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror tests/speedpush_test.cpp -o build/speedpush_test
#include "../src/speedpush.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using speedpush::In;
using speedpush::Push;

static int g_fail = 0, g_pass = 0;
static float g_fps = 60.f;
static const char* g_who = "";
static void check(bool ok, const char* what, double got = 0) {
    if (ok) ++g_pass;
    else ++g_fail, std::printf("FAIL: %.0f fps, %s: %s (%.2f)\n", double(g_fps), g_who, what, got);
}

// A vehicle: its pull at rest (m/s2), its real top speed, what the air takes past it, and gear changes.
struct Car { const char* name; float pull, top, past; bool gears; };
// The way it is on. held: traffic or a corner keeps it at this speed. bumps: how much the measured speed jumps about (m/s).
struct Road {
    bool gas = true, grip = true, fair = true, air = false;
    float steer = 0, hill = 0, own = 0, least = 40, gain = 3, extra = 0.5f, held = 0, bumps = 0;
};
struct Run {
    float v = 0, most = 0, beganAt = 0;
    double t = 0;
    Push p;
    int began = 0;
    bool slower = false;  // it asked for less than the vehicle had
};

static float frame(Run& r, const Car& c, const Road& w) {
    const float dt = 1.f / g_fps, part = r.v * r.v / (c.top * c.top);
    float a = w.gas ? c.pull * (1.f - part) : -1.f - c.pull * part;
    if (r.v > c.top) a -= c.past * (r.v - c.top);
    if (c.gears && w.gas && r.v < c.top * 0.95f && std::fmod(r.t, 2.2) < 0.35) a = -1.f;
    if (!w.grip) a = 0;
    r.v = std::fmax(0.f, r.v + (a - w.hill) * dt);
    if (w.held > 0) r.v = std::fmin(r.v, w.held);
    r.t += double(dt);
    In i;
    i.now = r.t, i.dt = dt, i.speed = r.v + w.bumps * (float(std::rand() % 2001) / 1000.f - 1.f);
    i.gas = w.gas, i.grip = w.grip, i.fair = w.fair, i.steer = w.steer, i.air = w.air;
    i.own = w.own, i.least = w.least, i.gain = w.gain, i.extra = w.extra;
    const bool on = r.p.on >= 0;
    const float to = speedpush::step(&r.p, i);
    if (!on && r.p.on >= 0 && ++r.began == 1) r.beganAt = r.v;
    if (to > 0) {
        r.slower = r.slower || to < i.speed;
        r.v += to - i.speed;
    }
    r.most = std::fmax(r.most, r.v);
    return to;
}
// Seconds of that; returns the highest speed it asked for (0: nothing).
static float go(Run& r, const Car& c, const Road& w, double seconds) {
    float asked = 0;
    for (int k = 0, n = int(double(g_fps) * seconds); k < n; ++k) asked = std::fmax(asked, frame(r, c, w));
    return asked;
}
static void until(Run& r, const Car& c, const Road& w, float speed) {
    while (r.v < speed && r.t < 200) frame(r, c, w);
}

static void cars() {
    const Car car{"a car", 8, 55, 0.3f, true};
    const Car truck{"a truck", 2.5f, 32, 0.3f, true}, fast{"a fast car", 20, 80, 0.4f, true}, bike{"a bike", 12, 60, 0.4f, true};
    for (const Car& c : {car, truck, fast, bike})
        for (float number : {0.85f, 1.f, 1.25f}) {  // the game's number for its top speed against its real one
            g_who = c.name;
            Run r;
            Road w;
            w.own = c.top * number;
            while (r.t < 120 && !r.began) frame(r, c, w);
            const float at = r.beganAt / c.top;
            check(r.began == 1 && at > 0.75f && at < 1.03f, "begins near its own top", at);
            float worst = 0;
            for (int k = 0; k < 40; ++k) {
                const float v0 = r.v;
                go(r, c, w, 0.5);
                worst = std::fmax(worst, (r.v - v0) / 0.5f);
            }
            check(worst < std::fmax(3.8f, c.pull * 0.45f), "gains no more than its engine or 3 m/s each second", worst);
            go(r, c, w, 40);
            check(r.v > w.own * 1.395f && r.most < w.own * 1.53f, "ends at +50%", r.v / w.own);
            check(!r.slower, "never asks for less speed than it has");
        }
    g_who = "a car";
    Road w;
    w.own = 55;
    for (float held : {15.f, 23.f, 32.f}) {  // the accelerator all the way down in town
        Run a, b, d;
        Road traffic = w, corner = w, hill = w;
        traffic.held = held;
        corner.held = held, corner.steer = 0.6f, corner.fair = false;
        hill.hill = car.pull * (1 - held * held / (car.top * car.top)), hill.fair = false;
        go(a, car, traffic, 60), go(b, car, corner, 60), go(d, car, hill, 60);
        check(a.began + b.began + d.began == 0, "held up by traffic, a corner, a hill: not pushed", held);
    }
    Run r;
    until(r, car, w, 70);
    check(r.v >= 70, "gets to 70 m/s", r.v);
    Run k = r;
    Road turn = w;
    turn.steer = 0.9f, turn.fair = false;
    float asked = go(k, car, turn, 1);
    check(asked == 0 && k.v < 70, "steering hard: no push, it slows down as it would", k.v);
    const float slowed = k.v;
    go(k, car, w, 3);
    check(k.v > slowed && k.v < slowed + 9.5f, "straight again: gently on", k.v - slowed);
    k = r;
    k.v -= 5;
    go(k, car, w, 1);
    check(k.v > 62 && k.v < 68.3f, "what a scrape took stays taken", k.v);
    k = r;
    k.v = 20;
    asked = go(k, car, w, 2);
    check(asked == 0 && k.p.on < 0, "a crash ends it", k.v);
    k = r;
    Road jump = w;
    jump.grip = false;
    asked = go(k, car, jump, 1.5);
    check(asked == 0, "in the air: no push", asked);
    const float land = k.v;
    go(k, car, w, 4);
    check(k.v > land + 5 && k.v < land + 12.6f, "landed: on from the speed it has", k.v - land);
    k = r;
    Road off = w;
    off.gas = false;
    asked = go(k, car, off, 2);
    check(asked == 0 && k.v < 56, "letting go ends it at once", k.v);
    k = r;
    k.v = 120;  // a boost far past +50%
    asked = go(k, car, w, 0.3);
    check(asked == 0, "past the chosen top: it slows down by itself", asked);
    for (float bumps : {0.05f, 0.3f}) {
        Run b;
        until(b, car, w, 62);
        Road rough = w;
        rough.bumps = bumps;
        const float v0 = b.v;
        go(b, car, rough, 5);
        check(b.v - v0 > 9 && b.v - v0 < 19 && b.p.on >= 0, "a bumpy road: about 3 m/s each second", (b.v - v0) / 5);
    }
    Run f;
    Road free = w;
    free.extra = 0;
    go(f, car, free, 60);
    const float v0 = f.v;
    go(f, car, free, 20);
    check(f.v - v0 > 45 && f.v - v0 < 63, "no limit: about 50 m/s more in 20 s", f.v - v0);
    free.gain = 50;
    go(f, car, free, 60);
    check(f.v <= 1000.f, "no limit: ends at the safety stop", f.v);
}

// The game has no number for these: they begin where they stop gaining.
static void planesAndBoats() {
    const Car plane{"a plane", 5, 70, 0.6f, false}, boat{"a boat on waves", 4, 28, 0.5f, false};
    Road air, sea;
    air.least = 35, air.air = true;
    sea.least = 8, sea.bumps = 0.3f;
    for (const Car* c : {&plane, &boat}) {
        g_who = c->name;
        const Road& w = c == &plane ? air : sea;
        Run r;
        while (r.t < 200 && !r.began) frame(r, *c, w);
        check(r.began == 1 && r.beganAt > c->top * 0.78f, "begins where it stops gaining", r.beganAt);
        go(r, *c, w, 60);
        check(r.v > r.p.own * 1.36f && r.v < r.p.own * 1.55f, "ends at +50% of that", r.v / r.p.own);
    }
    g_who = "a plane";
    Run up;
    Road climb = air;
    climb.hill = 3, climb.fair = false;
    const float asked = go(up, plane, climb, 90);
    check(asked == 0, "climbing: not pushed", asked);
}

// An aircraft without a limit keeps what Speed Boost gave it. The air takes far more off here than from a car.
static void boostedAircraft() {
    for (const Car& c : {Car{"a small plane", 7.4f, 70, 0, false}, Car{"a helicopter", 6, 52, 0, false}}) {
        g_who = c.name;
        Road air;
        air.air = true, air.extra = 0, air.least = c.top > 60 ? 35.f : 25.f;
        Run r;
        until(r, c, air, c.top * 0.8f);
        check(!r.began && r.t < 20, "its own engine takes it up to its top", r.t);
        for (int k = 0; k < 10; ++k) r.v += 15, go(r, c, air, 0.2);
        const float v0 = r.v;
        check(v0 > c.top * 0.8f + 110, "ten boosts: it has their speed", v0);
        go(r, c, air, 10);
        check(r.v > v0 + 15 && r.v < v0 + 33, "keeps it and gains 3 m/s each second", (r.v - v0) / 10);
        Road off = air;
        off.gas = false;
        Run l = r;
        float asked = go(l, c, off, 1.5);
        check(asked == 0 && l.v < r.v * 0.7f, "letting go slows it at once", l.v / r.v);
        const float again = l.v;
        go(l, c, air, 2);
        check(l.p.on >= 0 && l.v > again * 0.87f, "the throttle again: on from there", l.v / again);
        Run h = r;
        h.v *= 0.67f;
        const float left = h.v;
        go(h, c, air, 3);
        check(h.p.on >= 0 && h.v > left * 0.85f && h.v < left + 10, "a hard turn: on from what it left", h.v / left);
        Run lim = r;  // +50% is chosen on the way: its own top hasn't shown yet, so it slows down until it has
        Road half = air;
        half.extra = 0.5f;
        asked = frame(lim, c, half);
        check(asked == 0, "a limit chosen on the way: no push", asked);
        go(lim, c, half, 90);
        check(lim.v > c.top * 1.3f && lim.v < c.top * 1.57f, "and it ends at +50% of its real top", lim.v / c.top);
        Run s;
        go(s, c, air, 6);
        Road sky = air;
        sky.hill = 8.5f, sky.fair = false;
        asked = go(s, c, sky, 8);
        check(!s.began && asked == 0, "a steep climb: not pushed", asked);
        check(!r.slower && !l.slower && !h.slower && !lim.slower, "never asks for less speed than it has");
    }
}

int main() {
    for (float fps : {30.f, 60.f, 144.f}) {
        g_fps = fps;
        cars();
        planesAndBoats();
        boostedAircraft();
    }
    std::printf("speedpush_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
