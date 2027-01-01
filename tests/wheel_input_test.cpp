// Native-wheel controller replay and inventory decisions, with no game or controller.
#include "../src/wheel_input.h"
#include <cstdio>
#include <initializer_list>

int main() {
    using namespace wheel;
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("FAIL %s\n", what);
        failed += !ok;
    };
    for (int i = 0; i < 8; ++i) {
        const double a = i * .7853981633974483;
        check(sector(int(30000 * std::sin(a)), int(30000 * std::cos(a)), -1) == i, "clockwise from 12");
        check(sector(700, -2000, i) == i, "return to centre");
    }
    Gesture g;
    auto frame = [&](double t, int buttons, int x = 0, int y = 28000, bool action = true) {
        return g.poll(t, true, buttons, x, y, action);
    };
    frame(0, kOpen);
    check(!frame(.25, kOpen).visible && !frame(.26, 0).release, "enabled during a hold");
    frame(.3, kOpen);
    check(!frame(.34, 0).release, "short tap");
    frame(.4, kOpen);
    check(!frame(.5, kOpen).visible && frame(.6, kOpen).visible, "normal hold");
    check(frame(.61, kOpen | kRight).step == 1, "first press");
    check(!frame(.81, kOpen | kRight).step && frame(1.02, kOpen | kRight).step == 1, "hold repeat");
    const auto moved = frame(1.12, kOpen | kRight, -29000, 0);
    check(moved.slot == 6 && !moved.step && !frame(1.33, kOpen | kRight, 0, 0).step, "change slot disarms held button");
    frame(1.36, kOpen, 0, 0);
    check(frame(1.37, kOpen | kLeft, 0, 0).step == -1, "reverse");
    check(frame(1.39, kOpen | kDown, 0, 0).add && !frame(1.40, kOpen | kDown, 0, 0).add, "down is not repeated");
    check(frame(1.42, 0, 0, 0).release && !frame(1.43, 0).release, "one release");
    for (int mask : {kBack, 0x200, 0x10, 0x20, kLeft | kRight}) {
        g = {};
        frame(0, 0);
        frame(.1, kOpen);
        frame(.4, kOpen | kLeft);
        check(!frame(.43, kOpen | mask).visible && !frame(.46, 0).release, "cancel, item tab, pause, map");
    }
    g = {};
    frame(0, 0);
    frame(.1, kOpen);
    frame(.4, kOpen | kLeft);
    check(!frame(.45, 0, 32000, 0).release, "different sector on the same frame as release");
    frame(.5, kOpen);
    check(!frame(.81, kOpen, 0, 0, false).visible && frame(1.13, kOpen, 29000, 0, false).visible, "hold without action");
    check(!g.poll(1.14, false, 0, 0, 0, false).release && !frame(1.17, 0).release, "disconnect");
    frame(1.2, kOpen);
    frame(1.5, kOpen | kRight);
    check(!frame(2.9, 0).release, "pause gap");

    for (int count = 0; count <= 3; ++count) {
        check(room(count, 2, true, false, true) == (count < 2 ? Room::Free : Room::Stop), "explicit add never swaps");
        check(room(count, 2, false, false, false) == (count < 2 ? Room::Free : Room::Stop), "no identified target");
    }
    check(room(1, 2, false, true, true) == Room::Free, "give into an empty slot");
    check(room(1, 2, false, false, true) == Room::Swap && room(2, 2, false, true, true) == Room::Swap, "swap");
    check(room(1, 1, false, false, false) == Room::Stop && room(1, 1, false, false, true) == Room::Swap, "permanent melee");
    check(room(0, 0, false, true, false) == Room::Stop, "no capacity");

    Draw d{55, 11};
    check(d.poll(0, 11, 1, false) == Draw::Step::Request && d.poll(.1, 11, 1, false) == Draw::Step::Wait, "draw throttled");
    d.poll(.25, 1, 1, false);
    d.poll(.5, 1, 1, false);
    check(d.poll(1, 1, 1, false) == Draw::Step::Wait && d.poll(1.55, 1, 1, false) == Draw::Step::Request, "mission delay");
    check(d.poll(1.6, 55, 1, false) != Draw::Step::Done && d.poll(1.6, 55, 1, true) == Draw::Step::Done, "verify identity");
    check(d.poll(2.6, 22, 1, false) == Draw::Step::Cancel, "manual weapon change");
    std::printf("wheel input and locker decisions: %d failures\n", failed);
    return failed != 0;
}
