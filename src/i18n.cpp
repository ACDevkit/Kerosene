// Kerosene - runtime internationalization.
// Written by xuanwoa (github.com/xuanwoa, pull request #15), 0.10.0. English from the data files and the format check
// at load added on merge.
//
// Locale files deliberately use stable hashes for source strings. This keeps the C++ call sites
// readable, lets English remain the fallback, and avoids putting translated text in game-facing
// identifiers such as model names, hashes and location IDs.
//
// English comes from the code and the data files themselves (vehicles.txt, locations.txt, weapons.txt...), never
// from en-US.ini: that file is the translators' list of keys and English texts, so a name changed in a data file
// shows at once instead of being hidden by an old copy. When another language loads, en-US.ini is read only to
// check its format strings: a translation whose %d / %s don't match the English (it would crash a printf) is
// dropped, and English shows in its place.
#include "kerosene.h"

#include <cctype>
#include <cstring>
#include <map>

namespace i18n {
namespace {
std::string g_language = "en-US";
std::map<std::string, std::string> g_active;  // the selected language's entries; empty for English

// The languages Kerosene ships with: code, the name shown in Menu Settings > Language (in that language), and whether
// its script reads right to left. A right-to-left language also gets the menu mirrored (ui.cpp).
struct Language { const char* code; const char* name; bool rtl; };
const Language kLanguages[] = {
    {"en-US", "English (US)", false},
    {"zh-CN", "简体中文", false},
    {"fa-IR", "فارسی", true},
};
constexpr int kLanguageCount = int(sizeof(kLanguages) / sizeof(kLanguages[0]));

// A right-to-left string (Persian, Arabic, Hebrew) needs its base direction set; the overlay draws with DirectWrite's
// default (left to right), so a trailing full stop would land on the wrong side. Wrapping the text in RIGHT-TO-LEFT
// MARKs puts everything between them in one right-to-left run: the punctuation goes to the left end, and Latin names
// and numbers inside the sentence keep their own order. Strings with no right-to-left letter are left alone (a
// "%d / %d" counter would be reordered otherwise).
bool hasRtlScript(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = c;
        size_t n = 1;
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = (c & 0x1F) << 6 | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            n = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = (c & 0x0F) << 12 | (static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6 |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            n = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = (c & 0x07) << 18 | (static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12 |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6 | (static_cast<unsigned char>(s[i + 3]) & 0x3F);
            n = 4;
        }
        if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF))
            return true;
        i += n;
    }
    return false;
}

uint64_t fnv1a(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string textKey(std::string_view source) {
    char b[32];
    snprintf(b, sizeof(b), "text.%016llX", static_cast<unsigned long long>(fnv1a(source)));
    return b;
}

std::map<std::string, std::string> readLocale(const std::string& file) {
    std::map<std::string, std::string> out;
    const std::vector<std::string> lines = util::readLines(util::dataDir() + L"locales\\" + util::toWide(file));
    for (const std::string& raw : lines) {
        std::string line = raw;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = util::trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';' || trimmed[0] == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = util::trim(line.substr(0, eq));
        if (key.empty()) continue;
        out[key] = line.substr(eq + 1);  // Preserve intentional leading spaces in format strings.
    }
    return out;
}

std::string lookup(const std::string& key, std::string_view fallback) {
    auto it = g_active.find(key);
    return it == g_active.end() ? std::string(fallback) : it->second;
}

// The printf conversions in a string, found the way tools/validate_locales.py finds them (so "100% is" is prose,
// not "% i"): %%, then flags -+#0, width, .precision, ll / l / z, and one of diuoxXfFeEgGcs.
std::vector<std::string> formatSpecs(const std::string& s) {
    auto conv = [](char c) { return c != 0 && std::strchr("diuoxXfFeEgGcs", c) != nullptr; };
    auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') {
            out.push_back("%%");
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < s.size() && s[j] != 0 && std::strchr("-+#0", s[j])) ++j;
        while (j < s.size() && digit(s[j])) ++j;
        if (j + 1 < s.size() && s[j] == '.' && digit(s[j + 1])) {
            j += 2;
            while (j < s.size() && digit(s[j])) ++j;
        }
        size_t k = j;
        if (s.compare(k, 2, "ll") == 0 && k + 2 < s.size() && conv(s[k + 2])) k += 2;
        else if (k + 1 < s.size() && (s[k] == 'l' || s[k] == 'z') && conv(s[k + 1])) ++k;
        if (k < s.size() && conv(s[k])) {
            out.push_back(s.substr(i, k + 1 - i));
            i = k;
        }
    }
    return out;
}

// A %n anywhere (printf would write through it): never accepted from a locale file.
bool hasPercentN(const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') { ++i; continue; }
        size_t j = i + 1;
        while (j < s.size() && s[j] != 0 && std::strchr("-+ #0123456789.*hlLzjtI", s[j])) ++j;
        if (j < s.size() && s[j] == 'n') return true;
    }
    return false;
}
}  // namespace

// Text as it must be drawn: wrapped in RIGHT-TO-LEFT MARKs when the selected language reads right to left and the
// string has right-to-left letters (see hasRtlScript). Drawing and measuring stay separate, so widths don't change.
std::string forDisplay(const std::string& s) {
    if (!isRtl() || s.empty() || !hasRtlScript(s)) return s;
    static const char kRlm[] = "\xE2\x80\x8F";
    if (s.compare(0, 3, kRlm) == 0) return s;
    return std::string(kRlm) + s + kRlm;
}

bool setLanguage(const std::string& requested) {
    std::string selected = "en-US";
    for (int i = 0; i < kLanguageCount; ++i)
        if (requested == kLanguages[i].code) selected = kLanguages[i].code;
    g_active.clear();
    if (selected != "en-US") {
        const std::map<std::string, std::string> english = readLocale("en-US.ini");
        int dropped = 0;
        for (const auto& p : readLocale(selected + ".ini")) {
            // Any text can reach a printf (util::fmt / notify translate their format): check every one with a %.
            if (p.second.find('%') != std::string::npos) {
                const auto en = english.find(p.first);
                const bool ok = !hasPercentN(p.second) &&
                                (en == english.end() ? formatSpecs(p.second).empty() : formatSpecs(en->second) == formatSpecs(p.second));
                if (!ok) {
                    if (++dropped <= 5) util::log("i18n: %s %s: its format doesn't match the English; English is shown", selected.c_str(), p.first.c_str());
                    continue;
                }
            }
            g_active[p.first] = p.second;
        }
        util::log("i18n: %s loaded, %zu entries (%d dropped for a format mismatch)", selected.c_str(), g_active.size(), dropped);
    }
    g_language = selected;
    return selected == requested || requested.empty();
}

bool load() {
    util::Ini settings;
    settings.load(util::dataDir() + L"settings.ini");
    return setLanguage(settings.get("language", "en-US"));
}

const std::string& language() { return g_language; }

std::vector<std::string> languages() {
    std::vector<std::string> out;
    for (int i = 0; i < kLanguageCount; ++i) out.emplace_back(kLanguages[i].name);
    return out;
}

const char* languageCode(int index) {
    if (index < 0 || index >= kLanguageCount) index = 0;
    return kLanguages[index].code;
}

int languageIndex(const std::string& code) {
    for (int i = 0; i < kLanguageCount; ++i)
        if (code == kLanguages[i].code) return i;
    return 0;
}

bool isRtl() {
    for (int i = 0; i < kLanguageCount; ++i)
        if (g_language == kLanguages[i].code) return kLanguages[i].rtl;
    return false;
}

std::string tr(std::string_view source) {
    if (source.empty()) return {};
    return lookup(textKey(source), source);
}

std::string name(const char* domain, std::string_view id, std::string_view fallback) {
    std::string key = "name.";
    key += domain ? domain : "text";
    key += ".";
    key.append(id.data(), id.size());
    return lookup(key, fallback);
}

std::string nameHash(const char* domain, uint32_t id, std::string_view fallback) {
    char b[16];
    snprintf(b, sizeof(b), "0X%08X", id);
    return name(domain, b, fallback);
}
}  // namespace i18n
