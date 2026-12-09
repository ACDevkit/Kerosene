// Kerosene - Remember Options: every switch, number and list of the menu keeps its value between game sessions.
//
// Menu Settings > Remember Options (off by default). While it's on, any row the player changes is written to settings.ini
// as remember.<page>.<row>=<value> (at most every 2 s), only when it differs from the row's default (recorded when
// Kerosene first builds the row); settings.cpp keeps keys it doesn't own, so both live in one file.
// At the next start, once the player has been in control for 5 s, every remembered row is set back and its own change
// code runs, exactly as if the player had changed it in the menu: God Mode, Infinite Ammo, the ESP, a lock... come back
// on. It works for any page, today's and future ones, with no code of their own: a row is named by its page's title and
// its English label (so a language switch doesn't lose it). Pages that save their own values (Menu Settings, Addons,
// Body Shape) and rows that would be odd to wake up in (Noclip, Freecam, Ghost Observer, Freeze Player, the clock) opt
// out with Menu::remember = false / Menu::noSave(). UI fiber (main loop, the menu's own change hook).
#include "kerosene.h"
#include <map>

namespace remember {
namespace {
constexpr const char* kPrefix = "remember.";
constexpr const char* kEnabledKey = "remember_options";
constexpr double kSettle = 5.0, kFlushEvery = 2.0;

bool g_enabled = false;
bool g_loaded = false, g_restored = false, g_dirty = false;
double g_inControlSince = -1, g_nextFlush = 0;
std::map<std::string, std::string> g_values;    // key (without the prefix) -> value, as in settings.ini
std::map<std::string, std::string> g_defaults;  // key -> the row's value when Kerosene first built it (its default)
bool g_snapped = false;

std::wstring path() { return util::dataDir() + L"settings.ini"; }

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '=' || c == '\n' || c == '\r') c = ' ';
    return s;
}
std::string keyOf(const ui::Menu& m, const ui::Item& it) { return clean(m.title) + "." + clean(it.key); }

bool saveable(const ui::Menu& m, const ui::Item& it) {
    return m.remember && it.remember && it.adjustable() && it.badge != ui::Badge::NA && !it.key.empty();
}

std::string valueOf(const ui::Item& it) {
    switch (it.type) {
    case ui::Type::Toggle: return *it.b ? "1" : "0";
    case ui::Type::Int: return std::to_string(*it.i);
    case ui::Type::Float: return util::fmt("%.4f", *it.f);
    case ui::Type::List: return std::to_string(*it.i);
    default: return std::string();
    }
}

// Sets the row to a remembered value; true when it changed (then its own change code runs).
bool applyValue(ui::Item& it, const std::string& v) {
    switch (it.type) {
    case ui::Type::Toggle: {
        const bool on = v == "1";
        if (*it.b == on) return false;
        *it.b = on;
        return true;
    }
    case ui::Type::Int: {
        const int n = std::max(it.imin, std::min(it.imax, atoi(v.c_str())));
        if (*it.i == n) return false;
        *it.i = n;
        return true;
    }
    case ui::Type::Float: {
        const float f = std::max(it.fmin, std::min(it.fmax, float(atof(v.c_str()))));
        if (!std::isfinite(f) || std::fabs(*it.f - f) < 1e-6f) return false;
        *it.f = f;
        return true;
    }
    case ui::Type::List: {
        const int n = atoi(v.c_str());
        if (n < 0 || n >= int(it.opts.size()) || *it.i == n) return false;
        *it.i = n;
        return true;
    }
    default: return false;
    }
}

// Records the default of every row of the page not seen yet: called before anything can be restored or changed on it.
void noteDefaults(const ui::Menu& m) {
    if (!m.remember) return;
    for (const ui::Item& it : m.items)
        if (saveable(m, it)) g_defaults.emplace(keyOf(m, it), valueOf(it));
}

void flush() {
    // Only rows that differ from their default are stored: an untouched row follows the defaults of future versions, and
    // a row set back to its default leaves the file. Rows of pages not built this session are kept as they were.
    for (int id = 0; id < ui::menuCount(); ++id) {
        const ui::Menu& m = ui::get(id);
        for (const ui::Item& it : m.items) {
            if (!saveable(m, it)) continue;
            const std::string k = keyOf(m, it), v = valueOf(it);
            auto d = g_defaults.find(k);
            if (d != g_defaults.end() && d->second == v) g_values.erase(k);
            else g_values[k] = v;
        }
    }
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> kept;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0) kept.push_back(kv);
    ini.kv = std::move(kept);
    ini.seti(kEnabledKey, g_enabled ? 1 : 0);
    for (const auto& kv : g_values) ini.set(kPrefix + kv.first, kv.second);
    ini.save(path(), "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // rewrites the file with its own header, keeping the remember.* keys (it keeps keys it doesn't own)
    g_dirty = false;
}

void restore() {
    int restored = 0;
    for (int id = 0; id < ui::menuCount(); ++id) {
        ui::Menu& m = ui::get(id);
        if (!m.remember) continue;
        const std::string page = clean(m.title) + ".";
        auto first = g_values.lower_bound(page);
        if (first == g_values.end() || first->first.rfind(page, 0) != 0) continue;  // nothing remembered on this page
        if (m.rebuild) ui::rebuildMenu(id);  // a dynamic page: build its rows now
        for (ui::Item& it : m.items) {
            if (!saveable(m, it)) continue;
            if (it.badge == ui::Badge::Exp && !ui::settings.experimental) continue;
            auto v = g_values.find(keyOf(m, it));
            if (v == g_values.end() || !applyValue(it, v->second)) continue;
            if (it.fn) it.fn();
            ++restored;
        }
    }
    util::log("remember: %d option(s) restored", restored);
    if (restored) util::notify("Remember Options: %d option(s) restored", restored);
}
}  // namespace

bool& enabled() { return g_enabled; }

void load() {
    util::Ini ini;
    ini.load(path());
    g_enabled = ini.geti(kEnabledKey, 0) != 0;
    g_values.clear();
    for (const auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) == 0) g_values[kv.first.substr(strlen(kPrefix))] = kv.second;
    g_loaded = true;
}

void changed() { g_dirty = true; }

void pageBuilt(int id) {
    if (id >= 0 && id < ui::menuCount()) noteDefaults(ui::get(id));
}

void setEnabled(bool on) {
    g_enabled = on;
    if (on) g_restored = true;  // switched on in this session: what's on now is what gets remembered from here
    g_dirty = true;
    flush();
}

void forget() {
    g_values.clear();
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> kept;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0) kept.push_back(kv);
    ini.kv = std::move(kept);
    ini.save(path(), "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // rewrites the file with its own header, keeping the remember.* keys (it keeps keys it doesn't own)
    util::log("remember: everything forgotten");
}

void tick(double now) {
    if (!g_snapped) {  // first frame, menus built, nothing restored or changed yet: every static page's defaults
        g_snapped = true;
        for (int id = 0; id < ui::menuCount(); ++id) noteDefaults(ui::get(id));
    }
    if (!g_loaded || !g_enabled) return;
    if (!g_restored) {
        // Wait until the player has been in control for a few seconds: many options need the player ped (or a vehicle).
        const Ped p = game::me();
        if (!p.valid() || !game::exists(p)) { g_inControlSince = -1; return; }
        if (g_inControlSince < 0) g_inControlSince = now;
        if (now - g_inControlSince < kSettle) return;
        g_restored = true;
        restore();
        g_dirty = true;  // one write: drops stored rows that only repeat their default
        g_nextFlush = now + kFlushEvery;
        return;
    }
    if (g_dirty && now >= g_nextFlush) {
        g_nextFlush = now + kFlushEvery;
        flush();
    }
}

}  // namespace remember
