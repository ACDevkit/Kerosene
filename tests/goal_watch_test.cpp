// Auto Teleport to Objective's rules (src/goal_watch.h, 0.15.1), run through missions made up here: marks on the map, you, the
// teleports.
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\goal_watch_test.cpp /Fe:build\goal_watch_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror tests/goal_watch_test.cpp -o build/goal_watch_test
#include "../src/goal_watch.h"

#include <cstdio>
#include <functional>
#include <random>

static int g_fail = 0, g_pass = 0;
#define CHECK(c, what) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL: %s\n", what); } } while (0)

struct Mark { int id; float x, y, vx = 0, vy = 0; bool moves = false; float radius = 0; bool onBoard = false; };  // m, m/s
struct World {  // two looks a second; a teleport takes 1.5 s
    goals::Watch watch;
    goals::You you;
    double t = 0, busyUntil = -1, landed = -100;
    float x = 0, y = 0, vx = 0, vy = 0, toX = 0, toY = 0;
    float high = 0;  // flying this high: a teleport arrives 80 m before the place, and you fly on
    bool scene = false, refuse = false;
    std::vector<Mark> marks;
    std::vector<double> at;  // the teleports: when, and to which mark
    std::vector<int> to;
    int left = 0, wrong = 0;  // left to you; went while it mustn't

    void step() {
        t += 0.5;
        if (busyUntil < 0) x += vx * 0.5f, y += vy * 0.5f;
        else if (t >= busyUntil) x = toX - (high > 0 ? 80.f : 0.f), y = toY, busyUntil = -1, landed = t;
        std::vector<goals::Goal> list;
        for (Mark& m : marks) {
            m.x = m.onBoard ? x + 2 : m.x + m.vx * 0.5f;
            m.y = m.onBoard ? y : m.y + m.vy * 0.5f;
            const float d = std::hypot(std::hypot(m.x - x, m.y - y), m.onBoard ? 0.f : high);
            list.push_back({m.id, m.x, m.y, std::max(0.f, d - m.radius), m.moves});
        }
        you.now = t, you.free = !scene && busyUntil < 0, you.x = x, you.y = y;
        size_t n = 0;
        const goals::Do what = watch.look(you, list, &n);
        left += what == goals::Do::Leave;
        if (what != goals::Do::Go) return;
        bool there = false;
        for (size_t i = 0; i < list.size(); ++i) there |= list[i].dist < you.from && !marks[i].onBoard;
        wrong += !you.free || there || t - landed < goals::kLanded;
        at.push_back(t), to.push_back(list[n].id);
        watch.went(!refuse, list[n], t);
        if (!refuse) busyUntil = t + 1.5, toX = list[n].x, toY = list[n].y;
    }
    void run(double seconds, const std::function<void()>& each = {}) {
        for (const double end = t + seconds; t < end;) {
            step();
            if (each) each();
        }
    }
    void done(int id) { marks.erase(std::remove_if(marks.begin(), marks.end(), [&](const Mark& m) { return m.id == id; }), marks.end()); }
    size_t jumps() const { return at.size(); }
    size_t mostInFiveMinutes(std::function<bool(size_t, size_t)> same) const {
        size_t most = 0;
        for (size_t i = 0; i < at.size(); ++i) {
            size_t n = 0;
            for (size_t k = i; k < at.size() && at[k] - at[i] < goals::kOften; ++k) n += same(i, k);
            most = std::max(most, n);
        }
        return most;
    }
};
static World byHand() { World w; w.watch.byHand(); return w; }

int main() {
    {
        World w = byHand();
        w.run(5);
        w.marks = {{1, 800, 0}};
        const double shown = w.t;
        w.run(6);
        CHECK(w.jumps() == 1 && w.at[0] - shown >= 1 && w.at[0] - shown <= 2, "a new objective: there once, about a second after it shows");
        w.marks = {{2, 800, 1500}};
        w.run(2);
        w.marks = {{3, 2000, 1500}};
        w.run(20);
        CHECK(w.jumps() == 3 && !w.wrong, "the ones after it too, never within three seconds of landing");
    }
    {
        World hand = byHand(), back;
        hand.marks = back.marks = {{1, 900, 0}};
        hand.run(5);
        back.run(60);
        CHECK(hand.jumps() == 1 && !back.jumps(), "on the map already: new when you switch it on, not when it comes back on by itself");
        back.marks = {{2, 100, 900}};
        back.run(5);
        CHECK(back.jumps() == 1, "the next one is");
    }
    {
        World w = byHand();
        w.marks = {{1, 40, 0}};
        w.run(5);
        w.x = -300;
        w.run(60);
        CHECK(!w.jumps(), "one you were at: you aren't taken back to it");
        w.you.from = 25;
        w.marks = {{2, -260, 0}};
        w.run(5);
        CHECK(w.jumps() == 1, "40 m away with 25 m picked: taken there");
    }
    {
        World w = byHand();
        w.marks = {{1, 400, 0}};
        w.scene = true, w.vx = 50;  // not in control, so that nothing happens on the way
        w.run(20);
        w.scene = false, w.vx = 0;
        w.run(5);
        CHECK(w.jumps() == 1, "driving past one at speed isn't being there");
    }
    {
        World w = byHand();
        w.marks = {{1, 500, 0, 30, 0, true}};
        int n = 0;
        w.run(120, [&] { if (++n % 20 == 0) ++w.marks[0].id; });
        CHECK(w.jumps() == 1, "someone who drives off: once, even when their mark is made anew");
    }
    {
        World w = byHand();
        w.marks = {{1, 900, 0}, {2, 300, 0}, {3, 0, -2000}, {4, 0, 1200}, {5, -400, 0}};
        w.run(60);
        CHECK(w.to == std::vector<int>{2}, "five at once: the nearest, and it leaves you there until that one's done");
        for (int id : {2, 1, 5, 4, 3}) w.done(id), w.run(20);
        CHECK(w.jumps() == 5 && !w.wrong, "then on, five in all");
    }
    {
        World w = byHand();
        w.marks = {{1, 500, 0}, {2, 1500, 0}};
        w.run(6);
        w.x += 120;
        w.run(60);
        CHECK(w.jumps() == 1, "120 m from the last one, not done: you stay");
        w.x -= 400;
        w.run(5);
        CHECK(w.jumps() == 2, "far from it: on to the next");
    }
    for (bool stop : {false, true}) {  // the teleport makes the mission fail; you start again, with a stop on the way or without
        World w = byHand();
        for (int round = 0, id = 1; round < 30; ++round) {
            w.x = w.y = 0;
            if (stop) w.marks = {{++id, 400, 0}}, w.run(8);
            w.marks = {{stop ? ++id : id += 2, 400, 1500}};
            w.run(stop ? 9 : 20);
            w.marks.clear();
            w.run(15);
        }
        double closest = 1e9;
        for (size_t i = 1; i < w.jumps(); ++i) if (!stop) closest = std::min(closest, w.at[i] - w.at[i - 1]);
        CHECK(closest >= goals::kLast, "a mission that fails for it: not straight back within two minutes");
        CHECK(w.mostInFiveMinutes([&](size_t a, size_t b) { return (w.to[a] - w.to[b]) % 2 == 0; }) <= 2, "no place a third time in five minutes");
        CHECK(w.left > 0, "it says that this one is left to you");
    }
    {
        World w = byHand();
        const float y[] = {0, 2000, 0};
        for (int i = 0; i < 3; ++i) w.marks = {{i + 1, 700, y[i]}}, w.run(15);
        CHECK(w.jumps() == 3 && !w.left, "a house, a depot, the house again: three teleports");
    }
    {
        World w = byHand();
        w.scene = true;
        w.marks = {{1, 700, 0}};
        w.run(40);
        const double end = w.t;
        const bool waited = !w.jumps();
        w.scene = false;
        w.run(4);
        CHECK(waited && w.jumps() == 1 && w.at[0] - end >= 1 && w.at[0] - end <= 2, "a scene: it waits until a second after it");
    }
    {
        World w = byHand();
        w.marks = {{1, 700, 0}};
        w.run(6);
        w.marks[0].x = 1400;
        w.run(6);
        CHECK(w.jumps() == 2, "a fixed mark put elsewhere: a new objective");
        w.x = 0;
        int n = 0;
        w.run(60, [&] { w.marks[0].x = 1400.f + float(++n % 3) * 5.f; });
        CHECK(w.jumps() == 2, "one that shakes a little: the same");
    }
    {
        World w = byHand();
        w.marks = {{1, 200, 0, 0, 0, false, 250}};
        w.run(10);
        const bool stayed = !w.jumps();
        w.marks = {{2, 2000, 0, 0, 0, false, 250}};
        w.run(10);
        CHECK(stayed && w.jumps() == 1, "an area you're in: you're there; one far away: taken there");
    }
    {
        World w = byHand();
        w.refuse = true;
        w.marks = {{1, 700, 0}};
        w.run(120);
        CHECK(w.jumps() == 3, "a teleport that can't start: three tries");
    }
    {
        World w = byHand();
        w.marks = {{1, 20, 0, 0, 0, true}, {2, 900, 0}};
        w.run(30);
        const bool stayed = !w.jumps();
        w.x = 18, w.vx = 15, w.you.driving = true, w.marks[0].onBoard = true;
        w.run(5);
        CHECK(stayed && w.to == std::vector<int>{2}, "beside a marked car you stay; driving it, on to the other one");
        World slow = byHand();
        slow.x = -30, slow.vx = 6, slow.you.driving = true;
        slow.marks = {{1, 0, 3, 0, 0, true}, {2, 900, 0}};
        slow.run(8);
        CHECK(!slow.jumps(), "slowly past someone marked: they aren't taken for a passenger");
    }
    for (double takes : {0.0, 8.0}) {  // in a plane with a mark of its own, seven places, each done `takes` s after coming within 110 m
        World w = byHand();
        w.vx = 60, w.high = 50, w.you.driving = true, w.you.keep = 600;
        w.marks = {{99, 0, 0, 0, 0, true, 0, true}};
        for (int i = 0; i < 7; ++i) w.marks.push_back({i, 2000.f * std::cos(float(i)), -4000.f + 2000.f * std::sin(float(i)), 0, 0, true});
        std::vector<double> since(7, -1);
        int undone = 0;
        size_t jumped = 0;
        w.run(240, [&] {
            if (w.jumps() > jumped && jumped++)
                for (const Mark& m : w.marks) undone += m.id == w.to[jumped - 2];
            for (int i = 0; i < 7; ++i)
                for (const Mark m : std::vector<Mark>(w.marks)) {
                    if (m.id != i) continue;
                    if (since[size_t(i)] < 0 && w.busyUntil < 0 && std::hypot(std::hypot(m.x - w.x, m.y - w.y), w.high) < 110) since[size_t(i)] = w.t;
                    if (since[size_t(i)] >= 0 && w.t - since[size_t(i)] >= takes) w.done(i);
                }
        });
        CHECK(w.jumps() == 7 && w.marks.size() == 1 && !undone, "a plane, seven places: one after the other, never to the plane itself");
    }
    {
        std::mt19937 rnd(7);
        auto r = [&](int n) { return int(rnd() % unsigned(n)); };
        auto place = [&] { return float(r(6000) - 3000); };
        int goes = 0, wrong = 0, twice = 0;
        for (int day = 0; day < 40; ++day) {
            World w;
            if (day % 2) w.watch.byHand();
            w.you.from = float(25 << day % 4);
            for (int s = 0, id = 1; s < 4000; ++s) {
                const int what = r(100);
                if (what < 3 && w.marks.size() < 14) {
                    const bool moves = r(2) != 0;
                    w.marks.push_back({++id, place(), place(), moves ? float(r(60) - 30) : 0.f, 0, moves, r(4) ? 0.f : 100.f});
                } else if (what < 6 && !w.marks.empty()) w.marks.erase(w.marks.begin() + r(int(w.marks.size())));
                else if (what < 8) w.scene = !w.scene;
                else if (what < 9 && !w.marks.empty()) w.marks[size_t(r(int(w.marks.size())))].id = ++id;
                const size_t before = w.jumps();
                w.step();
                if (w.jumps() == before) continue;
                ++goes;
                twice += int(std::count(w.to.begin(), w.to.end() - 1, w.to.back()));
            }
            wrong += w.wrong;
        }
        CHECK(goes > 500 && !wrong && !twice, "anything at all, for hours: never out of control, at an objective or twice to the same mark");
    }
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
