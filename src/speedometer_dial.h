#pragma once
#include <string>

// The Speedometer's analog dial, a HUD widget of Kerosene's own (speedometer_dial.cpp).
namespace speedometer::dial {
struct Frame {
    std::string speed, best;  // the numbers as shown; an empty best hides MAX
    int units = 0;            // the menu's lists: Units, Position
    int place = 0;
    int size = 100;           // %
    float level = 0;          // 0..80 marks round the scale: where the needle is heading
    bool turkish = false;
    unsigned session = 0;     // changes with the vehicle or the units: the needle jumps there instead of sweeping
};
void show(const Frame& f, double now);  // every frame it's shown
void hide();
bool failed();  // its pictures aren't there, or this ViceHook can't draw shapes: the digital panel is shown instead
}  // namespace speedometer::dial
