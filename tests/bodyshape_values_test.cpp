// Body Shape's arithmetic (src/bodyshape_values.h): values, ranges, and Body Fat / Body Muscle moving every part.
#include "../src/bodyshape_values.h"

#include <cstdio>
#include <cstdlib>
#include <set>

using namespace bodyvalues;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    ok ? ++g_pass : ++g_fail;
    if (!ok) std::printf("  FAIL  %s\n", what);
}
static bool near_(float a, float b, float e = 0.03f) { return std::fabs(a - b) <= e; }

// What ui.cpp's slider does with one press.
static float press(float v, const Range& r, int dir, float step = kStep) {
    const float k = std::round((v - r.lo) / step) + float(dir);
    float n = r.lo + k * step;
    if (n >= r.hi - step * 0.01f) n = r.hi;
    if (n <= r.lo + step * 0.01f) n = r.lo;
    return n;
}
static Part part(float more, float less, bool pair, const Limits& l, float delta = 0.f) {
    const Own o{more, less, pair};
    Part p;
    p.own = value(o), p.r = range(o, l), p.delta = delta;
    return p;
}

static void run(const Limits& l) {
    // Values and ranges
    check(near_(value({0.75f, 0.f, false}), 75.f), "a part with one input shows it");
    check(near_(value({0.05f, 0.26f, true}), -21.f), "a part with two shows more minus less");
    const Range one = range({0.f, 0.f, false}, l), two = range({0.f, 0.f, true}, l);
    check(near_(one.lo, l.min * 100) && near_(one.hi, l.max * 100), "one input: the control's own limits");
    check(near_(two.lo, -l.less * 100) && near_(two.hi, l.max * 100), "two inputs: down to the less limit, up to the control's");
    for (int m = 0; m <= 100; m += 7)
        for (int s = 0; s <= 100; s += 13)
            for (bool pair : {false, true}) {
                const Own o{float(m) / 100, pair ? float(s) / 100 : 0.f, pair};
                const Range r = range(o, l);
                const float own = value(o);
                check(r.lo <= own + 0.01f && r.hi >= own - 0.01f, "the character's own value is inside the range");
                // what the game gets for each end stays inside the control's limits
                const float up = (r.hi - own) / 100, down = (r.lo - own) / 100;
                check(o.more + up <= l.max + 1e-3f, "the top stays inside the control's limit");
                check(pair ? o.less - down <= l.max + 1e-3f : o.more + down >= l.min - 1e-3f, "so does the bottom");
                // to either end and back: the own value is hit exactly
                for (int dir : {1, -1}) {
                    float v = own;
                    for (int i = 0; i < 200; ++i) v = press(v, r, dir);
                    check(near_(v, dir > 0 ? r.hi : r.lo), "the end is reached");
                    bool hit = false;
                    Part p;
                    p.own = own, p.r = r;
                    for (int i = 0; i < 200 && !hit; ++i) v = press(v, r, -dir), hit = deltaFor(p, v) == 0.f;
                    check(hit, "back from an end, the own value is one of the stops, with nothing left over");
                }
            }

    // Together: the same amount for all, the differences stay
    std::vector<Part> ps = {part(0.75f, 0, false, l), part(0.2f, 0, false, l), part(0.6f, 0, false, l), part(0.f, 0, false, l)};
    const float own = average(ps);
    check(near_(own, averageOwn(ps)), "untouched, the average is the character's own");
    Together t;
    t.moveTo(ps, own + 10);
    for (const Part& p : ps) check(near_(p.delta, 10.f), "every part moved by 10");
    check(near_(average(ps), own + 10), "and the average is what was picked");
    t.moveTo(ps, own);
    for (const Part& p : ps) check(p.delta == 0.f, "back at the character's own: exactly nothing set");

    // A part at its end waits, the rest go on, and coming back restores every difference
    ps[0].delta = 20.f, ps[1].delta = -15.f;
    const std::vector<Part> before = ps;
    const float from = average(ps);
    const Range ar = averageRange(ps);
    std::vector<float> stops;
    float v = from;
    bool waited = false, exact = true;
    for (int i = 0; i < 200 && v < ar.hi - 0.01f; ++i) {
        stops.push_back(v);
        v = press(v, ar, 1);
        t.moveTo(ps, v);
        exact = exact && near_(average(ps), v, 0.05f);
        if (near_(shown(ps[0]), ps[0].r.hi) && !near_(shown(ps[3]), ps[3].r.hi)) waited = true;
    }
    check(exact, "the slider and the average agree at every step");
    check(waited, "the highest part stood at its end while others still moved");
    for (const Part& p : ps) check(near_(shown(p), p.r.hi), "at the top every part is at its top");
    t.moveTo(ps, ar.lo);
    t.moveTo(ps, from);
    for (size_t i = 0; i < ps.size(); ++i) check(near_(ps[i].delta, before[i].delta), "up to the top, down to the bottom and back: as before");

    // One part changed on its own while another waits at its end: a new shape from there
    t.moveTo(ps, ar.hi - 10);
    ps[3].delta = 0.f;
    const std::vector<Part> changed = ps;
    const float avg = average(ps);
    t.moveTo(ps, avg - 5);
    t.moveTo(ps, avg);
    for (size_t i = 0; i < ps.size(); ++i) check(near_(ps[i].delta, changed[i].delta), "a part moved on its own is where the next move starts");

    // A picked value of 0 and empty lists are fine
    std::vector<Part> none;
    t.moveTo(none, 10);
    check(none.empty() && average(none) == 0.f && averageRange(none).hi == 0.f, "a body without such parts");
    std::vector<Part> zero = {part(0.3f, 0.f, true, l), part(0.f, 0.2f, true, l)};
    Together z;
    z.moveTo(zero, 0.f);
    check(near_(average(zero), 0.f) && near_(shown(zero[0]) - shown(zero[1]), 50.f), "0% is a value like any other");

    // Another body's part put on: exactly its inputs, inside the limits, and the difference from their own
    const Own her{0.3f, 0.1f, true}, his{0.75f, 0.f, false};
    Pasted p = paste(her, 0.8f, 0.2f, l);
    check(near_(p.more, 0.8f) && near_(p.less, 0.2f) && near_(p.delta, 40.f), "a body put on: both inputs exact");
    p = paste(her, 0.3f, 0.1f, l);
    check(p.more == her.more && p.less == her.less && p.delta == 0.f, "the same body put on changes nothing");
    p = paste(his, 0.8f, 0.2f, l);
    check(near_(p.more, 0.6f) && p.less == 0.f && near_(p.delta, -15.f), "a part without a less input takes the value");
    p = paste(her, 9.f, -9.f, l);
    check(near_(p.more, l.max) && near_(p.less, l.min), "a value out of the limits stops at them");
    p = paste(her, 0.f, 0.f, l);
    check(p.more == 0.f && p.less == 0.f && near_(p.delta, -20.f), "0 is a value to put on too");

    // A ped's own body, when the game gives it another look
    const Values theirs = {{1, 0.3f}, {2, 0.f}, {3, 0.5f}};
    const Values ours = {{1, 0.7f}};
    Values now = {{1, 0.7f}, {2, 0.f}, {3, 0.5f}};
    check(!gameChanged(now, theirs, ours) && !gameChanged({}, theirs, ours), "as it was left: not the game's doing");
    check(gameChanged(now, theirs, {}) && gameChanged({{4, 0.f}}, theirs, ours), "a value nobody here wrote is");
    now[1] = 0.4f, now[3] = 0.6f;
    check(gameChanged(now, theirs, ours), "the game's own over a changed control");
    Values o = theirs, w = ours;
    takeOver(now, o, w);
    check(o == now && w.empty() && !gameChanged(now, o, w), "the new look's body is their own now");
    now = {{1, 0.7f}, {3, 0.2f}};
    o = theirs, w = ours;
    takeOver(now, o, w);
    check(sameValue(o[1], 0.3f) && w.size() == 1 && sameValue(o[3], 0.2f) && !o.count(2) && !gameChanged(now, o, w),
          "a control that still holds what was set keeps the own value known for it, one that's gone is forgotten");

    // A reload: what is on the body and isn't its own was put there before it
    now = {{1, 0.7f}, {2, 0.f}, {3, 0.50005f}, {9, 1.f}};
    w = leftOn(now, theirs);
    check(w.size() == 1 && sameValue(w[1], 0.7f), "after a reload only what differs from its own is ours, never a control nothing is known of");

    // A body the game is still building
    {
        Settle s;
        std::set<uint32_t> moving;
        check(!s.still({{1, 0.1f}}, 10.0, 0, moving) && !s.still({{1, 0.2f}}, 10.4, 0, moving), "not at first sight, nor while it changes");
        check(!s.still({{1, 0.2f}}, 10.8, 0, moving) && s.still({{1, 0.2f}}, 10.95, 0, moving) && moving.empty(), "still for half a second: read");
        check(!s.still({{1, 0.2f}}, 11.0, 12.0, moving) && s.still({{1, 0.2f}}, 12.0, 12.0, moving), "never before the time it was told to wait for");
        s.reset();
        for (int i = 0; i < 50; ++i) check(!s.still({{1, float(i)}, {2, 0.3f}}, 20.0 + i * 0.1, 0, moving), "a control that never rests keeps it waiting");
        check(moving.count(1) && !moving.count(2), "and is found out, that one only");
        moving.clear();
        s.reset();  // another ped, right after
        check(!s.still({{1, 0.5f}, {2, 0.3f}}, 25.1, 0, moving) && !s.still({{1, 0.6f}, {2, 0.4f}}, 25.2, 0, moving) && moving.empty(),
              "another ped starts afresh: nothing of the one before counts against it");
    }

    // Random bodies
    std::srand(7);
    for (int n = 0; n < 2000; ++n) {
        std::vector<Part> r;
        for (int i = 0; i < 12; ++i)
            r.push_back(part(float(std::rand() % 100) / 100, float(std::rand() % 40) / 100, i % 3 != 0, l, float(std::rand() % 60 - 30)));
        for (Part& p : r) p.delta = deltaFor(p, shown(p));
        const std::vector<Part> was = r;
        const Range a = averageRange(r);
        const float start = average(r);
        Together x;
        for (int i = 0; i < 6; ++i) {
            const float to = a.lo + (a.hi - a.lo) * float(std::rand() % 1001) / 1000;
            x.moveTo(r, to);
            check(near_(average(r), to, 0.05f), "random: the average is what was picked");
        }
        x.moveTo(r, start);
        bool back = true;
        for (size_t i = 0; i < r.size(); ++i) back = back && near_(r[i].delta, was[i].delta, 0.06f);
        check(back, "random: back where it started");
    }
}

// What a reset still has to put back: an entry goes only once the character's own value is on the body.
void debts() {
    Debt d;
    d.ownKnown = d.onBody = true;
    check(hasToWrite(d) && !paid(d), "the changed value is still on the body: written, and kept until that worked");
    d.isOwn = true;
    check(!hasToWrite(d) && paid(d), "their own value is on it: done");
    d = Debt{};
    d.ownKnown = true;
    check(!hasToWrite(d) && !paid(d), "the body doesn't have the control yet: waits");
    d.setAgain = true;
    check(!hasToWrite(d) && paid(d), "its slider was moved since: that holds it now");
    d = Debt{};
    d.onBody = true;
    check(!hasToWrite(d) && paid(d), "their own value isn't known: nothing to put back");
}

void changes() {
    check(!ownChanged(0.3f, 0.3f, 0.3f), "as it was: their own stays");
    check(!ownChanged(0.3f, 0.3f, 0.303f), "a hair off isn't another body");
    check(!ownChanged(0.3f, 0.3f, 0.6f), "just changed: looked at once more");
    check(ownChanged(0.3f, 0.6f, 0.6f), "changed and holding still: another body");
    check(ownChanged(0.3f, 0.f, 0.f), "0% is a value like any other");
}

int main() {
    debts();
    changes();
    run({-0.5f, 1.5f, 1.f});  // Kerosene's limits
    run({-0.5f, 3.5f, 1.f});  // wider ones: nothing here counts on 150%
    std::printf("bodyshape values: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
