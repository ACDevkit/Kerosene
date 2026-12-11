// Kerosene - My Combo: on/off rows you pick from any page, switched on or off together by one row or one key.
//
// Main Menu > My Combo. Add or Remove Switches lists every on/off row of the menu, by page: tick the ones you want
// (God Mode, No Ragdoll, Infinite Ammo, No Reload...). Then the My Combo row, or My Combo Key with the menu open or
// closed, turns them all on, and again all off. Each one is set as if you had pressed its own row (the EXP and N/A
// gates, then its own change code), so My Combo has no feature code of its own. It shows On while every switch in it
// is on; turn one off on its own page and it shows Off, and the next press turns them all on again.
//
// A row is kept by its page's title and its English label (settings.ini: my_combo = "<page>|<row>;<page>|<row>...",
// my_combo_key = a key name or off), so it survives a change of language and new rows in later versions. A page that
// fills in its rows when it opens (Vehicle Options, Bodyguards) is listed once it has been opened, and is built once
// for a row of it that isn't there yet; a row that still isn't there (its page shows other rows right now, or it went
// in an update) is skipped and marked "(not here now)".
#include "kerosene.h"

#include <deque>

namespace combo {
namespace {
struct Entry {
    std::string menu, row;  // page title and row label, both in English
};
std::vector<Entry> g_entries;
bool g_on = false;  // every switch of the combo that is there now is on
int g_key = 0;      // the key that switches it; 0: none
int g_page = -1, g_pick = -1;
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
    ini.set("my_combo", v);
    ini.set("my_combo_key", g_key ? ui::keyName(g_key) : "off");
    ini.save(iniPath(), nullptr);
}

// A key Kerosene's hotkeys or the emulator already use can't switch My Combo too.
bool keyFree(int vk) {
    if (ui::reservedKey(vk, nullptr)) return false;
    for (int h = 0; h < int(ui::Hotkey::Count); ++h)
        if (ui::hotkey(ui::Hotkey(h)) == vk) return false;
    return true;
}

bool ours(int id) { return id == g_page || id == g_pick; }

int find(const Entry& e) {
    for (size_t i = 0; i < g_entries.size(); ++i)
        if (g_entries[i].menu == e.menu && g_entries[i].row == e.row) return int(i);
    return -1;
}

std::string shown(const Entry& e) { return i18n::tr(e.row) + " (" + i18n::tr(e.menu) + ")"; }

// The on/off row an entry names, or null. build: a page that fills in its rows when it opens, and has none yet, is
// built first.
ui::Item* resolve(const Entry& e, bool build) {
    for (int id = 0; id < ui::menuCount(); ++id) {
        if (ours(id) || ui::get(id).title != e.menu) continue;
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
        util::notify("My Combo is empty: pick its switches in My Combo > Add or Remove Switches");
        return;
    }
    int missing = 0;
    for (const Entry& e : g_entries) {
        // Found again for each row: a row's change code may rebuild a page, which replaces that page's rows.
        ui::Item* it = resolve(e, true);
        if (!it) {
            ++missing;
            continue;
        }
        ui::setToggle(*it, on);
    }
    g_on = allOn();
    if (missing)
        util::notify(on ? "My Combo on (%d not here now)" : "My Combo off (%d not here now)", missing);
    else
        util::notify(on ? "My Combo on" : "My Combo off");
}

// A row put straight into a page: its label and description are already in the menu's language.
ui::Item& addRow(ui::Menu& m, ui::Type t, std::string label, std::string desc) {
    m.items.emplace_back();
    ui::Item& it = m.items.back();
    it.type = t;
    it.label = std::move(label);
    it.desc = std::move(desc);
    return it;
}

void buildPage(ui::Menu& m) {
    static std::vector<int> keys;
    static int keyIdx = 0;
    g_on = allOn();
    m.toggle("My Combo", &g_on,
             "Every switch below on at once, and again all off. My Combo Key does the same, with the menu open or closed.",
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
    m.list("My Combo Key", &keyIdx, names,
           "The key that switches My Combo on or off, with the menu open or closed. Keys Kerosene's hotkeys or the "
           "emulator use aren't offered.",
           [] { g_key = keys[size_t(keyIdx)]; save(); });
    m.link("Add or Remove Switches", g_pick, "Every on/off row of the menu, by page: tick the ones My Combo switches.");
    for (const Entry& e : g_entries) {
        if (const ui::Item* it = resolve(e, true)) {
            m.items.push_back(*it);  // the row itself, so it also works on its own from here
            m.items.back().label = shown(e);
        } else {
            addRow(m, ui::Type::Info, shown(e),
                   i18n::tr("Not on its page right now (its page shows other rows at the moment, or it went in an "
                            "update). My Combo skips it until it's back."))
                .value = [] { return i18n::tr("(not here now)"); };
        }
    }
    if (g_entries.empty())
        m.info("Nothing here yet", "Pick the switches in Add or Remove Switches: God Mode, No Ragdoll, Infinite Ammo, "
                                   "No Reload or any other on/off row of the menu.");
    else
        m.action("Clear My Combo", "Takes every switch out of My Combo. The switches themselves stay as they are.", [] {
            g_entries.clear();
            g_on = false;
            save();
            util::notify("My Combo cleared");
            ui::refresh();
        });
}

void buildPick(ui::Menu& m) {
    static std::deque<bool> in;  // a deque: the rows point into it, and it only grows while the page is built
    static std::vector<Entry> rows;
    in.clear();
    rows.clear();
    m.info("Pages not listed yet?", "A page that fills in its rows when you open it (Vehicle Options, Bodyguards...) "
                                    "is listed here once you've opened it.");
    for (int id = 0; id < ui::menuCount(); ++id) {
        if (ours(id)) continue;
        const ui::Menu& page = ui::get(id);
        if (page.title.empty()) continue;
        for (const ui::Item& it : page.items) {
            if (it.type != ui::Type::Toggle || !it.b || it.key.empty()) continue;
            const Entry e{page.title, it.key};
            bool seen = false;  // two pages with the same title: My Combo finds the first one's row
            for (const Entry& r : rows) seen = seen || (r.menu == e.menu && r.row == e.row);
            if (seen) continue;
            rows.push_back(e);
            in.push_back(find(e) >= 0);
            ui::Item& row = addRow(m, ui::Type::Toggle, shown(e), it.desc);
            row.b = &in.back();
            row.badge = it.badge;
            row.fn = [i = rows.size() - 1] {
                const Entry e = rows[i];
                const int at = find(e);
                if (in[i] && at < 0) {
                    g_entries.push_back(e);
                    util::notify("Added to My Combo: %s", shown(e).c_str());
                } else if (!in[i] && at >= 0) {
                    g_entries.erase(g_entries.begin() + at);
                    util::notify("Taken out of My Combo: %s", shown(e).c_str());
                }
                save();
                g_on = allOn();
            };
        }
    }
}
}  // namespace

void load() {
    util::Ini ini;
    if (!ini.load(iniPath())) return;
    g_entries.clear();
    for (const std::string& part : util::split(ini.get("my_combo"), ';')) {
        const size_t bar = part.find('|');
        if (bar == std::string::npos || bar == 0 || bar + 1 >= part.size()) continue;
        Entry e{part.substr(0, bar), part.substr(bar + 1)};
        if (find(e) < 0) g_entries.push_back(std::move(e));
    }
    const std::string k = util::trim(ini.get("my_combo_key", "off"));
    g_key = util::lower(k) == "off" ? 0 : ui::keyFromName(k);
}

int buildMenu() {
    g_page = ui::create("My Combo");
    g_pick = ui::create("Add or Remove Switches");
    ui::get(g_page).rebuild = buildPage;
    ui::get(g_pick).rebuild = buildPick;
    return g_page;
}

void tick(double now) {
    if (g_key && ui::keyPressed(g_key) && !ui::textInputActive() && !ui::capturingKey() && keyFree(g_key))
        apply(!allOn());
    if (now >= g_nextSync) {  // the My Combo row follows its switches when they're changed on their own pages
        g_nextSync = now + 0.25;
        g_on = allOn();
    }
}
}  // namespace combo
