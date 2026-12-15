#include "../src/drivetrain_logic.h"
#include <iostream>
#include <cstdlib>
using namespace drive;
int checks = 0;
#define TEST(x)                                                                                                                  \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(x)) {                                                                                                              \
            std::cerr << "Failed at " << __LINE__ << ": " #x "\n";                                                               \
            std::exit(1);                                                                                                        \
        }                                                                                                                        \
    } while (0)
int main() {
    Button a, b;
    bool ma, mb;
    TEST(!a.update(false, 99, true, ma) && ma);
    TEST(!a.update(true, 100, true, ma) && ma);
    TEST(a.update(false, 399, true, ma) && ma);
    TEST(!a.update(true, 500, true, ma) && ma);
    TEST(!a.update(true, 799, true, ma) && ma);
    TEST(!a.update(true, 800, true, ma) && !ma);
    TEST(!b.update(true, 805, true, mb) && mb && !ma);
    TEST(!a.update(true, 890, true, ma) && !ma);
    TEST(b.update(false, 899, true, mb) && mb);
    TEST(!a.update(false, 901, true, ma));
    TEST(!a.update(false, 922, true, ma) && ma);
    TEST(!a.update(true, 990, false, ma) && !ma);
    TEST(!a.update(true, 1050, true, ma) && !ma);
    TEST(!a.update(false, 1080, true, ma));
    TEST(!a.update(true, 1100, true, ma) && ma);
    TEST(!a.update(false, 1400, true, ma));
    Box box;
    Options cfg;
    Input x;
    x.time = 400;
    x.speed = 140 / 3.6f;
    x.current = 5;
    x.target = 6;
    x.rpm = 4000;
    TEST(cfg.coast);
    TEST(cfg.preset == 0);
    box.start(cfg, x);
    for (int i = 0; i < 200; ++i) {
        x.time += 20;
        x.target = (i % 2) ? 6 : 4;
        auto y = box.tick(cfg, x);
        TEST(y.lo == 5 && y.hi == 5 && y.force == 0);
    }
    x.rpm = 6800;
    auto overrun = box.tick(cfg, x);
    TEST(overrun.hi == 6 && overrun.lo == 5);
    x.rpm = 1800;
    x.gas = .8f;
    x.target = 6;
    auto stock = box.tick(cfg, x);
    TEST(stock.lo == 1 && stock.hi == 6 && stock.force == 0);
    cfg.fast = true;
    TEST(box.tick(cfg, x).force == 6);
    x.current = 6;
    x.target = 6;
    x.gas = 0;
    x.brake = .5f;
    TEST(box.tick(cfg, x).lo == 1);
    TEST(box.selector == Drive);
    x.speed = 0;
    x.current = x.target = 1;
    TEST(box.tick(cfg, x).force == 0 && box.selector == Drive);
    cfg.pedals = true;
    auto r = box.tick(cfg, x);
    TEST(r.force == -1 && r.overrideGas && r.gas == -.5f && r.brake == 0);
    x.brake = 0;
    x.gas = .5f;
    TEST(box.tick(cfg, x).lo == 1 && box.selector == Drive);
    x.speed = 15;
    x.shift = -1;
    x.time += 100;
    box.tick(cfg, x);
    TEST(box.selector == Neutral);
    x.time += 100;
    box.tick(cfg, x);
    TEST(box.selector == Neutral);
    x.speed = 0;
    x.time += 100;
    x.hasR = false;
    box.tick(cfg, x);
    TEST(box.selector == Neutral);
    x.hasR = true;
    x.time += 100;
    cfg.pedals = false;
    TEST(box.tick(cfg, x).gas == -.5f && box.selector == Reverse);
    x.time += 100;
    TEST(box.tick(cfg, x).brake == 1 && box.selector == Park);
    x = {};
    cfg = {};
    cfg.mode = 0;
    cfg.manualClutch = true;
    x.time = 1000;
    box.start(cfg, x);
    x.shift = 1;
    TEST(box.tick(cfg, x).force == 1);
    x.clutch = true;
    TEST(box.tick(cfg, x).force == 2);
    x.shift = 0;
    x.clutch = false;
    x.time += 100;
    TEST(!box.tick(cfg, x).stall);
    x.time += 400;
    TEST(box.tick(cfg, x).stall);
    x.neutral = true;
    TEST(!box.tick(cfg, x).stall && box.gear == 0);
    cfg = {};
    x = {};
    x.time = 1200;
    x.gas = 1;
    x.hand = true;
    cfg.launch = true;
    cfg.launchPops = true;
    cfg.launchRpm = 4500;
    cfg.launchMs = 40;
    cfg.dip = 200;
    box.start(cfg, x);
    auto stage = box.tick(cfg, x);
    TEST(stage.stage && !stage.pulse && stage.disengage && stage.gas == 0);
    x.time += 450;
    stage = box.tick(cfg, x);
    TEST(stage.stage && stage.pulse && stage.rev == 4500);
    Rhythm rhythm;
    TEST(rhythm.shouldPop(cfg, x, 1, stage, false));
    x.time += 12;
    stage = box.tick(cfg, x);
    TEST(stage.rev == 4300 && !rhythm.shouldPop(cfg, x, 1, stage, false));
    x.time += 28;
    stage = box.tick(cfg, x);
    TEST(stage.rev == 4500 && rhythm.shouldPop(cfg, x, 1, stage, false));
    x.hand = false;
    x.time += 40;
    auto driveOff = box.tick(cfg, x);
    TEST(!driveOff.stage && !driveOff.disengage);
    cfg.up = {true, 2, 100, 0};
    cfg.down = {true, 1, 120, 1500};
    x.rpm = 3000;
    TEST(rhythm.shouldPop(cfg, x, 2, driveOff, false));
    x.time += 99;
    TEST(!rhythm.shouldPop(cfg, x, 2, driveOff, false));
    x.time++;
    TEST(rhythm.shouldPop(cfg, x, 2, driveOff, false));
    x.time += 30;
    TEST(rhythm.shouldPop(cfg, x, 1, driveOff, false));
    x.rpm = 900;
    x.time += 100;
    rhythm.shouldPop(cfg, x, 2, driveOff, false);
    TEST(!rhythm.shouldPop(cfg, x, 1, driveOff, false));
    // Separate signals still emit single, rate-limited events without an audio level.
    Rhythm limiter, neutral, engineBrake;
    cfg.limitPops = true;
    cfg.limitMs = 155;
    x.gas = 1.f;
    x.rpm = x.redline;
    TEST(limiter.shouldPop(cfg, x, 3, driveOff, false));
    x.time += 154;
    TEST(!limiter.shouldPop(cfg, x, 3, driveOff, false));
    ++x.time;
    TEST(limiter.shouldPop(cfg, x, 3, driveOff, false));
    cfg.limitPops = false;
    cfg.freePops = true;
    TEST(!neutral.shouldPop(cfg, x, 0, driveOff, false));
    x.gas = 0.f;
    x.time += 20;
    TEST(neutral.shouldPop(cfg, x, 0, driveOff, false));
    x.time += 120;
    TEST(!neutral.shouldPop(cfg, x, 0, driveOff, false));
    TEST(engineBrake.shouldPop(cfg, x, 2, driveOff, true));
    x.time += 20;
    TEST(!engineBrake.shouldPop(cfg, x, 2, driveOff, true));
    cfg.jakeSound = false;
    x.time += 500;
    TEST(!engineBrake.shouldPop(cfg, x, 2, driveOff, true));
    x.gas = 1.f; // The neutral lift-off scenario above ends at zero throttle.
    Exhaust fx;
    TEST(fx.sample(cfg, x, true) < 0);
    cfg.smoke = 1;
    cfg.density = 200;
    TEST(fx.sample(cfg, x, true) == 1.f && fx.sample(cfg, x, false) < 0);
    cfg.smoke = 2;
    x.rpm = 6000;
    x.time += 20;
    x.speed = 5;
    TEST(fx.sample(cfg, x, false) > 0);
    x.gas = 0;
    for (int i = 0; i < 60; ++i) {
        x.time += 20;
        fx.sample(cfg, x, false);
    }
    TEST(fx.level < .001f);
    x.gas = .25f;
    x.time += 200;
    TEST(fx.sample(cfg, x, false) == 0);
    x.gas = .9f;
    x.time += 20;
    TEST(fx.sample(cfg, x, false) > .1f && fx.level < .15f);
    x.time += 400;
    TEST(fx.sample(cfg, x, false) == 1.f);
    cfg.smoke = 0;
    TEST(fx.sample(cfg, x, false) < 0 && fx.level == 0);
    unsigned seed = 499;
    for (int i = 0; i < 60000; ++i) {
        auto next = [&](unsigned n) {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) % n;
        };
        x.time += 16 + next(25);
        if (i % 100 == 0) {
            cfg.mode = next(2);
            x.top = 1 + next(12);
            x.hasR = !!next(2);
            x.current = 1;
            box.start(cfg, x);
        }
        x.speed = next(4) ? next(1000) / 10.f : 0.f;
        x.rpm = 800.f + next(6300);
        x.shift = int(next(3)) - 1;
        x.hand = !next(10);
        x.gas = next(5) / 4.f;
        x.brake = !next(3) ? .5f : 0.f;
        x.neutral = !next(20);
        x.current = 1 + int(next(x.top));
        x.target = 1 + int(next(x.top));
        cfg.pedals = !!next(2);
        cfg.fast = !!next(2);
        cfg.coast = !!next(2);
        cfg.manualClutch = !!next(2);
        x.clutch = !next(6);
        auto y = box.tick(cfg, x);
        TEST(y.lo <= y.hi && y.hi <= x.top && (y.lo >= 1 || (x.hasR && y.lo == -1)));
        TEST(!y.force || (y.force >= y.lo && y.force <= y.hi));
        TEST(std::isfinite(y.rev) && y.rev >= -1 && y.rev <= x.redline);
        TEST(y.gas >= -1 && y.gas <= 1 && y.brake >= 0 && y.brake <= 1);
    }
    std::cout << checks << " checks passed, including 60000 mixed simulation steps.\n";
}
