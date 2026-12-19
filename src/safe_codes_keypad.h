#pragma once

#include <string>

namespace safecodes::keypad {
struct Readout {
    bool captured = false;
    bool pressed = false;
};

bool configure(bool reveal);
Readout poll(std::string& original, std::string& inputCode);
void shutdown();
}
