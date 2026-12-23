// Kerosene - the phone app's screens (phoneapp.cpp has the app): a picture of 512 x 1024 from a Model. Nothing here knows
// the game, ViceHook or the menu, so tools/phone_preview.cpp can draw every screen to a file.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "phoneapp_icons.h"

namespace phoneapp {

constexpr int kWidth = 512, kHeight = 1024;  // the phone's screen
constexpr int kSwitches = 4, kButtons = 4;   // the home page's quick tiles: switches two by two, then a row of buttons

enum class RowKind : uint8_t { Action, Switch, Value, Slider, Link, Info };
enum class RowTag : uint8_t { None, Experimental, Missing };

struct Row {
    RowKind kind = RowKind::Action;
    std::wstring label, value;
    bool on = false;          // Switch
    bool steps = false;       // Left / Right change it
    float part = 0;           // Slider: how full, 0 to 1
    uint32_t swatch = 0;      // a colour shown beside the value (0xRRGGBBAA; 0: none)
    Icon icon = Icon::None;
    RowTag tag = RowTag::None;
};
struct Quick {
    std::wstring label;
    Icon icon = Icon::None;
    bool on = false, there = true, pressed = false;  // pressed: a button just now
};
struct Colours {               // 0xRRGGBBAA, the menu theme's
    uint32_t top = 0x2A1450FF, base = 0x0E0A17FF, text = 0xE9E4F5FF, dim = 0xA59CBDFF, muted = 0x857C99FF, accent = 0xA66BFFFF,
             on = 0x3CF5BEFF, off = 0x2C2639FF, warn = 0xFFB547FF;
    bool operator==(const Colours& o) const {
        return top == o.top && base == o.base && text == o.text && dim == o.dim && muted == o.muted && accent == o.accent && on == o.on && off == o.off && warn == o.warn;
    }
};
struct Words {                 // the screens' own words, in the menu's language
    std::wstring on = L"On", off = L"Off", missing = L"N/A", empty = L"Nothing here", notHere = L"Not available in this game version",
                 experimental = L"Experimental", type = L"Type on your keyboard", finish = L"Enter to finish, Esc to cancel";
};
struct Model {
    bool home = true;
    unsigned page = 0;         // changes with the page shown: its scrolling starts over
    std::wstring title, up;    // the page, and the one above it
    std::wstring activeText;   // the first page's corner: the version
    Quick quick[kSwitches + kButtons];
    int quickAt = -1;          // the quick tile with the focus, -1: a row has it
    std::vector<Row> rows;     // the rows around the focus: rows[0] is row `first` of `total`
    int first = 0, total = 0, at = 0;
    std::wstring about;        // the focused row's description
    std::wstring typing, typed;  // a text box is open: what it asks for, and what is in it
    int typedAt = 0;             // where the caret is in it
    bool typedAll = false;       // all of it is selected
    Colours colours;
    Words words;
};

class Screen {
public:
    Screen(std::wstring logo, std::wstring mark);  // picture files: the wordmark and the K
    ~Screen();
    // Premultiplied BGRA, kWidth x kHeight; null when Direct2D isn't there (error() says why). One thread only.
    const uint32_t* draw(const Model& m, double seconds);
    const uint32_t* drawName(const Model& m);      // the name under the tile on the home screen, the rest clear
    bool moving() const;                           // something still slides: draw again soon
    std::string error() const;

private:
    struct Painter;
    std::unique_ptr<Painter> p;
};

}  // namespace phoneapp
