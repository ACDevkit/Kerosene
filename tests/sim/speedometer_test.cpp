// The simulator's Speedometer run (KEROSENE_SIM_SPEEDO=1): the digital panel by default, the analog dial as a HUD widget
// (speedometer_dial.cpp): where it goes, when it's drawn again and how little of it changes, clean recording mode, the
// vehicle left and changed, settings.ini from before and after, and the digital panel where the dial can't be drawn.
#include "kerosene.h"
#include "workshop_harness.h"

#include <cmath>
#include <cstdio>
#include <cstring>

std::map<std::string, FARPROC>& simVhExports();
FILE* simDrawFile();
void simCarSpeed(float mps);
std::vector<std::string> simDraws();  // one frame's drawRect / drawText / drawImage lines

namespace {
std::vector<std::string> g_ops;  // this frame's shapes
void vhPoly(const float* xy, int n, uint32_t c) {
    std::string s = util::fmt("P %08x %d", c, n);
    for (int i = 0; i < 2 * n; ++i) s += util::fmt(" %.5f", xy[i]);
    g_ops.push_back(s);
}
void vhLine(float a, float b, float c, float d, float w, uint32_t col) { g_ops.push_back(util::fmt("L %08x %.5f %.5f %.5f %.5f %.5f", col, a, b, c, d, w)); }
}  // namespace

void speedometerTest(WsHarness& h) {
#define CHK(cond, ...) h.check(cond, util::fmt(__VA_ARGS__))
    printf("== Speedometer: the digital panel and the analog dial\n");
    struct Frame { std::vector<std::string> ops, draws; };
    const auto one = [&] { Frame f; g_ops.clear(); f.draws = simDraws(); f.ops = g_ops; return f; };
    const auto dial = [](const Frame& f) { for (const auto& s : f.draws) if (s.find("speedometer/dial") != std::string::npos) return s; return std::string(); };
    const auto digital = [](const Frame& f) { for (const auto& s : f.draws) if (s.size() > 4 && s.compare(s.size() - 4, 4, " MPH") == 0) return true; return false; };
    const auto pages = [&] { h.tap(VK_F7); h.frames(5); h.open("Vehicle"); h.open("Speedometer"); };
    const auto ini = [] { util::Ini i; i.load(util::dataDir() + L"settings.ini"); return i; };
    const auto pick = [&](const char* row, int key) { h.select(row, 60); h.tap(key); h.frames(3); };

    h.attach();
    h.vehicle(true); simCarSpeed(30); h.frames(120);
    pages();
    pick("Show Speedometer", VK_RETURN);
    Frame f = one();
    CHK(digital(f) && dial(f).empty(), "on: the digital panel, as before (the default)");
    pick("Speedometer Style", VK_RIGHT);
    h.frames(10); f = one();
    CHK(digital(f) && dial(f).empty(), "Analog Dial on a ViceHook without shapes: the digital panel stands in");
    simVhExports()["drawPoly"] = reinterpret_cast<FARPROC>(&vhPoly);
    simVhExports()["drawLine"] = reinterpret_cast<FARPROC>(&vhLine);
    h.frames(400); f = one();
    CHK(!digital(f) && !dial(f).empty() && f.ops.size() > 8, "with one that draws them: the dial (%d shapes)", int(f.ops.size()));
    float x = 0, y = 0, w = 0, ht = 0;
    const auto box = [&](const Frame& fr) { const std::string s = dial(fr); const size_t p = s.find(".png "); return p != std::string::npos && sscanf(s.c_str() + p + 5, "%f %f %f %f", &x, &y, &w, &ht) == 4; };
    const bool placed = box(f);
    CHK(placed && std::fabs(x + w - (1.f - 31.f / 1920.f)) < 0.002f && std::fabs(y + ht - (1.f - 65.f / 1080.f)) < 0.002f, "bottom right (%.3f %.3f %.3f %.3f)", x, y, w, ht);
    CHK(std::fabs(w * 1920.f / (ht * 1080.f) - 256.f / 250.f) < 0.01f, "round on this window");
    const float w100 = w;
    pick("Position", VK_RIGHT); h.frames(5); box(one());
    CHK(std::fabs(x + w * 0.5f - 0.5f) < 0.002f, "Position: Bottom Centre moves it (%.3f)", x + w * 0.5f);
    pick("Speedometer Size", VK_RIGHT); h.frames(5); box(one());
    CHK(std::fabs(w / w100 - 1.05f) < 0.01f, "Speedometer Size 105%% (%.3f)", w / w100);
    for (int i = 0; i < 12; ++i) pick("Speedometer Size", VK_RIGHT);
    h.frames(5); box(one());
    CHK(std::fabs(w / w100 - 1.30f) < 0.01f, "at most 130%% (%.3f)", w / w100);
    h.tap(VK_F7); h.frames(120);

    // A steady speed: the same drawing, frame after frame, so ViceHook has nothing to paint.
    h.frames(120);
    Frame a = one(); h.frames(30); Frame b = one();
    CHK(a.ops == b.ops && a.draws == b.draws, "a steady speed: nothing changes, nothing is painted again");
    // Speeding up: few shapes change from frame to frame, and they stay within a small box.
    int moved = 0, most = 0; double area = 0; float back = 0, last = -1;
    Frame prev = b;
    for (int i = 0; i < 240; ++i) {
        simCarSpeed(30.f + i * 0.1f);
        Frame n = one();
        if (n.ops != prev.ops) {
            ++moved;
            int diff = 0; float x0 = 1, y0 = 1, x1 = 0, y1 = 0;
            const auto grow = [&](const std::string& s) {
                const char* p = s.c_str() + 11; int skip = s[0] == 'P' ? 1 : 0; std::vector<float> v; char* e = nullptr;
                for (float q = strtof(p, &e); e != p; q = strtof(p, &e)) { p = e; if (skip) { skip = 0; continue; } v.push_back(q); }
                const size_t m = s[0] == 'L' ? 4 : v.size();
                for (size_t k = 0; k + 1 < m; k += 2) x0 = std::min(x0, v[k]), x1 = std::max(x1, v[k]), y0 = std::min(y0, v[k + 1]), y1 = std::max(y1, v[k + 1]);
            };
            if (n.ops.size() == prev.ops.size())
                for (size_t k = 0; k < n.ops.size(); ++k) if (n.ops[k] != prev.ops[k]) { ++diff; grow(n.ops[k]); grow(prev.ops[k]); }
            most = std::max(most, diff);
            if (diff) area = std::max(area, double(x1 - x0) * (y1 - y0) / (w * ht));
        }
        prev = n;
    }
    CHK(moved > 100 && moved <= 150 && most <= 10, "speeding up: the needle moves on (%d of 240 frames), at most %d shapes differ", moved, most);
    CHK(area < 0.20, "and they are within %.0f%% of the dial", area * 100);
    // It never swings past the speed it goes to.
    simCarSpeed(10); h.frames(1);
    for (int i = 0; i < 120; ++i) {
        Frame n = one(); float ax = 0, ay = 0;
        for (const auto& s : n.ops) if (s[0] == 'L') sscanf(s.c_str(), "L %*x %*f %*f %f %f", &ax, &ay);
        const float ang = std::atan2((ax - (x + w * .5f)) * 1920.f, -(ay - (y + ht * 124.f / 250.f)) * 1080.f);
        if (last > -1 && i > 2) back = std::max(back, ang - last);
        last = ang;
    }
    CHK(back < 0.002f, "slowing down: it only goes down, no overshoot (%.4f)", back);

    ui::settings.cleanMode = true; h.frames(3); f = one();
    CHK(dial(f).empty() && f.ops.empty(), "Clean Recording Mode hides it");
    ui::settings.cleanMode = false; h.frames(3);
    CHK(!dial(one()).empty(), "and it's back after");
    h.vehicle(false); h.frames(30);
    CHK(dial(one()).empty() && g_ops.empty(), "out of the vehicle: gone");
    h.vehicle(true); simCarSpeed(5); h.frames(60);
    CHK(!dial(one()).empty(), "in another one: back");
    h.frames(90);
    CHK(ini().get("speedo_style") == "analog" && ini().geti("speedo_pos", -1) == 1 && ini().geti("speedo_scale", 0) == 130, "saved: analog, bottom centre, 130%%");

    // settings.ini from before the dial: its choices stay and it's the digital panel.
    { util::Ini i; i.seti("speedo_on", 1); i.set("speedo_units", "km/h"); i.seti("speedo_pos", 2); i.save(util::dataDir() + L"settings.ini", nullptr); }
    speedometer::load(); h.frames(5); f = one();
    bool kmh = false; for (const auto& s : f.draws) kmh = kmh || s.find("KM/H") != std::string::npos;
    CHK(kmh && dial(f).empty(), "settings.ini from before the dial: km/h, the digital panel");
#undef CHK
}
