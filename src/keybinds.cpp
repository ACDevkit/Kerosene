// Kerosene - Key Bindings: any key runs a menu row, with the menu closed.
//
// Menu Settings > Key Bindings > Add Binding: you go to the row you want on any page (the footer says "Enter: Bind This
// Row"), press Enter, then the key, alone or with Ctrl, Alt and Shift held (Alt+E): a combination only runs with exactly
// those modifiers, so E and Alt+E can be two bindings. From then on that key does what Enter or Right would do on the row: an action runs,
// a switch flips, a list steps to its next option (or does what Enter does on it). A binding works Always, On Foot or
// In a Vehicle, and with Keep From Game the game doesn't get the key (where the layer has the keyboard filter the menu
// uses for WASD, pads.cpp): E can be Speed Boost in a car without also being the game's E.
//
// A row is named by its page's title and its English label, as Remember Options names it, so a language switch doesn't
// lose a binding and any page works, today's and future ones and addons. Kept in settings.ini as
// keybind.N=<modifiers+key>|<when>|<keep>|<page>|<row> (the key as "Alt+E") (settings.cpp keeps keys it doesn't own). UI fiber.
#include "kerosene.h"

namespace keybinds {
namespace {
constexpr const char* kPrefix = "keybind.";
constexpr int kMax = 30;
enum When { Always, OnFoot, InVehicle, WhenCount };
const char* const kWhenNames[] = {"Always", "On Foot", "In a Vehicle"};

struct Binding {
    int vk = 0;
    int mods = 0;  // ui::kModCtrl | kModAlt | kModShift: held with the key
    int when = Always;
    bool keep = true;
    std::string page, row;  // the page's title and the row's English label
};
std::vector<Binding> g_binds;
int g_menu = -1, g_editMenu = -1;
int g_edit = -1;          // the binding its page shows
bool g_waiting = false;   // a key is being captured for g_edit (or a new binding)
bool g_keepWarned = false;

std::wstring path() { return util::dataDir() + L"settings.ini"; }

std::string keyText(const Binding& b) { return ui::modsName(b.mods) + ui::bindKeyName(b.vk); }
// "Ctrl+Alt+E" -> mods and key ("Num +" is a key of its own: only the known prefixes are modifiers).
void parseKey(const std::string& text, int* mods, int* vk) {
    std::string t = util::trim(text);
    *mods = 0;
    for (bool more = true; more;) {
        more = false;
        const std::string low = util::lower(t);
        static const std::pair<const char*, int> kPre[] = {{"ctrl+", ui::kModCtrl}, {"alt+", ui::kModAlt}, {"shift+", ui::kModShift}};
        for (const auto& p : kPre)
            if (low.rfind(p.first, 0) == 0 && low.size() > strlen(p.first)) {
                *mods |= p.second;
                t = t.substr(strlen(p.first));
                more = true;
            }
    }
    *vk = ui::bindKeyFromName(t);
}
std::vector<std::string> modNames() {
    std::vector<std::string> v;
    for (int m = 0; m < 8; ++m) {
        std::string n = ui::modsName(m);
        v.push_back(n.empty() ? "None" : n.substr(0, n.size() - 1));
    }
    return v;
}

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '|' || c == '=' || c == '\n' || c == '\r') c = ' ';
    return s;
}

void save() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> kept;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0) kept.push_back(kv);
    ini.kv = std::move(kept);
    for (size_t i = 0; i < g_binds.size(); ++i) {
        const Binding& b = g_binds[i];
        ini.set(kPrefix + std::to_string(i + 1), keyText(b) + "|" + std::to_string(b.when) + "|" +
                                                     (b.keep ? "1" : "0") + "|" + clean(b.page) + "|" + clean(b.row));
    }
    ini.save(path(), "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // rewrites the file with its own header, keeping the keybind.* keys (it keeps keys it doesn't own)
}

// The page and row of a binding now: (page id, row index), or (-1, -1). A dynamic page is built first when the row
// isn't there yet.
std::pair<int, int> locate(const Binding& b) {
    for (int pass = 0; pass < 2; ++pass) {
        for (int id = 0; id < ui::menuCount(); ++id) {
            ui::Menu& m = ui::get(id);
            if (m.title != b.page) continue;
            if (pass == 1) {
                if (!m.rebuild) continue;
                ui::rebuildMenu(id);
            }
            for (size_t i = 0; i < m.items.size(); ++i)
                if (m.items[i].key == b.row) return {id, int(i)};
        }
    }
    return {-1, -1};
}

std::string describe(const Binding& b) { return i18n::tr(b.page) + " > " + i18n::tr(b.row); }

// A key a binding can't use: the emulator's, a Kerosene hotkey's (with any modifiers: the hotkey would run too), or
// another binding's with the same modifiers (`except`: the one being changed).
bool keyTaken(int vk, int mods, int except, std::string* why) {
    std::string who;
    if (ui::reservedKey(vk, &who)) {
        *why = util::fmt("%s is %s", ui::bindKeyName(vk).c_str(), who.c_str());
        return true;
    }
    for (int h = 0; h < int(ui::Hotkey::Count); ++h)
        if (ui::hotkey(ui::Hotkey(h)) == vk) {
            *why = util::fmt("%s is the %s hotkey", ui::bindKeyName(vk).c_str(), ui::hotkeyLabel(ui::Hotkey(h)));
            return true;
        }
    for (size_t i = 0; i < g_binds.size(); ++i)
        if (int(i) != except && g_binds[i].vk == vk && g_binds[i].mods == mods) {
            *why = util::fmt("%s already runs %s", keyText(g_binds[i]).c_str(), describe(g_binds[i]).c_str());
            return true;
        }
    return false;
}

// Captures the key for binding `index` (-1: the new binding `fresh`), then saves it.
void askKey(int index, Binding fresh) {
    g_waiting = true;
    g_edit = index;
    util::notify("Press the key for %s, with Ctrl, Alt or Shift if you like (Esc cancels)", describe(index < 0 ? fresh : g_binds[size_t(index)]).c_str());
    ui::captureAnyKey([index, fresh](int vk) mutable {
        g_waiting = false;
        if (!vk) {
            util::notify("Key binding unchanged");
            return ui::refresh();
        }
        const int mods = ui::capturedMods();
        std::string why;
        if (keyTaken(vk, mods, index, &why)) {
            util::notify("%s: pick another key", why.c_str());
            return ui::refresh();
        }
        if (index < 0) {
            fresh.vk = vk;
            fresh.mods = mods;
            g_binds.push_back(fresh);
            g_edit = int(g_binds.size()) - 1;
        } else {
            g_binds[size_t(index)].vk = vk;
            g_binds[size_t(index)].mods = mods;
        }
        save();
        const Binding& b = g_binds[size_t(g_edit)];
        util::log("keybinds: %s runs %s", keyText(b).c_str(), describe(b).c_str());
        util::notify("%s now runs %s", keyText(b).c_str(), describe(b).c_str());
        ui::refresh();
    });
}

void startAdd() {
    if (int(g_binds.size()) >= kMax) return util::notify("At most %d key bindings: delete one first", kMax);
    util::notify("Go to the row you want to bind, on any page, and press Enter");
    ui::pickRow([](int menu, int index) {
        const ui::Menu& m = ui::get(menu);
        const ui::Item& it = m.items[size_t(index)];
        if (menu == g_menu || menu == g_editMenu) return util::notify("Key Bindings' own rows can't be bound");
        if (!ui::runnable(it) || it.key.empty())
            return util::notify("%s can't be bound: only actions, switches and lists can", it.label.c_str());
        if (it.badge == ui::Badge::NA) return util::notify("%s: not available in this game build", it.label.c_str());
        Binding b;
        b.page = m.title;
        b.row = it.key;
        ui::push(g_menu);
        askKey(-1, b);
    });
    ui::pop();  // back where you came from, to go and find the row
}

bool inVehicle() { return game::exists(game::vehicle()); }
}  // namespace

void load() {
    util::Ini ini;
    ini.load(path());
    g_binds.clear();
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind(kPrefix, 0) != 0) continue;
        const std::vector<std::string> f = util::split(kv.second, '|');
        if (f.size() < 5) continue;
        Binding b;
        parseKey(f[0], &b.mods, &b.vk);
        b.when = std::max(0, std::min(int(WhenCount) - 1, atoi(f[1].c_str())));
        b.keep = f[2] != "0";
        b.page = util::trim(f[3]);
        b.row = util::trim(f[4]);
        if (b.vk && !b.page.empty() && !b.row.empty() && int(g_binds.size()) < kMax) g_binds.push_back(b);
    }
    if (!g_binds.empty()) util::log("keybinds: %zu binding(s) loaded", g_binds.size());
}

int buildMenu() {
    g_menu = ui::create("Key Bindings", "key_bindings");
    g_editMenu = ui::create("Key Binding", "key_bindings");

    ui::get(g_menu).rebuild = [](ui::Menu& m) {
        m.action("Add Binding",
                 "Bind a key to any row of the menu: go to the row (an action, a switch or a list) on any page, press Enter, "
                 "then press the key. With the menu closed, the key then does what Enter does on that row: Speed Boost, God "
                 "Mode, Clear Area... Letters and digits work too (they're also the game's keys: see Keep From Game).",
                 [] { startAdd(); })
            .val([] { return g_waiting && g_edit < 0 && ui::capturingKey() ? std::string(i18n::tr("Press a key...")) : std::string(); });
        for (size_t i = 0; i < g_binds.size(); ++i) {
            const Binding& b = g_binds[i];
            m.link(keyText(b) + "  " + describe(b), g_editMenu,
                   "Change its key, when it works, whether the game still gets the key, or delete it.",
                   [i] { g_edit = int(i); })
                .val([i] { return i < g_binds.size() ? std::string(i18n::tr(kWhenNames[g_binds[i].when])) : std::string(); });
        }
        if (g_binds.empty()) m.info("No key bindings yet", "Add Binding above.");
    };

    ui::get(g_editMenu).rebuild = [](ui::Menu& m) {
        if (g_edit < 0 || g_edit >= int(g_binds.size())) {
            m.info("No key binding", "Go back and pick one.");
            return;
        }
        Binding& b = g_binds[size_t(g_edit)];
        static int when = 0, mods = 0;
        static bool keep = true;
        when = b.when;
        keep = b.keep;
        mods = b.mods;
        m.info("Runs", "The row this key runs, and its page.", [] {
            return g_edit >= 0 && g_edit < int(g_binds.size()) ? describe(g_binds[size_t(g_edit)]) : std::string();
        });
        m.action("Key", "Press this, then the new key, with Ctrl, Alt or Shift held for a combination (Alt+E). Esc cancels.",
                 [] { askKey(g_edit, Binding()); })
            .val([] {
                if (g_waiting && ui::capturingKey()) return std::string(i18n::tr("Press a key..."));
                return g_edit >= 0 && g_edit < int(g_binds.size()) ? keyText(g_binds[size_t(g_edit)]) : std::string();
            });
        m.list("Modifier", &mods, modNames(),
               "Held with the key: the binding only runs with exactly these held, so E and Alt+E can run different rows.",
               [] {
                   if (g_edit < 0 || g_edit >= int(g_binds.size())) return;
                   std::string why;
                   if (keyTaken(g_binds[size_t(g_edit)].vk, mods, g_edit, &why)) {
                       util::notify("%s: pick another", why.c_str());
                       mods = g_binds[size_t(g_edit)].mods;
                       return;
                   }
                   g_binds[size_t(g_edit)].mods = mods;
                   save();
               });
        m.list("When", &when, {kWhenNames[0], kWhenNames[1], kWhenNames[2]},
               "Always, only on foot, or only in a vehicle (any seat). On Foot / In a Vehicle let one key do two things: "
               "bind E to an action in a vehicle and the game keeps its own E on foot.",
               [] {
                   if (g_edit < 0 || g_edit >= int(g_binds.size())) return;
                   g_binds[size_t(g_edit)].when = when;
                   save();
               });
        m.toggle("Keep From Game", &keep,
                 "On: while the binding can run (see When), the game doesn't get this key, so it only runs the row. Off: the "
                 "game gets it too. Needs the layer's keyboard filter (the one that lets WASD through with the menu open): "
                 "where there's none, the game always gets the key.",
                 [] {
                     if (g_edit < 0 || g_edit >= int(g_binds.size())) return;
                     g_binds[size_t(g_edit)].keep = keep;
                     save();
                 });
        m.action("Try It", "Runs the row now, as the key would.", [] {
            if (g_edit < 0 || g_edit >= int(g_binds.size())) return;
            const auto at = locate(g_binds[size_t(g_edit)]);
            if (at.first < 0 || !ui::runRow(at.first, at.second))
                util::notify("%s isn't in the menu now", describe(g_binds[size_t(g_edit)]).c_str());
        });
        m.action("Delete Binding", "Removes this key binding.", [] {
            if (g_edit < 0 || g_edit >= int(g_binds.size())) return;
            util::notify("%s no longer bound", keyText(g_binds[size_t(g_edit)]).c_str());
            g_binds.erase(g_binds.begin() + g_edit);
            g_edit = -1;
            save();
            ui::pop();
        });
    };
    return g_menu;
}

void tick(double) {
    if (g_binds.empty() || ui::isOpen() || ui::textInputActive() || ui::capturingKey()) return;
    const bool vehicle = inVehicle();
    for (size_t i = 0; i < g_binds.size(); ++i) {
        const Binding& b = g_binds[i];
        if ((b.when == OnFoot && vehicle) || (b.when == InVehicle && !vehicle)) continue;
        // Keep From Game: a plain key whenever the binding can run, a combination while its modifiers are held.
        if (b.keep && (b.mods == 0 || ui::modsNow() == b.mods) && !pads::blockKey(b.vk) && !g_keepWarned) {
            g_keepWarned = true;
            util::log("keybinds: no keyboard filter in this layer: Keep From Game can't keep %s from the game",
                      ui::bindKeyName(b.vk).c_str());
        }
        if (!ui::keyPressed(b.vk) || ui::keyMods(b.vk) != b.mods) continue;
        const Binding copy = b;  // running the row can change the bindings (a row of this page can't be bound, but still)
        const auto at = locate(copy);
        util::log("keybinds: %s -> %s%s", keyText(copy).c_str(), describe(copy).c_str(), at.first < 0 ? " (not found)" : "");
        if (at.first < 0) {
            util::notify("%s: %s isn't in the menu now", keyText(copy).c_str(), describe(copy).c_str());
            continue;
        }
        ui::runRow(at.first, at.second);
        break;  // one row a frame: a row can rebuild pages
    }
}

}  // namespace keybinds
