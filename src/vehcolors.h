// The Colors page of the 3D Vehicle Workshop and the Mod Shop: what needs no game. A colour's group and name,
// how alike two colours are, colour codes, the search, and one list without doubles. For vehshop.cpp and test/cartest.cpp.
// RGB everywhere: 0xRRGGBB.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace carcolor {

enum Group { Red, Orange, Yellow, Green, Blue, Purple, Pink, Brown, White, Grey, Black, kGroups };
struct GroupInfo { const char* name; uint32_t chip; };
inline const GroupInfo& groupInfo(int g) {
    static const GroupInfo k[kGroups] = {{"Red", 0xD01818}, {"Orange", 0xF07818}, {"Yellow", 0xF0D020}, {"Green", 0x208838},
                                         {"Blue", 0x1850D0}, {"Purple", 0x7828B8}, {"Pink", 0xF060A8}, {"Brown", 0x7A4A24},
                                         {"White", 0xF8F8F8}, {"Grey", 0x808488}, {"Black", 0x0C0C0E}};
    return k[g < 0 || g >= kGroups ? 0 : g];
}

// CIE Lab: equal distances look about equally different, which isn't so in RGB.
struct Lab { float l = 0.f, a = 0.f, b = 0.f; };
inline Lab lab(uint32_t rgb) {
    const auto lin = [](uint32_t c) {
        const float v = float(c & 0xFF) / 255.f;
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    const float r = lin(rgb >> 16), g = lin(rgb >> 8), b = lin(rgb);
    const auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.f / 116.f; };
    const float x = f((0.4124f * r + 0.3576f * g + 0.1805f * b) / 0.95047f), y = f(0.2126f * r + 0.7152f * g + 0.0722f * b),
                z = f((0.0193f * r + 0.1192f * g + 0.9505f * b) / 1.08883f);
    return {116.f * y - 16.f, 500.f * (x - y), 200.f * (y - z)};
}
inline float apart(const Lab& p, const Lab& q) {
    return std::sqrt((p.l - q.l) * (p.l - q.l) + (p.a - q.a) * (p.a - q.a) + (p.b - q.b) * (p.b - q.b));
}

struct Words { int group = Grey; std::string name; };
inline Words words(uint32_t rgb) {
    const Lab c = lab(rgb);
    const float chroma = std::sqrt(c.a * c.a + c.b * c.b);
    if (c.l < 5.f || (c.l < 14.f && chroma < 9.f)) return {Black, "Black"};
    if (c.l >= 90.f && chroma < 5.f) return {White, "White"};
    if (c.l >= 88.f && chroma < 11.f) return {White, "Off White"};
    if (chroma < 7.f) return {Grey, c.l < 45.f ? "Dark Grey" : c.l < 68.f ? "Grey" : "Silver"};
    const float r = float(rgb >> 16 & 0xFF), g = float(rgb >> 8 & 0xFF), b = float(rgb & 0xFF);
    const float mx = std::max(r, std::max(g, b)), d = std::max(1.f, mx - std::min(r, std::min(g, b)));
    float h = mx == r ? (g - b) / d : mx == g ? (b - r) / d + 2.f : (r - g) / d + 4.f;
    h = h * 60.f + (h < 0.f ? 360.f : 0.f);
    // The browns are dark or dull oranges.
    if (h >= 12.f && h < 50.f) {
        if (c.l >= 70.f && chroma < 32.f) return {Brown, "Beige"};
        if (c.l < 24.f) return {Brown, "Dark Brown"};
        if (c.l < 48.f || chroma < 32.f) return {Brown, c.l < 55.f ? "Brown" : "Light Brown"};
    }
    if (h >= 50.f && h < 70.f && c.l < 55.f) return {Green, c.l < 28.f ? "Dark Olive" : "Olive"};
    if (h >= 325.f && h < 348.f && c.l < 38.f) return {Red, "Burgundy"};
    int group = Red;
    const char* hue = "Red";
    static const struct { float to; int group; const char* name; } kHues[] = {
        {12, Red, "Red"}, {40, Orange, "Orange"}, {50, Yellow, "Gold"}, {70, Yellow, "Yellow"}, {100, Green, "Lime"},
        {160, Green, "Green"}, {182, Green, "Teal"}, {198, Blue, "Cyan"}, {214, Blue, "Sky Blue"}, {252, Blue, "Blue"},
        {292, Purple, "Purple"}, {318, Purple, "Magenta"}, {348, Pink, "Pink"}, {361, Red, "Red"}};
    for (const auto& k : kHues)
        if (h < k.to) { group = k.group, hue = k.name; break; }
    std::string name = hue;
    if (group == Red && c.l > 62.f) return {Pink, c.l > 78.f ? "Light Pink" : "Pink"};
    if (name == "Gold" && c.l >= 78.f) name = "Yellow";
    // How light a full colour is depends on the colour: a full blue is as dark as a dark red.
    const float dark = group == Blue || group == Purple ? 24.f : group == Yellow ? 62.f : group == Orange ? 52.f : 38.f;
    const float light = group == Yellow ? (chroma < 65.f ? 90.f : 101.f) : group == Green || name == "Cyan" ? 86.f : group == Orange ? 76.f : 70.f;
    if (c.l < 11.f) name = "Very Dark " + name;
    else if (c.l < dark) name = "Dark " + name;
    else if (chroma < 25.f && c.l > 78.f) name = "Pale " + name;
    else if (chroma < 18.f) name = "Muted " + name;
    else if (c.l > light) name = "Light " + name;
    return {group, name};
}

// "Paint 216", "Factory Paint Color 22", "Mystery Paint Job": numbers of the game's tables, no names.
inline bool numbered(const std::string& name) {
    if (name.empty() || name == "Mystery Paint Job" || name.find("Placement Instance") != std::string::npos) return true;
    if (!std::isdigit(static_cast<unsigned char>(name.back()))) return false;
    for (const char* w : {"Paint", "Premix", "Color", "Colour", "Swatch", "Respray"})
        if (name.find(w) != std::string::npos) return true;
    return false;
}

inline std::string code(uint32_t rgb) {
    char s[16];
    snprintf(s, sizeof s, "#%06X", unsigned(rgb & 0xFFFFFF));
    return s;
}
inline std::string low(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// "#8B1E1E", "8b1e1e", "0x8B1E1E", "#F00". Without the # only six characters are a code.
inline bool parseCode(const std::string& in, uint32_t* rgb) {
    std::string s;
    for (char c : in)
        if (!std::isspace(static_cast<unsigned char>(c))) s += c;
    const bool marked = !s.empty() && s[0] == '#';
    if (marked) s.erase(0, 1);
    else if (s.size() == 8 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s.erase(0, 2);
    if (s.size() == 3 && marked) s = {s[0], s[0], s[1], s[1], s[2], s[2]};
    if (s.size() != 6) return false;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    *rgb = uint32_t(std::stoul(s, nullptr, 16));
    return true;
}

struct Color {
    uint32_t item = 0, rgb = 0;
    std::string own;      // the game's name; "" for a numbered one
    std::vector<std::string> also;  // the game's other names for the same colour
    bool listed = false;  // on the car's own list
    int group = Grey;
    std::string name;     // what it's called: the game's name, else the colour in words
    std::string find;     // what the search looks through
    Lab at;
};

// One of each colour, the one with a name of the game's before the others, then one the car lists; light to dark.
inline std::vector<Color> tidy(const std::vector<Color>& in) {
    std::map<uint32_t, Color> best;
    std::map<uint32_t, std::vector<std::string>> names;
    for (const Color& c : in) {
        std::vector<std::string>& n = names[c.rgb];
        if (!c.own.empty() && std::find(n.begin(), n.end(), c.own) == n.end()) n.push_back(c.own);
        const auto it = best.find(c.rgb);
        const auto rank = [](const Color& x) { return (x.own.empty() ? 0 : 2) + (x.listed ? 1 : 0); };
        if (it == best.end()) best[c.rgb] = c;
        else if (rank(c) > rank(it->second)) it->second = c;
    }
    std::vector<Color> out;
    out.reserve(best.size());
    for (auto& kv : best) {
        Color c = kv.second;
        const Words w = words(c.rgb);
        c.group = w.group;
        c.name = c.own.empty() ? w.name : c.own;
        c.at = lab(c.rgb);
        c.find = " " + w.name + " " + groupInfo(w.group).name + " " + code(c.rgb) + " " + code(c.rgb).substr(1);
        for (const std::string& n : names[c.rgb]) {
            c.find += " " + n;
            if (n != c.own) c.also.push_back(n);
        }
        c.find = low(c.find);
        for (size_t at = 0; (at = c.find.find("gray", at)) != std::string::npos;) c.find.replace(at, 4, "grey");
        if (c.find.find("grey") != std::string::npos) c.find += " gray";  // for one still being typed
        out.push_back(std::move(c));
    }
    std::stable_sort(out.begin(), out.end(), [](const Color& a, const Color& b) { return a.at.l > b.at.l; });
    return out;
}

inline const Color* nearest(const std::vector<Color>& all, uint32_t rgb, float* off = nullptr) {
    const Lab want = lab(rgb);
    const Color* best = nullptr;
    float least = 1e9f;
    for (const Color& c : all) {
        const float d = c.rgb == rgb ? 0.f : apart(c.at, want);
        if (d < least || !best) least = d, best = &c;
    }
    if (off) *off = best ? least : 0.f;
    return best;
}

// A code: the closest colours, the closest first. Words: every word begins one in the colour's name, group or code, or in what
// ALSO says of it (the names in the menu's language), in small letters as TEXT.
inline std::vector<const Color*> search(const std::vector<Color>& all, const std::string& text, size_t closest = 40, const std::function<std::string(const Color&)>& also = {}) {
    std::vector<const Color*> out;
    uint32_t rgb = 0;
    if (parseCode(text, &rgb)) {
        const Lab want = lab(rgb);
        for (const Color& c : all) out.push_back(&c);
        std::stable_sort(out.begin(), out.end(), [&](const Color* a, const Color* b) {
            if ((a->rgb == rgb) != (b->rgb == rgb)) return a->rgb == rgb;
            return apart(a->at, want) < apart(b->at, want);
        });
        if (out.size() > closest) out.resize(closest);
        return out;
    }
    std::vector<std::string> parts;
    std::string word;
    for (char c : low(text) + " ") {
        if (!std::isspace(static_cast<unsigned char>(c))) { word += c; continue; }
        if (word.compare(0, 4, "gray") == 0) word.replace(0, 4, "grey");
        if (!word.empty()) parts.push_back(" " + word);
        word.clear();
    }
    if (parts.empty()) return out;
    std::string phrase;
    for (const std::string& p : parts) phrase += p;
    std::map<const Color*, std::string> told;
    for (const Color& c : all) {
        const std::string more = also ? " " + also(c) : std::string();
        if (!std::all_of(parts.begin(), parts.end(), [&](const std::string& p) { return c.find.find(p) != std::string::npos || more.find(p) != std::string::npos; })) continue;
        out.push_back(&c);
        if (also) told[&c] = more;
    }
    // "red" is Red before Dark Red and Burgundy.
    const auto rank = [&](const Color* c) {
        std::string n = " " + low(c->name);
        if (n == " gray") n = " grey";
        const auto t = told.find(c);
        const std::string& more = t == told.end() ? std::string() : t->second;
        return n == phrase || more == phrase || more.compare(0, phrase.size() + 1, phrase + "\n") == 0 ? 0 : c->find.find(phrase) != std::string::npos || more.find(phrase) != std::string::npos ? 1 : 2;
    };
    std::stable_sort(out.begin(), out.end(), [&](const Color* a, const Color* b) { return rank(a) < rank(b); });
    return out;
}

}  // namespace carcolor
