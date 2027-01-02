// Regression: car OFF / other station must not move the programme.
// Uses local test fixtures containing only constant sample levels.
#include "kero_air.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <algorithm>
#include <filesystem>
#include <vector>
#include <array>
#include <cmath>
using namespace std::chrono_literals;
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    std::wstring dir = std::wstring(argv[1]) + L"\\";
    auto a = dir + L"a.wav", b = dir + L"b.wav", c = dir + L"c.wav";
    int checked = 0, failed = 0;
    auto check = [&](bool ok, const char* msg) {
        ++checked;
        if (!ok) {
            std::cout << "FAIL " << msg << "\n";
            ++failed;
        }
    };
    auto wait = [](auto pred, int millis = 500) {
        for (int i = 0; i < millis; i += 5) {
            if (pred()) return true;
            std::this_thread::sleep_for(5ms);
        }
        return false;
    };
    using namespace kair;
    std::array<int16_t, 960> out{};
    auto read = [&](unsigned stream = 1) {
        out.fill(42);
        kr_fill_pcm(stream, out.data(), out.size());
        return out[220];
    };
    fast(false); // economy mode is the original dormant-decoder contract
    program({a, b, c}, false);
    check(wait([&] { return inspect().path == a; }), "clock starts with KERO enabled");
    auto start = inspect();
    check(!start.audible && start.opens == 0 && start.decoded == 0, "no hidden playback before tuning in");
    check(read() == 0, "no sound off station");
    listen(true, 0.5f);
    check(wait([&] { return read() > 500; }), "first native playback");
    const auto first = inspect();
    listen(false, 0.5f);
    check(read() == 0, "mute is immediate");
    check(wait([&] { return !inspect().decoding; }), "decoder closed on departure");
    auto quiet = inspect();
    std::this_thread::sleep_for(450ms);
    check(inspect().decoded == quiet.decoded, "no PCM work while silent");
    check(inspect().path == a && inspect().serial == first.serial, "same programme slot before return");
    listen(true, 1.0f);
    check(wait([&] { return read(2) >= 1220; }), "resumes later in same file");
    auto back = inspect();
    check(back.path == a && back.serial == first.serial && back.position >= first.position + 0.4,
          "same live slot and advancing position");
    program({a, b, c}, true);
    std::this_thread::sleep_for(30ms);
    check(inspect().path == a && inspect().serial == first.serial, "shuffle on preserves current");
    program({a, b, c}, false);
    listen(false, 1.0f);
    check(wait([&] { return !inspect().decoding; }), "second close");
    quiet = inspect();
    check(wait([&] { return inspect().path == b; }, 3000), "air changes track with nobody listening");
    auto middle = inspect();
    check(middle.opens == quiet.opens && middle.decoded == quiet.decoded, "zero opens or decoded frames across silent boundary");
    check(wait([&] { return inspect().path == c; }, 2200), "second autonomous track boundary");
    check(inspect().opens == quiet.opens && inspect().decoded == quiet.decoded, "no decoding even after two boundaries");
    listen(true, 0);
    std::this_thread::sleep_for(100ms);
    check(inspect().decoded == quiet.decoded && read() == 0, "zero volume is also dormant");
    listen(true, 1.0f);
    check(wait([&] { return read(3) >= 6700; }), "returns into already running third slot");
    auto last = inspect();
    for (int i = 0; i < 80; i++) {
        listen(false, 1.0f);
        check(read() == 0, "rapid off silent");
        listen(true, 1.0f);
    }
    check(wait([&] { return read(4) >= 6700; }), "recovers after 80 rapid returns");
    check(inspect().serial == last.serial, "rapid returns never skip");
    program({a, c}, false);
    std::this_thread::sleep_for(70ms);
    check(inspect().path == c && inspect().serial == last.serial, "reread preserves current");
    program({a}, false);
    check(wait([&] { return inspect().path == a; }), "removing current song switches cleanly");
    stop();
    check(read() == 0 && inspect().path.empty(), "explicit station disable mutes it immediately");
    check(wait([&] { return !inspect().decoding; }), "disabled station eventually releases its decoder");
    program({b, a}, false);
    check(wait([&] { return inspect().path == b; }), "restart uses supplied playlist order");
    stop();
    stop();
    shutdown();
    check(wait([] { return shutdownComplete(); }), "terminal worker exits before the test process");
    std::cout << checked << " checks, " << failed << " failed\n";
    return failed ? 1 : 0;
}
