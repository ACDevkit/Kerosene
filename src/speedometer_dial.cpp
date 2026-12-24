// Kerosene - the Speedometer's analog dial (Speedometer Style: Analog Dial), a widget of hud.cpp like the ones addons
// make: the player can also move, size and fade it in Settings > HUD Widgets, and clean recording mode, OBS capture
// hiding and the window's size and place are taken care of there and in ViceHook's overlay.
//
// What it costs. The face with its scale and numbers is one picture (data\speedometer, made by tools\make_speedometer.cs,
// decoded once by ViceHook); only the lit arc, the needle and the digits are drawn. ViceHook paints again only the part
// of the picture that changed, so the drawing is laid out to keep that part small:
//   - the arc is cut at fixed marks: the pieces the needle has passed stay as they are, only the one it's in changes;
//   - the needle is a short pointer at the rim, drawn last, so its step repaints a small box and not the whole dial;
//   - it's drawn again only when the needle has moved about a quarter of a pixel or a number changed (10 times a
//     second at most, speedometer.cpp): 30 times a second, up to 60 while the needle would jump more than about a
//     pixel. At a steady speed nothing is drawn or painted. Most of a repaint's cost is the same however small it is,
//     so fewer of them is what saves the most.
// No thread, no window and no picture decoding of its own.
#include "kerosene.h"
#include "speedometer_dial.h"

namespace speedometer::dial {
namespace {
constexpr float kBoxW = 256.f, kBoxH = 250.f;  // the pictures' own coordinates (tools\make_speedometer.cs)
constexpr float kCx = 128.f, kCy = 124.f;
constexpr float kMark = 3.25f;                 // degrees between two marks; 80 of them from 7:40 to 4:20
constexpr float kStart = 230.f;                // the first mark, degrees clockwise from 12
constexpr float kUnit = 0.9288f;               // widget units (1/1080 of the window's height) per picture unit
constexpr float kStep = 0.04f;                 // marks: the needle's smallest move, 0.13 degrees
constexpr float kFast = 0.2f;                  // marks: a step this long (about a pixel) is drawn sooner
constexpr double kFrame = 1.0 / 30.0, kFastFrame = 1.0 / 60.0;

int g_owner;                    // its address is the owner of the widget and the pictures
hud::Handle g_widget = 0;
bool g_failed = false, g_shown = false;
uint32_t g_face[3], g_digit[10], g_dot, g_max, g_unit[2][3];

Frame g_now, g_drawn;           // what to show; what the last drawing shows
int g_place = -1, g_size = -1;  // where the widget was last put
float g_needle = 0, g_needleDrawn = -1;
double g_last = -1, g_lastDraw = -1;

// Where the arc is cut: at the big marks, and where its colour changes.
constexpr float kCuts[] = {0, 10, 20, 30, 40, 50, 60, 64, 72, 80};

float deg(float mark) { return kStart + mark * kMark; }

void picture(uint32_t tex, float x, float y, float w, float h) {
    hud::image(tex, x * kUnit, y * kUnit, w * kUnit, h * kUnit, 1.f, 0);
}
// Part of a ring whose line runs `r` from the middle, `width` thick.
void ring(float r, float width, float from, float to, uint32_t color) {
    hud::arc(kCx * kUnit, kCy * kUnit, (r + width * 0.5f) * kUnit, width * kUnit, from, to, color);
}

float advance(char c) { return c == '.' ? 13.f : c == '1' ? 26.f : 35.f; }
float width(const std::string& s) {
    float w = 0;
    for (char c : s) w += advance(c);
    return w;
}
void number(const std::string& s, float cx, float cy, float scale) {
    float left = cx - width(s) * scale * 0.5f;
    for (char c : s) {
        const float step = advance(c) * scale, w = (c == '.' ? 12.f : 42.f) * scale;
        if (c == '.' || (c >= '0' && c <= '9'))
            picture(c == '.' ? g_dot : g_digit[c - '0'], left + (step - w) * 0.5f, cy - 28.f * scale, w, 56.f * scale);
        left += step;
    }
}

void arcTo(float level) {
    for (size_t i = 0; i + 1 < std::size(kCuts); ++i) {
        const float a = kCuts[i], b = std::min(kCuts[i + 1], level);
        if (b <= a) break;
        const uint32_t color = a < 60 ? 0x40F4DE00u : a < 64 ? 0xFFBE6700u : 0xFF553B00u;
        const float from = deg(a), to = deg(b);
        ring(111, 12, from, to, color | 0x24);
        ring(111, 7, from, to, color | 0x50);
        ring(111, 4.5f, from, to, color | 0xFF);
        ring(112.8f, 1, from, to, 0xFFFFFF8Cu);
    }
}

void needleAt(float level) {
    const float a = deg(level) * 3.14159265f / 180.f, s = std::sin(a), c = std::cos(a);
    const auto X = [&](float r, float side) { return (kCx + r * s + side * c) * kUnit; };
    const auto Y = [&](float r, float side) { return (kCy - r * c + side * s) * kUnit; };
    const auto line = [&](float from, float w, uint32_t color) {
        hud::line(X(from, 0), Y(from, 0), X(118, 0), Y(118, 0), w * kUnit, color);
    };
    line(88, 10, 0xFF3A1835u);
    line(86, 6, 0xFF452A64u);
    const float tip[] = {X(118.92f, -4.46f), Y(118.92f, -4.46f), X(118.92f, 4.46f), Y(118.92f, 4.46f), X(83, 0), Y(83, 0)};
    hud::poly(tip, 3, 0xFF4C35FFu);
    line(88, 1.75f, 0xFFFAF1FFu);
    ring(119, 2, deg(level) - 2.15f, deg(level) + 2.15f, 0xFFF8E8FFu);
}

bool draw(const KeroHudFrameV1&) {
    const Frame& f = g_now;
    picture(g_face[f.units], 0, 0, kBoxW, kBoxH);
    arcTo(g_needleDrawn);
    if (!f.speed.empty()) number(f.speed, 128, 115, std::min(1.f, 117.f / width(f.speed)));
    picture(g_unit[f.turkish][f.units], 95, 146, 66, 18);
    if (!f.best.empty()) {
        constexpr float scale = 0.295f;
        picture(g_max, 128 - (41 + scale * width(f.best)) * 0.5f, 182, 38, 14);
        number(f.best, 148.5f, 189, scale);
    }
    needleAt(g_needleDrawn);
    return true;
}

// Position's three places, as anchor and offset (the digital panel's corners).
void spot(int place, int* anchor, float* x, float* y) {
    *anchor = place == 1 ? KEROSENE_ANCHOR_BOTTOM : place == 2 ? KEROSENE_ANCHOR_TOP_RIGHT : KEROSENE_ANCHOR_BOTTOM_RIGHT;
    *x = place == 1 ? 0.f : -31.f;
    *y = place == 2 ? 45.f : place == 1 ? -48.f : -65.f;
}

bool make(const Frame& f) {
    if (g_widget || g_failed) return g_widget != 0;
    const std::wstring dir = util::dataDir() + L"speedometer\\";
    bool ok = true;
    const auto load = [&](const char* name) {
        const uint32_t t = hud::textureLoad(&g_owner, dir + util::toWide(name) + L".png");
        ok = ok && t;
        return t;
    };
    g_face[0] = load("dial25"), g_face[1] = load("dial40"), g_face[2] = load("dial10");
    for (int i = 0; i < 10; ++i) g_digit[i] = load(util::fmt("d%d", i).c_str());
    g_dot = load("dot"), g_max = load("max");
    const char* const units[2][3] = {{"MPH", "KMH", "MPS"}, {"MILSA", "KMSA", "MSN"}};
    for (int t = 0; t < 2; ++t)
        for (int u = 0; u < 3; ++u) g_unit[t][u] = load(units[t][u]);
    if (ok) {
        hud::Desc d;
        d.id = "speedometer", d.name = i18n::tr("Speedometer");
        d.desc = i18n::tr("The analog dial of Vehicle > Speedometer. Position and Speedometer Size there put it back to its usual place and size.");
        d.w = kBoxW * kUnit, d.h = kBoxH * kUnit;
        spot(f.place, &d.anchor, &d.x, &d.y);
        d.scale = float(f.size) / 100.f;
        d.flags = KEROSENE_HUD_ON_DEMAND;
        g_widget = hud::create(&g_owner, "kerosene", "Kerosene", d, draw);
        g_place = f.place, g_size = f.size;
    }
    if (!g_widget) {
        g_failed = true;
        hud::removeAll(&g_owner);
        util::log("speedometer: the dial's pictures aren't all in Kerosene\\speedometer: the digital panel is shown instead");
    }
    return g_widget != 0;
}
}  // namespace

bool failed() { return g_failed || !hud::shapes(); }

void hide() {
    if (!g_shown) return;
    g_shown = false;
    g_last = -1;
    hud::setVisible(&g_owner, g_widget, false);
}

void show(const Frame& f, double now) {
    if (failed() || !make(f)) return;
    if (f.place != g_place || f.size != g_size) {  // picked in the menu since
        int anchor;
        float x, y;
        spot(f.place, &anchor, &x, &y);
        hud::place(&g_owner, g_widget, anchor, x, y, float(f.size) / 100.f);
        g_place = f.place, g_size = f.size;
    }
    // The needle follows the measured speed (30 a second) smoothly at any frame rate: a first order response over the
    // time that really passed. It never swings past, however late a frame comes.
    const double dt = g_last < 0 ? -1 : now - g_last;
    g_last = now;
    if (dt < 0 || dt > 0.25 || f.session != g_now.session) g_needle = f.level;
    else g_needle += (f.level - g_needle) * (1.f - std::exp(-float(dt) / 0.05f));
    if (std::fabs(f.level - g_needle) < kStep * 0.5f) g_needle = f.level;
    g_now = f;
    const float at = std::round(g_needle / kStep) * kStep;
    const bool other = f.speed != g_drawn.speed || f.best != g_drawn.best || f.units != g_drawn.units || f.turkish != g_drawn.turkish;
    const double every = std::fabs(at - g_needleDrawn) >= kFast ? kFastFrame : kFrame;
    const bool due = now < g_lastDraw || now - g_lastDraw >= every - 0.002;
    if (!g_shown || (due && (other || at != g_needleDrawn))) {
        g_needleDrawn = at;
        g_drawn = f;
        g_lastDraw = now;
        hud::redraw(&g_owner, g_widget);
    }
    if (!g_shown) hud::setVisible(&g_owner, g_widget, true);
    g_shown = true;
}
}  // namespace speedometer::dial
