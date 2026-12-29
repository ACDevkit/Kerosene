// Kerosene - metric or imperial units (Settings > Units). The options, pages and messages are written in metric units;
// show() turns the ones in a text over when it's about to be drawn, so a change shows everywhere at once.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace units {
inline bool g_imperial = false;
inline bool imperial() { return g_imperial; }

namespace detail {
struct Unit { const char* from; const char* to; double per; int decimals; };  // decimals: -1 as many as the number had
constexpr Unit kUnits[] = {{"km/h", "mph", 0.62137119, -1}, {"m/s", "ft/s", 3.2808399, -1}, {"km", "mi", 0.62137119, -1},
                           {"cm", "in", 0.39370079, 1},     {"kg", "lb", 2.2046226, -1},   {"m", "ft", 3.2808399, -1}};
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool word(char c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c & 0x80); }
inline std::string number(double v, int decimals, bool sign) {
    char b[48];
    std::snprintf(b, sizeof b, sign ? "%+.*f" : "%.*f", decimals, v);
    std::string s = b;
    if (decimals > 0 && s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    return s;
}
// TEXT has a value in UNIT: "60 mph", not the "in" of "5 cm in either direction".
inline bool has(const std::string& text, const char* unit) {
    const std::string u = std::string(" ") + unit;
    for (size_t at = text.find(u); at != std::string::npos; at = text.find(u, at + 1))
        if (at && digit(text[at - 1]) && (at + u.size() >= text.size() || !word(text[at + u.size()]))) return true;
    return false;
}
}  // namespace detail

// "Within 30 m, 50 km/h" -> "Within 98 ft, 31 mph", "1-10 m" -> "3.3-33 ft", "50 / 100 km/h" -> "31 / 62 mph" with imperial units on; else TEXT as it is. A unit
// whose other one the text names too ("0-100 km/h or 0-60 mph") stays.
inline std::string show(const std::string& text) {
    using namespace detail;
    if (!g_imperial) return text;
    std::string out;
    out.reserve(text.size() + 8);
    bool metres = false;
    const auto numberEnd = [&](size_t i, int* decimals) {
        while (i < text.size() && digit(text[i])) ++i;
        *decimals = 0;
        if (i + 1 < text.size() && text[i] == '.' && digit(text[i + 1]))
            for (++i; i < text.size() && digit(text[i]); ++i) ++*decimals;
        return i;
    };
    const auto turned = [&](size_t i, size_t end, int decimals, const Unit& k) {
        const double v = std::atof(text.substr(i, end - i).c_str()) * k.per;
        if (k.decimals >= 0) return number(v, k.decimals, false);
        if (k.from[0] == 'm' && !k.from[1]) return number(v, v < 0.1 ? 2 : v < 10. ? 1 : 0, false);  // 1 m is 3.3 ft, not 3
        return number(v, decimals ? 1 : 0, false);
    };
    for (size_t i = 0; i < text.size();) {
        const char before = i ? text[i - 1] : ' ';
        if (!digit(text[i]) || word(before) || before == '.' || before == '#') { out += text[i++]; continue; }
        struct Number { size_t at, end; int decimals; };  // the ones before one unit: a range, or a list with slashes
        std::vector<Number> all{{i, 0, 0}};
        size_t last = all[0].end = numberEnd(i, &all[0].decimals);
        for (;;) {
            const size_t next = all.size() == 1 && text.compare(last, 1, "-") == 0 ? last + 1 : text.compare(last, 3, " / ") == 0 ? last + 3 : text.size();
            if (next >= text.size() || !digit(text[next])) break;
            Number n{next, 0, 0};
            last = n.end = numberEnd(next, &n.decimals);
            all.push_back(n);
        }
        const size_t u = last < text.size() && text[last] == ' ' ? last + 1 : last;
        const Unit* hit = nullptr;
        size_t end = last;
        for (const Unit& k : kUnits) {
            const size_t n = std::char_traits<char>::length(k.from);
            if (text.compare(u, n, k.from) != 0) continue;
            const char after = u + n < text.size() ? text[u + n] : ' ';
            if (word(after) || after == '/' || after == '\'') continue;
            if (!has(text, k.to)) hit = &k, end = u + n;
            break;
        }
        if (!hit) { out.append(text, i, last - i); i = last; continue; }
        for (size_t n = 0; n < all.size(); ++n) {
            if (n) out.append(text, all[n - 1].end, all[n].at - all[n - 1].end);
            out += turned(all[n].at, all[n].end, all[n].decimals, *hit);
        }
        out.append(text, last, u - last);
        out += hit->to;
        metres |= hit->from[0] == 'm' && !hit->from[1];
        i = end;
    }
    if (const size_t at = out.find("in metres"); metres && at != std::string::npos) out.replace(at, 9, "in feet");
    return out;
}

// A list's choice: turned over only when it is a value ("25 m") and not a name that has one in it.
inline std::string choice(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && (detail::digit(text[i]) || text[i] == '.')) ++i;
    if (!i || i + 1 >= text.size() || text[i] != ' ' || text.find(' ', i + 1) != std::string::npos) return text;
    return show(text);
}

// A part's name in the chosen units: "Lowered 5 cm" / "Lowered 2 in". The game's wheel sizes come in inches
// ("Wheel Size +3 in"), so those turn over the other way ("Wheel Size +7.6 cm").
inline std::string part(const std::string& name) {
    using namespace detail;
    if (g_imperial) return show(name);
    if (name.size() < 5 || name.compare(name.size() - 3, 3, " in") != 0) return name;
    size_t i = name.size() - 3;
    while (i > 0 && digit(name[i - 1])) --i;
    if (i == name.size() - 3 || i == 0 || (name[i - 1] != '+' && name[i - 1] != '-')) return name;
    return name.substr(0, i - 1) + number(std::atof(name.c_str() + i - 1) * 2.54, 1, true) + " cm";
}

// "1575 kg", "1575 > 1500 kg": a value, or a change of it. PER: how many of UNIT one metric unit is.
inline std::string change(double from, double to, double per, const char* unit) {
    const std::string a = detail::number(from * per, 0, false), b = detail::number(to * per, 0, false);
    return (a == b ? a : a + " > " + b) + " " + unit;
}
}  // namespace units
