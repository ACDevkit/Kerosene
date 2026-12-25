// Mod Shop styles (src/vehshop_styles.h, 0.15.1): the game's marks on a part, and the words of its name where it has none.
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\vehshop_styles_test.cpp /Fe:build\vehshop_styles_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror tests/vehshop_styles_test.cpp -o build/vehshop_styles_test
#include "../src/vehshop_styles.h"

#include <cstdio>

using namespace styles;

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    printf("FAILED: %s\n", what.c_str());
}

int main() {
    // The marks: each its style, several at once, and the two that say none.
    const struct { uint32_t bit; const char* style; } kBits[] = {
        {0x0001, "Donk"}, {0x0004, "Luxury"}, {0x0008, "Hot Rod"}, {0x0010, "Lowrider"}, {0x0020, "Muscle"}, {0x0040, "Off-Road"},
        {0x0080, "Racing"}, {0x0200, "Retro / Classic"}, {0x0400, "Street Racing"},
        {0x1000, "Retro / Classic"}, {0x2000, "Off-Road"}, {0x4000, "Racing"}};
    for (const auto& b : kBits) {
        std::string is;
        for (int s = 0; s < kCount; ++s)
            if ((ofMarks(b.bit) >> s) & 1u) is += kNames[s];
        check(is == b.style && buildOf(b.bit), std::string("mark: ") + b.style);
    }
    check(ofMarks(0x0001 | 0x0010 | 0x10800) == (1u << kDonk | 1u << kLowrider), "a part for donks and lowriders");
    check(ofMarks(0x10800) == 0 && !buildOf(0x10800), "a plain paint goes with any style");
    check(std::string(buildOf(0x0400)) == "Street Racing" && std::string(buildOf(0x1000)) == "Classic", "what a build is called");

    // Names from data\vehicle_parts.txt.
    const std::set<std::string> steps{"track", "race prep", "truck bed"};
    const struct { const char* name; int style; } kNamed[] = {
        {"Etched Punch-out Donk Rims", kDonk}, {"Seat Rf Lrdonk 4", kDonk}, {"Concave Classic Donk Rims", kDonk},
        {"Chicano Hibiscus 1", kLowrider}, {"Davis Straight Wire Rims", kLowrider}, {"Laced Up Wire Wheels", kLowrider},
        {"Street Racer Stripes 1", kStreet}, {"Sakiyama Endo V1 Rims", kStreet}, {"Dual Exit Tuner Exhaust", kStreet},
        {"Rugged Snowflake Off-Road Rims", kOffRoad}, {"Rear Bumper Offr 7", kOffRoad}, {"NVSpeed Paddle Tires", kOffRoad},
        {"TORQ Deep Five Rims", kRacing}, {"Double Track Racer 2", kRacing}, {"Seat Lf Race 2", kRacing}, {"F\xC3\xBCrst Turbofan", kRacing},
        {"3 Spoke High-end With Two-tone Horn Pad", kLuxury}, {"24K Turned Gold", kLuxury}, {"Classic Hot Rod Rims", kHotRod},
        {"Three Butterfly Blower", kMuscle}, {"Rugged Muscle Rims", kMuscle}, {"Bolted Steelies", kRetro}, {"Police Issue Steelie Rims", kRetro},
        {"Maibatsu 90's Sport Rims", kSport}, {"Bolted Tow Hook", kTruck}, {"Box Panniers", kBike}, {"Bent Handlebars", kBike},
        {"Race Prep 25", -1}, {"Track 27", -1}, {"Truck Bed 12", -1}, {"Carbon Hood", -1}, {"Spoiler 3", -1}, {"Bedazzled", -1}, {"", -1}, {"7", -1}};
    for (const auto& n : kNamed) check(ofName(n.name, steps) == (n.style < 0 ? 0 : 1u << n.style), n.name);

    // The table itself: every phrase has words, in the form names are cut into (an empty one would be in every name).
    for (const Rule& r : kRules) {
        std::istringstream in(r.phrases);
        for (std::string p; std::getline(in, p, '|');) {
            std::string again;
            for (const std::string& w : words(p)) again += (again.empty() ? "" : " ") + w;
            check(!p.empty() && again == p, "phrase: " + p);
        }
    }
    printf("vehshop styles: %d passed, %d failed\n", g_checks - g_failed, g_failed);
    return g_failed ? 1 : 0;
}
