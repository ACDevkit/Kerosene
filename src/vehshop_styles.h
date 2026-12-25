// Mod Shop styles (0.15.1): which styles (Donk, Off-Road, Racing...) a part is of. Logic only, no game: for vehshop.cpp and
// tests/vehshop_styles_test.cpp.
//
// The game marks them itself, a bit a style, often several on one part (+0x40 of an item's meta). 15,585 of its 52,783 mod
// items have a mark: every full build, 404 of a Rumpo's 487 rims, 65 of its 71 sets of tires. One without goes by the words of
// its English name.
#pragma once

#include <algorithm>
#include <cstdint>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace styles {

enum Style { kDonk, kOffRoad, kRacing, kLuxury, kLowrider, kStreet, kMuscle, kHotRod, kRetro, kSport, kTruck, kBike, kOther, kCount };
inline const char* const kNames[kCount] = {"Donk", "Off-Road", "Racing", "Luxury", "Lowrider", "Street Racing", "Muscle",
                                           "Hot Rod", "Retro / Classic", "Sport", "Truck / SUV", "Bike", "Other"};

// The marks, with what the game's shops call a build of that style; the last three are a motorbike's. 0x0800 and 0x10000 are on
// the parts that go with any style (all the plain paints).
struct Mark { uint32_t bit; Style style; const char* build; };
inline constexpr Mark kMarks[] = {
    {0x0001, kDonk, "Donk"}, {0x0004, kLuxury, "Luxury"}, {0x0008, kHotRod, "Hot Rod"}, {0x0010, kLowrider, "Lowrider"},
    {0x0020, kMuscle, "Muscle"}, {0x0040, kOffRoad, "Off-Road"}, {0x0080, kRacing, "Racing"}, {0x0200, kRetro, "Retro"},
    {0x0400, kStreet, "Street Racing"}, {0x1000, kRetro, "Classic"}, {0x2000, kOffRoad, "Off-Road"}, {0x4000, kRacing, "Racing"}};

inline uint32_t ofMarks(uint32_t marks) {  // the styles, a bit each (1 << kDonk...)
    uint32_t out = 0;
    for (const Mark& m : kMarks)
        if (marks & m.bit) out |= 1u << m.style;
    return out;
}
inline const char* buildOf(uint32_t marks) {  // null: none
    for (const Mark& m : kMarks)
        if (marks & m.bit) return m.build;
    return nullptr;
}

// ---- by name ------------------------------------------------------------------------------------------------------------
// The first rule with a phrase that is in the name says the style. A word that ends in '*' only has to begin the name's word.
struct Rule { Style style; const char* phrases; };
inline constexpr Rule kRules[] = {
    // the styles' own words
    {kDonk, "donk*|lrdonk*"},
    {kLowrider, "lowrider*|low rider|chicano"},
    {kStreet, "street racing|street racer*|street race"},
    {kOffRoad, "off road|offroad*|offr*|all terrain|rally*|mud|mudder*|muddy|paddle|sand|lift kit|monster|4x4|enduro"},
    {kRacing, "race|races|racer*|racing|raceway|drift*|drag|track|slick*|wheelie*|derby|vdrag"},
    {kStreet, "tuner*|jdm|stance|stanced|widebody|widearch"},
    {kLuxury, "luxury|high end|exotic*|premium|supercar*|hypercar*"},
    {kHotRod, "hot rod|hotrod"},
    {kMuscle, "muscle|blower*|trumpet*|shaker"},
    {kRetro, "classic*|retro|vintage|steelie*|whitewall*|white wall|old school|antique"},
    {kSport, "sport|sports|sporty|performance"},
    {kTruck, "truck*|suv|pickup*|industrial|tractor|dump|van|bus|trailer"},
    {kBike, "motorbike*|motorcycle*|bike|bikes|biker|chopper*|scooter*|bicycle*|bmx|moped*|quad|tricycle|sissy"},
    // brands whose parts' names say their style
    {kOffRoad, "rebel rims|edgeline"},
    {kRacing, "torq|sob|forgbilt|floszen"},
    {kStreet, "sakiyama|sfw|k g speed"},
    {kMuscle, "amrims"},
    {kLowrider, "davis"},
    // other words
    {kOffRoad, "rugged|bash|bull bar*|bullbar*|skid|sump guard|winch|snorkel*|lightbar*|foglight*|crawler|trail|trekker|"
               "bush|camo|camouflage|stadium|spare wheel|roll bar|raised suspension|kilimanjaro|buggy"},
    {kRacing, "turbofan|slideways|roll cage|competition|gt"},
    {kStreet, "street|lowered|slammed|euro style"},
    {kLuxury, "forged|12k|18k|22k|24k|vip|cheetah r"},
    {kLowrider, "wires|wire rims|wire wheels|laced*|bi wing|tri wing|dollar"},
    {kRetro, "50s|60s|70s|80s|90s|fifties|sixties|seventies|eighties|nineties|telephone"},
    {kSport, "lowpro|low profile"},
    {kTruck, "tow|hitch|bed|tool box|utility*"},
    {kBike, "handlebar*|handguard*|fairing*|pannier*|sprocket*|forks|saddlebag*"},
};

// A name's words in lower case; apostrophes dropped, split at anything else but letters and digits.
inline std::vector<std::string> words(const std::string& name) {
    std::string s;
    for (char c : name) {
        const bool letter = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 0x80;
        if (c >= 'A' && c <= 'Z') s += char(c - 'A' + 'a');
        else if (letter || c == '*') s += c;
        else if (c != '\'') s += ' ';
    }
    std::istringstream in(s);
    std::vector<std::string> out;
    while (in >> s) out.push_back(s);
    return out;
}
inline bool has(const std::vector<std::string>& name, const std::vector<std::string>& phrase) {
    auto is = [](const std::string& w, const std::string& p) {
        return p.back() == '*' ? w.compare(0, p.size() - 1, p, 0, p.size() - 1) == 0 : w == p;
    };
    return std::search(name.begin(), name.end(), phrase.begin(), phrase.end(), is) != name.end();
}

// The style a name says, as a bit; 0: none. A numbered step of a slot or table ("Track 27", "Race Prep 5", "Tires (Rear) 3") says
// none, whatever its words: steps are their names without the number ("race prep").
inline uint32_t ofName(const std::string& name, const std::set<std::string>& steps) {
    struct Phrase { Style style; std::vector<std::string> words; };
    static const std::vector<Phrase> phrases = [] {
        std::vector<Phrase> out;
        for (const Rule& r : kRules) {
            std::istringstream in(r.phrases);
            for (std::string p; std::getline(in, p, '|');) out.push_back({r.style, words(p)});
        }
        return out;
    }();
    const std::vector<std::string> w = words(name);
    if (w.size() >= 2 && w.back().find_first_not_of("0123456789") == std::string::npos) {
        std::string step = w[0];
        for (size_t i = 1; i + 1 < w.size(); ++i) step += " " + w[i];
        if (steps.count(step)) return 0;
    }
    for (const Phrase& p : phrases)
        if (has(w, p.words)) return 1u << p.style;
    return 0;
}

}  // namespace styles
