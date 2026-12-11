// Kerosene - Favorites: press F on any on/off row of the menu to make it a favorite; one row, or one key, then turns
// every favorite on together, and again all off.
//
// F on an on/off row (God Mode, No Ragdoll, Infinite Ammo...) adds it to Favorites, and F again takes it off. A
// favorite has a mark before its label on its own page, and the footer says what F does on the selected row. Main
// Menu > Favorites lists them under All Favorites, which turns them all on, and again all off; Favorites Key does the
// same with the menu open or closed. Each favorite still works on its own from there. Each one is set as if you had
// pressed its own row (ui::setToggle: the EXP and N/A gates, then its own change code), so Favorites has no feature
// code of its own. All Favorites shows On while every favorite is on: turn one off on its own page and it shows Off,
// and the next press turns them all on again.
//
// F is kept from the game while the menu is open, like the menu's other keys (pads.cpp addMenuKeys); with the menu
// closed the game gets it as always.
//
// A row is kept by its page's title and its English label (settings.ini: favorites = "<page>|<row>;<page>|<row>...",
// favorites_key = a key name or off), so it survives a change of language and new rows in later versions. A page that
// fills in its rows when it opens (Vehicle Options, Bodyguards) is built once when one of its favorites is needed and
// it was never built; a favorite that still isn't there is skipped and marked "(not here now)".
#include "kerosene.h"

namespace favorites {
namespace {
struct Entry {
    std::string menu, row;  // page title and row label, both in English
};
std::vector<Entry> g_entries;
std::vector<int> g_rowEntry;  // the Favorites page's rows -> g_entries; -1 for its own rows
bool g_on = false;            // every favorite that is there now is on
int g_key = 0;                // Favorites Key; 0: none
int g_page = -1;
double g_nextSync = 0;

const int kKeyChoices[] = {VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
                           VK_HOME, VK_END, VK_PRIOR, VK_NEXT, VK_DELETE, VK_MULTIPLY, VK_DIVIDE, VK_SUBTRACT,
                           VK_ADD, VK_SCROLL, VK_PAUSE};

std::wstring iniPath() { return util::dataDir() + L"settings.ini"; }

void save() {
    util::Ini ini;
    ini.load(iniPath());  // keep everything else in settings.ini
    std::string v;
    for (const Entry& e : g_entries) v += (v.empty() ? "" : ";") + e.menu + "|" + e.row;
    ini.set("favorites", v);
    ini.set("favorites_key", g_key ? ui::keyName(g_key) : "off");
    ini.save(iniPath(), nullptr);
}

// A key Kerosene's hotkeys or the emulator already use can't be Favorites Key too.
bool keyFree(int vk) {
    if (ui::reservedKey(vk, nullptr)) return false;
    for (int h = 0; h < int(ui::Hotkey::Count); ++h)
        if (ui::hotkey(ui::Hotkey(h)) == vk) return false;
    return true;
}

int find(const std::string& menu, const std::string& row) {
    for (size_t i = 0; i < g_entries.size(); ++i)
        if (g_entries[i].menu == menu && g_entries[i].row == row) return int(i);
    return -1;
}

std::string shown(const Entry& e) { return i18n::tr(e.row) + " (" + i18n::tr(e.menu) + ")"; }

// The favorite's row on its own page, or null. build: a page that fills in its rows when it opens, and has none yet,
// is built first.
ui::Item* resolve(const Entry& e, bool build) {
    for (int id = 0; id < ui::menuCount(); ++id) {
        if (id == g_page || ui::get(id).title != e.menu) continue;
        if (build && ui::get(id).rebuild && ui::get(id).items.empty()) ui::rebuildMenu(id);
        for (ui::Item& it : ui::get(id).items)
            if (it.type == ui::Type::Toggle && it.b && it.key == e.row) return &it;
    }
    return nullptr;
}

bool allOn() {
    bool any = false;
    for (const Entry& e : g_entries)
        if (const ui::Item* it = resolve(e, false)) {
            if (!*it->b) return false;
            any = true;
        }
    return any;
}

void apply(bool on) {
    if (g_entries.empty()) {
        g_on = false;
        util::notify("No favorites yet: press F on an on/off row of the menu to add it");
        return;
    }
    int missing = 0;
    for (const Entry& e : g_entries) {
        // Found again for each one: a row's change code may rebuild a page, which replaces that page's rows.
        ui::Item* it = resolve(e, true);
        if (!it) {
            ++missing;
            continue;
        }
        ui::setToggle(*it, on);
    }
    g_on = allOn();
    if (missing)
        util::notify(on ? "Favorites on (%d not here now)" : "Favorites off (%d not here now)", missing);
    else
        util::notify(on ? "Favorites on" : "Favorites off");
}

// The favorite a row is (or would be): on the Favorites page, the one it lists; elsewhere, an on/off row. False for a
// row that can't be a favorite.
bool entryOf(int menu, int row, Entry* out, int* index) {
    *index = -1;
    if (menu < 0 || menu >= ui::menuCount() || row < 0) return false;
    if (menu == g_page) {
        if (row >= int(g_rowEntry.size()) || g_rowEntry[size_t(row)] < 0) return false;
        *index = g_rowEntry[size_t(row)];
        *out = g_entries[size_t(*index)];
        return true;
    }
    const ui::Menu& m = ui::get(menu);
    if (row >= int(m.items.size()) || m.title.empty()) return false;
    const ui::Item& it = m.items[size_t(row)];
    if (it.type != ui::Type::Toggle || !it.b || it.key.empty()) return false;
    *out = Entry{m.title, it.key};
    *index = find(out->menu, out->row);
    return true;
}

void star(int menu, int row) {
    Entry e;
    int at = -1;
    if (!entryOf(menu, row, &e, &at)) {
        util::notify("Only on/off rows can be favorites");
        return;
    }
    if (at >= 0) {
        g_entries.erase(g_entries.begin() + at);
        util::notify("Taken out of Favorites: %s", shown(e).c_str());
    } else {
        g_entries.push_back(e);
        util::notify("Added to Favorites: %s", shown(e).c_str());
    }
    save();
    g_on = allOn();
    if (menu == g_page) ui::refresh();
}

bool marked(int menu, int row) {
    if (g_entries.empty()) return false;
    Entry e;
    int at = -1;
    return entryOf(menu, row, &e, &at) && at >= 0;
}

std::string hint(int menu, int row) {
    Entry e;
    int at = -1;
    if (!entryOf(menu, row, &e, &at)) return "";
    return i18n::tr(at >= 0 ? "F: Remove from Favorites" : "F: Add to Favorites");
}

void build(ui::Menu& m) {
    static std::vector<int> keys;
    static int keyIdx = 0;
    g_rowEntry.clear();
    g_on = allOn();
    m.toggle("All Favorites", &g_on,
             "Every favorite below on at once, and again all off. Favorites Key does the same, with the menu open or "
             "closed.",
             [] { apply(g_on); });
    keys.assign(1, 0);
    for (int vk : kKeyChoices)
        if (vk == g_key || keyFree(vk)) keys.push_back(vk);
    std::vector<std::string> names{"Off"};
    keyIdx = 0;
    for (size_t i = 1; i < keys.size(); ++i) {
        names.push_back(ui::keyName(keys[i]));
        if (keys[i] == g_key) keyIdx = int(i);
    }
    m.list("Favorites Key", &keyIdx, names,
           "The key that switches every favorite on or off, with the menu open or closed. Keys Kerosene's hotkeys or "
           "the emulator use aren't offered.",
           [] { g_key = keys[size_t(keyIdx)]; save(); });
    g_rowEntry.assign(m.items.size(), -1);
    for (size_t i = 0; i < g_entries.size(); ++i) {
        const Entry& e = g_entries[i];
        if (const ui::Item* it = resolve(e, true)) {
            m.items.push_back(*it);  // the row itself, so it also works on its own from here
            m.items.back().label = shown(e);
        } else {
            m.info(e.row, "Not on its page right now (its page shows other rows at the moment, or it went in an "
                          "update). All Favorites skips it until it's back. F takes it out of Favorites.",
                   [] { return i18n::tr("(not here now)"); });
            m.items.back().label = shown(e);
        }
        g_rowEntry.push_back(int(i));
    }
    if (g_entries.empty())
        m.info("Nothing here yet", "On any page, press F on an on/off row (God Mode, No Ragdoll, Infinite Ammo, No "
                                   "Reload...) to add it here. F again takes it off.");
    else
        m.action("Clear Favorites", "Takes every row out of Favorites. The switches themselves stay as they are.", [] {
            g_entries.clear();
            g_on = false;
            save();
            util::notify("Favorites cleared");
            ui::refresh();
        });
    g_rowEntry.resize(m.items.size(), -1);
}
}  // namespace

void load() {
    util::Ini ini;
    if (!ini.load(iniPath())) return;
    g_entries.clear();
    for (const std::string& part : util::split(ini.get("favorites"), ';')) {
        const size_t bar = part.find('|');
        if (bar == std::string::npos || bar == 0 || bar + 1 >= part.size()) continue;
        Entry e{part.substr(0, bar), part.substr(bar + 1)};
        if (find(e.menu, e.row) < 0) g_entries.push_back(std::move(e));
    }
    const std::string k = util::trim(ini.get("favorites_key", "off"));
    g_key = util::lower(k) == "off" ? 0 : ui::keyFromName(k);
}

int buildMenu() {
    g_page = ui::create("Favorites");
    ui::get(g_page).rebuild = build;
    ui::rowMarked = marked;
    ui::rowHint = hint;
    return g_page;
}

void tick(double now) {
    if (!ui::textInputActive() && !ui::capturingKey()) {
        if (ui::isOpen() && ui::keyPressed(ui::kFavoriteKey)) star(ui::currentMenu(), ui::currentRow());
        if (g_key && ui::keyPressed(g_key) && keyFree(g_key)) apply(!allOn());
    }
    if (now >= g_nextSync) {  // All Favorites follows its rows when they're changed on their own pages
        g_nextSync = now + 0.25;
        g_on = allOn();
    }
}
}  // namespace favorites
