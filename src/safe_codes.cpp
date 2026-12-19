#include "kerosene.h"
#include "safe_codes_keypad.h"
#include "safe_codes_runtime.h"

namespace safecodes {
namespace {
constexpr double kReadoutSeconds = 10.0;

struct TimedCode {
    std::string digits;
    double expires = 0;

    bool visible(double now) const { return !digits.empty() && now < expires; }
};

bool g_showCode = false;
TimedCode g_prepared;
TimedCode g_input;
bool g_inReach = false;
double g_nextReachCheck = 0;

void clearReadout() {
    g_prepared = {};
    g_input = {};
    g_inReach = false;
    g_nextReachCheck = 0;
}
}  // namespace

int buildMenu() {
    const int menu = ui::create("Safe Codes", "world");
    ui::get(menu)
        .toggle("Show Original Code", &g_showCode,
                "Show the original safe code in the lower-right corner during keypad input or close to a visible keypad. "
                "Records the code in ViceHook.log.", [] {
                    clearReadout();
                    if (keypad::configure(g_showCode)) return;
                    g_showCode = false;
                    util::notify("Safe Codes: the keypad reader is unavailable on this game build.");
                });
    return menu;
}

void reset() {
    g_showCode = false;
    keypad::configure(false);
    clearReadout();
}

void draw(double now) {
    const auto readout = keypad::poll(g_prepared.digits, g_input.digits);
    if (readout.captured) {
        g_prepared.expires = now + kReadoutSeconds;
        g_nextReachCheck = 0;
    }
    if (readout.pressed) g_input.expires = now + kReadoutSeconds;
    if (!g_showCode || ui::isOpen() || ui::hidden()) return;

    const bool activeInput = g_input.visible(now);
    if (!activeInput) {
        if (!g_prepared.visible(now)) return;
        if (now >= g_nextReachCheck) {
            g_nextReachCheck = now + 0.20;
            g_inReach = runtime::keypadInReach(true);
        }
        if (!g_inReach) return;
    }

    const auto& code = activeInput ? g_input.digits : g_prepared.digits;
    const float width = ui::PX(240.f);
    const float height = ui::PY(34.f);
    const float x = 1.f - width - ui::PX(24.f);
    constexpr float y = 0.79f;
    ui::rect(x, y, width, height, 0x101722ECu);
    ui::text(util::fmt("Original safe code  %s", code.c_str()), x + width / 2.f, y + height / 2.f,
             ui::PY(19.f), 0xF3F9FFFFu, 1);
}
}  // namespace safecodes
