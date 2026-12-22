// Body Shape's held controls (src/body_hold.h, #415). No game, no Windows.
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\body_hold_test.cpp /Fe:build\body_hold_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror tests/body_hold_test.cpp -o build/body_hold_test
#include "../src/body_hold.h"

#include <cstdio>

namespace {
int g_pass = 0, g_fail = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    ++(ok ? g_pass : g_fail);
}
using bodyhold::Do;

// One control on a game running at fps: driven(t) says when the game writes its own value over ours.
struct Game {
    bodyhold::Holds holds;
    double t = 100.0;
    bool ours = false;     // the control has our value
    int writes = 0, left = 0;
    template <class F> void run(double secs, double fps, F driven) {
        const double end = t + secs;
        for (; t < end; t += 1.0 / fps) {
            if (driven(t)) ours = false;
            if (ours) continue;
            const Do d = holds.off(7, t);
            if (d == Do::Write) ours = true, ++writes;
            if (d == Do::LeftNow) ++left;
        }
    }
};
const auto never = [](double) { return false; };
const auto always = [](double) { return true; };
}  // namespace

int main() {
    {
        Game g;
        g.run(10, 60, never);
        check(g.ours && g.writes == 1 && g.left == 0, "a control the game leaves alone is set once and stays");
    }
    for (double fps : {20.0, 60.0, 144.0}) {
        Game g;
        g.run(20, fps, always);  // a save loading
        const bool gaveUp = g.left > 0 && !g.ours;
        g.run(bodyhold::kMostWait, fps, never);
        char what[120];
        std::snprintf(what, sizeof what, "the game writes its own body for 20 s (a load): ours comes back by itself (%.0f fps)", fps);
        check(gaveUp && g.ours, what);
    }
    {
        Game g;
        g.run(2, 60, always);
        g.run(6, 60, never);
        check(g.ours, "after a short load it's back within seconds");
        g.run(bodyhold::kForgiven + 1, 60, never);
        const int before = g.writes;
        g.run(2, 60, always);
        check(g.writes - before == bodyhold::kFights, "held for a minute since: the next load starts from the beginning");
    }
    {
        Game g;
        g.run(1200, 60, always);  // an animation drives it
        check(!g.ours && g.left == bodyhold::kTries + 1, "a control an animation drives is given up for good after the last try");
        check(g.writes == bodyhold::kFights + bodyhold::kTries * bodyhold::kTrialFights, "and a try is only a few frames of it");
        const int before = g.writes;
        g.run(600, 60, always);
        check(g.writes == before, "nothing is written after that");
        g.holds.clear();
        g.run(1, 60, never);
        check(g.ours, "a slider moved: it's tried from the start");
    }
    {
        Game g;
        g.run(60, 60, [](double t) { return int(t * 60.0) % 120 == 0; });
        check(g.left == 0, "a value the game resets every two seconds is simply put back");
    }
    {
        bodyhold::Holds h;
        for (int i = 0; i < 60; ++i) h.off(1, 100.0 + i / 60.0);
        check(h.off(1, 101.1) == Do::Leave && h.off(2, 101.1) == Do::Write && h.times(1) == 1 && h.times(2) == 0,
              "one control left to the game doesn't take another with it");
    }
    {   // Again: a load (faded out until 15 s), then a change of clothes at 60 s
        bodyhold::Again a;
        int early = 0, afterLoad = 0, quiet = 0, afterClothes = 0;
        double first = 0;
        for (double t = 0; t < 100; t += 1.0 / 60) {
            if (!a.look(t) || !a.due(t, t < 15, t < 12 ? 1u : t < 60 ? 2u : 3u)) continue;
            if (t < 15) ++early;
            else if (t < 30) { if (!afterLoad++) first = t; }
            else if (t < 60) ++quiet;
            else ++afterClothes;
        }
        check(!early && afterLoad == bodyhold::kAgains && first < 17, "after a load: written again three times, from a second after it");
        check(!quiet, "nothing changes: nothing is written again");
        check(afterClothes == bodyhold::kAgains, "new clothes or another body: written again");
    }
    {
        bodyhold::Again a;
        int n = 0;
        for (double t = 0; t < 60; t += 1.0 / 60) n += a.look(t) && a.due(t, false, uint64_t(t / 0.5));
        check(n == 0, "a body that keeps changing is waited for");
        const float hi = bodyhold::nudged(1.5f), lo = bodyhold::nudged(-1.f), zero = bodyhold::nudged(0.f);
        check(hi < 1.5f && hi > 1.4f && lo > -1.f && lo < -0.9f && zero != 0.f, "the nudge is small and never past a limit");
    }
    std::printf("body_hold_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
