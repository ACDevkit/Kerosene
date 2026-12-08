// Kerosene - runtime internationalization.
//
// Locale files deliberately use stable hashes for source strings. This keeps the C++ call sites
// readable, lets English remain the fallback, and avoids putting translated text in game-facing
// identifiers such as model names, hashes and location IDs.
#include "kerosene.h"

#include <map>

namespace i18n {
namespace {
std::string g_language = "en-US";
std::map<std::string, std::string> g_base;
std::map<std::string, std::string> g_active;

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
    if (it != g_active.end()) return it->second;
    it = g_base.find(key);
    return it == g_base.end() ? std::string(fallback) : it->second;
}
}  // namespace

bool setLanguage(const std::string& requested) {
    const std::string selected = requested == "zh-CN" ? "zh-CN" : "en-US";
    g_base = readLocale("en-US.ini");
    g_active = g_base;
    if (selected != "en-US") {
        const std::map<std::string, std::string> chosen = readLocale(selected + ".ini");
        for (const auto& p : chosen) g_active[p.first] = p.second;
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

std::vector<std::string> languages() { return {"English (US)", "简体中文"}; }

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
