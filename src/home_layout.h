// Kerosene - the rules of Category Customization (homemenu.cpp): the order of the Main Menu's rows, what a category's icon file
// is called, and which typed characters are kept. No game and no menu in here: tests/home_layout_test.cpp.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace homelayout {
constexpr int kMaxChars = 3;  // the most characters typed for an icon

// A category's icon file, without .png: its English name in lower case, each run of anything else one underscore
// ("Creator & Freecam": creator_freecam). Plain names, as the Workshop wants them.
inline std::string slug(const std::string& key) {
    std::string out;
    for (const char ch : key) {
        const bool upper = ch >= 'A' && ch <= 'Z';
        if (upper || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) out += upper ? char(ch - 'A' + 'a') : ch;
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

// The character at s[i]: its bytes in *len, its code point returned; 0 for bytes that aren't UTF-8 (one is stepped over).
inline uint32_t decode(const std::string& s, size_t i, size_t* len) {
    const auto at = [&](size_t k) { return k < s.size() ? uint32_t(static_cast<unsigned char>(s[k])) : 0u; };
    const uint32_t c = at(i);
    *len = 1;
    if (c < 0x80) return c;
    const size_t n = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!n) return 0;
    uint32_t cp = c & (0x7Fu >> n);
    for (size_t k = 1; k < n; ++k) {
        if ((at(i + k) & 0xC0) != 0x80) return 0;
        cp = cp << 6 | (at(i + k) & 0x3F);
    }
    if (cp < (n == 2 ? 0x80u : n == 3 ? 0x800u : 0x10000u) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    *len = n;
    return cp;
}

// What's kept of typed characters: no | or = (settings.ini's separators), nothing that can't be seen (control characters,
// line and paragraph separators, zero-width and direction marks), no spaces at the ends, and at most kMaxChars.
inline std::string cleanChars(const std::string& typed) {
    std::vector<std::string> kept;
    for (size_t i = 0, len = 0; i < typed.size(); i += len) {
        const uint32_t cp = decode(typed, i, &len);
        const bool blocked = cp < 0x20 || (cp >= 0x7F && cp < 0xA0) || cp == '|' || cp == '=' || cp == 0xAD ||
                             (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) ||
                             cp == 0xFEFF;
        const bool space = cp == ' ' || cp == 0xA0;
        if (blocked || (space && kept.empty())) continue;
        kept.push_back(space ? std::string(" ") : typed.substr(i, len));
    }
    if (kept.size() > size_t(kMaxChars)) kept.resize(size_t(kMaxChars));
    while (!kept.empty() && kept.back() == " ") kept.pop_back();
    std::string out;
    for (const std::string& k : kept) out += k;
    return out;
}

// The rows' order: `saved` as it is (a row it names twice counts once), then each row of `usual` it doesn't name (a new
// version's, an addon page's) after the row it usually follows. A saved name that isn't in the menu now stays, so Addons
// keeps its place while there's no addon.
inline std::vector<std::string> merge(const std::vector<std::string>& saved, const std::vector<std::string>& usual) {
    std::vector<std::string> out;
    const auto find = [&](const std::string& k) { return std::find(out.begin(), out.end(), k); };
    for (const std::string& k : saved)
        if (!k.empty() && find(k) == out.end()) out.push_back(k);
    for (size_t i = 0; i < usual.size(); ++i) {
        if (find(usual[i]) != out.end()) continue;
        out.insert(i ? find(usual[i - 1]) + 1 : out.begin(), usual[i]);
    }
    return out;
}
// `key` moved to where `other` is, the rows between them moving up or down one. False: one isn't there, or they're the same.
inline bool moveTo(std::vector<std::string>& order, const std::string& key, const std::string& other) {
    const auto a = std::find(order.begin(), order.end(), key), b = std::find(order.begin(), order.end(), other);
    if (a == order.end() || b == order.end() || a == b) return false;
    if (a < b) std::rotate(a, a + 1, b + 1);
    else std::rotate(b, a, a + 1);
    return true;
}
}  // namespace homelayout
