// Auto Drive's speed on made-up routes and in traffic.
#include "../src/autodrive_rules.h"

#include <cstdio>

int main() {
    using namespace driverules;
    int failed = 0;
    auto check = [&](bool ok, const char* what, float v = 0) {
        printf("%s %s (%.1f)\n", ok ? "ok  " : "FAIL", what, v);
        failed += !ok;
    };
    const Grip fast{6.f, 3.5f};
    const Pt north{0, 1};
    const std::vector<Pt> straight{{0, 0}, {0, 100}, {0, 1000}};
    Ahead a = look(straight, {1, 10}, north, 25, fast);
    check(a.known && a.limit > 100 && std::fabs(a.left - 990) < 1 && std::fabs(a.off - 1) < 0.1f, "a straight road: no limit", a.limit);

    const std::vector<Pt> corner{{0, 0}, {0, 300}, {300, 300}};
    a = look(corner, {0, 10}, north, 25, fast);
    check(a.limit > 25, "a corner 290 m away: not yet at 90 km/h", a.limit);
    a = look(corner, {0, 200}, north, 25, fast);
    check(a.limit < 26 && a.limit > 18, "100 m before it: starting to slow down", a.limit);
    a = look(corner, {0, 280}, north, 9, fast);
    check(a.limit < 11 && a.limit > 6 && a.bendTurn > 60, "at the corner: 25 to 40 km/h", a.limit);
    a = look(corner, {4, 297}, {0.7f, 0.7f}, 8, fast);
    check(a.limit < 15, "half way round: still slow", a.limit);
    a = look(corner, {30, 300}, {1, 0}, 9, fast);
    check(a.limit > 40, "round it: free again", a.limit);
    // the whole approach, driven: at the speed it says, braking 3.5 m/s2 at most, it's down to the corner's speed in time
    {
        float v = 25, y = 0, worst = 0;
        for (int i = 0; i < 400 && y < 292; ++i) {
            const float want = look(corner, {0, y}, north, v, fast).limit;
            worst = std::max(worst, v - want);
            v = std::max(std::min(v, want), v - 3.5f * 0.25f), v = std::min(25.f, v);
            y += v * 0.25f;
        }
        check(v < 10 && worst < 2.5f, "driven up to it: slow enough at the corner", v);
    }
    // a long curve of 40 m radius: sqrt(6 * 40) = 15.5 m/s; one of 300 m radius: over 100 km/h
    auto arc = [](float r, float step) {
        std::vector<Pt> p{{0, -200}};
        for (float t = 0; t < 1.5f; t += step / r) p.push_back({r - r * std::cos(t), r * std::sin(t)});
        return p;
    };
    a = look(arc(40, 5), {0, -1}, north, 15, fast);
    check(a.limit > 13 && a.limit < 18, "a curve of 40 m", a.limit);
    a = look(arc(300, 40), {0, -1}, north, 27, fast);
    check(a.limit > 27, "a wide curve with points 40 m apart: full speed", a.limit);
    a = look({{0, 0}, {0, 60}, {3.5f, 75}, {3.5f, 300}}, {0, 0}, north, 20, fast);
    check(a.limit > 14, "a lane further right isn't a corner", a.limit);
    a = look(straight, {0, 500}, {0, -1}, 20, fast);
    check(a.limit <= 9, "pointing away from the route: slow until it has turned round", a.limit);
    a = look(straight, {400, 500}, north, 20, fast);
    check(!a.known && a.limit >= kNoLimit, "nowhere near the route: not known");
    a = look({{0, 100}, {0, 300}}, {2, 20}, north, 25, fast);
    check(a.known && a.off < 1 && a.limit > 25 && std::fabs(a.left - 280) < 2, "the first point left is 80 m ahead: on the route all the same", a.off);
    a = look({{0, 100}, {0, 300}}, {60, 60}, {1, 0}, 25, fast);
    check(a.known && a.off > 50, "driving away beside it: off the route", a.off);
    a = look({{0, 0}}, {0, 0}, north, 20, fast);
    check(!a.known, "no route");
    a = look({{0, 0}, {0, 0}, {0, 0}}, {0, 0}, {0, 0}, 20, fast);
    check(!a.known, "points on top of each other");
    a = look({{0, 0}, {0, 100}, {0, 0}}, {0, 90}, north, 10, fast);
    check(a.known && a.limit >= kSlowest && a.limit < 12, "a U-turn: slow, never below 18 km/h", a.limit);

    check(nextSpeed(25, 9, 25, 0.75f) == 9 && nextSpeed(9, 25, 25, 0.75f) == 9.75f && nextSpeed(24.8f, kNoLimit, 25, 0.75f) == 25 &&
          nextSpeed(25, kNoLimit, 20, 0.75f) == 20, "slower at once, faster step by step, never over yours");
    check(crashed(20, 12, 0.25) && !crashed(20, 17, 0.25) && !crashed(3, 0, 0.25), "a hit, not braking");
    // #686's log: km/h before and after, a check apart
    check(!crashed(148 / 3.6f, 129 / 3.6f, 0.26) && !crashed(127 / 3.6f, 105 / 3.6f, 0.25) && !crashed(91 / 3.6f, 71 / 3.6f, 0.27),
          "the driver's hardest braking is no hit");
    check(!crashed(60, 49, 0.45) && crashed(87 / 3.6f, 28 / 3.6f, 0.26), "nor in a check that came late; its real hits are");
    check(!crashed(20, 17, 0.01), "two checks close together");
    {
        const Push how{6.5f, 0.8f};
        auto one = [&](Pt at, Pt vel, float speed) { return traffic({0, 0}, north, speed, {{at, vel}}, how).limit; };
        check(one({0, 80}, {0, 14}, 25) > 25, "a slower car 80 m ahead: full speed", one({0, 80}, {0, 14}, 25));
        check(one({0, 14}, {0, 14}, 25) < 14, "too close: let the gap open", one({0, 14}, {0, 14}, 25));
        const float close = one({0, 6.5f}, {0, 57 / 3.6f}, 60 / 3.6f);
        check(close < 57 / 3.6f && close >= 57 / 3.6f - 2, "#686: 1 m behind at 60 km/h, ease back from 57 km/h", close);
        check(one({3.5f, 14}, {0, 14}, 25) >= kNoLimit, "in the next lane: past it");
        check(one({0, 30}, {}, 25) < 20 && one({0, 30}, {}, 25) > 10, "one that stands 30 m ahead: braking", one({0, 30}, {}, 25));
        check(one({0, 8}, {}, 6) < 6, "right behind it: slow", one({0, 8}, {}, 6));
        check(one({-3.5f, 40}, {0, -15}, 25) >= kNoLimit && one({0, 40}, {0, -15}, 25) < 25, "an oncoming one only counts in this lane");
        check(one({-20, 30}, {15, 0}, 20) < 20 && one({20, 30}, {15, 0}, 20) >= kNoLimit && one({0, -10}, {0, 30}, 20) >= kNoLimit,
              "one that crosses: braked for when it would be there, not when it's gone; never for one behind", one({-20, 30}, {15, 0}, 20));
        const Traffic bus = traffic({}, north, 0, {{{0, 13}, {}, 10}}, how);
        check(bus.waiting && bus.gap == 3 && bus.limit == 0, "a long vehicle: wait even with its origin 13 m away");
        check(traffic({}, north, 0, {{{0, 13}, {}, 10}}, how, true).limit > 0 &&
              traffic({}, north, 1, {{{0, 11}, {}, 10}}, how, true).limit == 0, "room to pull out, never push through it");
        check(!traffic({}, north, 0, {{{3.5f, 8}, {}}}, how).waiting && one({0, 10}, {0, 10}, 0) > 0, "next lane or moving off: free to go");
        const Traffic both = traffic({}, north, 30, {{{0, 18}, {0, 24}}, {{0, 30}, {}}}, how);
        check(both.limit < 20 && both.theirs == 0, "the tighter limit wins", both.limit);
        check(trafficReach(20, {0, 0}) == 0 && trafficReach(100, how) == 450, "no scan for Calm, bounded at speed");
    }
    for (Push how : {Push{4, 1}, Push{6.5f, 0.8f}}) {
        const float top = 200 / 3.6f;
        check(trafficReach(10, how) == 70 && trafficReach(top, how) > top * top / (2 * how.brake) + 30,
              "at 200 km/h: ask for at least a stop's worth of road", trafficReach(top, how));
        check(traffic({}, north, top, {{{0, 180}, {}}}, how).limit < top &&
              traffic({}, north, top, {{{3.5f, 180}, {}}}, how).limit == kNoLimit, "brake beyond 90 m only in our lane");
        check(traffic({}, north, top, {{{-37.5f, 180}, {15, 0}}}, how).limit == kNoLimit &&
              traffic({}, north, top, {{{-47, 180}, {15, 0}}}, how).limit < top, "a crossing beyond 2.5 s: brake only if still in the way");
        // 1/4 s checks, constant acceleration between them, no position correction on contact.
        for (int trip = 0; trip < 3; ++trip) {
            const float user = trip == 0 ? top : 25.f;
            float v = user, given = v, lead = trip == 0 ? 0.f : 14.f;
            float gap = trip == 0 ? 480.f : 75.f, closest = gap;
            for (int i = 0; i < 140; ++i) {
                const Traffic t = traffic({}, north, v, {{{0, gap + 5.5f}, {0, lead}}}, how);
                given = nextSpeed(given, t.limit, user, 1);
                const float next = std::max(given, v - how.brake * 0.25f);
                const float other = trip == 2 && i >= 48 ? std::max(0.f, lead - 6 * 0.25f) : lead;
                gap += (lead + other - v - next) * 0.125f;
                closest = std::min(closest, gap);
                v = next, lead = other;
            }
            check(closest > 1 && std::fabs(v - lead) < 0.1f && std::fabs(gap - (3 + how.seconds * lead)) < 0.2f,
                  trip == 0 ? "from 200 km/h to a stop" : trip == 1 ? "match a steady car" : "the car we follow brakes to a stop", closest);
        }
    }
    {
        Patience p;
        bool any = false;
        for (double t = 0; t < 2.4; t += 0.25) any = any || p.pushing(t, 0, true, 2.5);
        check(!any && p.pushing(2.6, 0, true, 2.5) && p.pushing(6, 5, false, 2.5) && !p.pushing(9, 10, false, 2.5), "waits 2.5 s behind a standing car, then goes round it");
        Patience q;
        for (double t = 0; t < 20; t += 0.25) any = any || q.pushing(t, 8, true, 2.5);
        check(!any, "one that's moving is followed");
    }
    {
        Away w;
        const Ahead back = look(straight, {0, 500}, {0, -1}, 5, fast), on = look(straight, {0, 500}, north, 5, fast);
        bool any = false;
        for (double t = 0; t < 7.9; t += 0.25) any = any || w.ignore(t, back, 5);
        check(!any && w.ignore(8.5, back, 5) && w.ignore(20, on, 5) && !w.ignore(24, on, 5), "driving away from the route for 8 s: not slowed for it any more");
        Away x;
        for (double t = 0; t < 30; t += 0.25) any = any || x.ignore(t, on, 5);
        check(!any, "on its way: never");
    }
    printf("%s\n", failed ? "FAILED" : "all ok");
    return failed != 0;
}
