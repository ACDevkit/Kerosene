// Kerosene - Category Customization (0.15.6): Settings > Appearance > Category Customization. The Main Menu's categories moved
// or hidden, an icon before each one's name, and what the rows that open a page end with, on every page.
//
// main.cpp makes the Main Menu's rows as always, then arrange() puts them in your order, the hidden ones last. Hidden rows stay
// on the page (ui::Menu::shown leaves them out when it's drawn and moved through), so what finds a row by its name still does:
// Favorites, Key Bindings and Search All reach a hidden category's pages. Settings can't be hidden: it's the way back here.
//
// The icons are drawn by ui.cpp from ui::iconLook. Kept in settings.ini, only what differs from the usual menu (settings.cpp
// keeps keys it doesn't own):
//   main_menu_order=<category>|<category>|...     main_menu_hidden=<category>|...
//   category_icons=1   category_icon_type=theme or text   category_icon_text=<characters>   category_icon_size=<percent>
//   end_icon_type=theme or text   end_icon_text=<characters>
// The rules (order, file names, which characters are kept) are in home_layout.h, tested by tests/home_layout_test.cpp. UI fiber.
#include "kerosene.h"

#include <set>

namespace homemenu {
namespace {
constexpr const char* kAlways = "Settings";
constexpr const char* kTypes[] = {"default", "theme", "text"};  // by ui::IconLook::Type
constexpr const char* kMine[] = {"main_menu_", "category_icon", "end_icon"};  // every key kept here starts with one of these

std::vector<std::string> g_order;  // every category known, in your order (empty: the usual one)
std::set<std::string> g_hidden;
std::vector<std::string> g_usual;  // the Main Menu's rows as main.cpp made them last
int g_menu = -1, g_orderMenu = -1, g_itemMenu = -1;
std::string g_edit;                // the category the last page shows
bool g_show = true;                // its switch
double g_resetAskedAt = -1;        // Reset: pressed once at this time (a second press within 3 s resets)

std::wstring path() { return util::dataDir() + L"settings.ini"; }
bool hidden(const std::string& key) { return key != kAlways && g_hidden.count(key) != 0; }

void save() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> others;
    for (auto& kv : ini.kv)
        if (std::none_of(std::begin(kMine), std::end(kMine), [&](const char* p) { return kv.first.rfind(p, 0) == 0; })) others.push_back(kv);
    ini.kv = std::move(others);
    auto put = [&](const char* key, const std::string& v) { if (!v.empty()) ini.set(key, v); };
    auto join = [](const auto& list) {
        std::string out;
        for (const std::string& k : list) out += (out.empty() ? "" : "|") + k;
        return out;
    };
    const ui::IconLook& look = ui::iconLook;
    put("main_menu_order", join(g_order));
    put("main_menu_hidden", join(g_hidden));
    put("category_icons", look.on ? "1" : "");
    put("category_icon_type", look.type ? kTypes[look.type] : "");
    put("category_icon_text", look.text);
    put("category_icon_size", look.size != 100 ? std::to_string(look.size) : "");
    put("end_icon_type", look.endType ? kTypes[look.endType] : "");
    put("end_icon_text", look.endText);
    ini.saveSoon(path(), "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // its own header back; it keeps these keys (it keeps keys it doesn't own)
}
void load() {
    util::Ini ini;
    ini.load(path());
    auto names = [&](const char* key) {
        std::vector<std::string> out;
        for (const std::string& k : util::split(ini.get(key), '|'))
            if (!util::trim(k).empty()) out.push_back(util::trim(k));
        return out;
    };
    auto type = [&](const char* key) {
        const std::string v = util::lower(ini.get(key));
        for (int i = 0; i < 3; ++i) if (v == kTypes[i]) return i;
        return 0;
    };
    g_order = names("main_menu_order");
    const std::vector<std::string> off = names("main_menu_hidden");
    g_hidden = std::set<std::string>(off.begin(), off.end());
    ui::IconLook look;
    look.on = ini.geti("category_icons", 0) != 0;
    look.type = type("category_icon_type");
    look.text = homelayout::cleanChars(ini.get("category_icon_text"));
    look.size = std::clamp(int(ini.geti("category_icon_size", 100)), int(ui::IconLook::kMinSize), int(ui::IconLook::kMaxSize));
    look.endType = type("end_icon_type");
    look.endText = homelayout::cleanChars(ini.get("end_icon_text"));
    ui::iconLook = look;
}

// The categories in the menu now, in your order.
std::vector<std::string> categories() {
    std::vector<std::string> out;
    for (const std::string& k : homelayout::merge(g_order, g_usual))
        if (std::find(g_usual.begin(), g_usual.end(), k) != g_usual.end()) out.push_back(k);
    return out;
}
// `key` moved to the place of the category at `to` in categories().
bool move(const std::string& key, int to) {
    const std::vector<std::string> now = categories();
    if (to < 0 || to >= int(now.size())) return false;
    std::vector<std::string> order = homelayout::merge(g_order, g_usual);
    if (!homelayout::moveTo(order, key, now[size_t(to)])) return false;
    g_order = std::move(order);
    save();
    return true;
}
int placeOf(const std::string& key) {
    const std::vector<std::string> now = categories();
    return int(std::find(now.begin(), now.end(), key) - now.begin());
}

// Order & Priority
void buildOrder(ui::Menu& m) {
    ui::rebuildMenu(0);  // the categories there are now (Addons comes and goes)
    for (const std::string& key : categories())
        m.link(key, g_itemMenu, "Press Enter to show, hide or move it. Shift+Up / Shift+Down moves it from here.", [key] { g_edit = key; })
            .val([key] { return i18n::tr(key == kAlways ? "Always shown" : hidden(key) ? "Hidden" : "Shown"); });
}
// One category
void buildItem(ui::Menu& m) {
    const std::string key = g_edit;
    if (key.empty()) return;
    m.title = i18n::tr(key);
    if (key == kAlways) {
        m.info("Show", "Settings always shows, so you can get back here.", [] { return i18n::tr("Always shown"); });
    } else {
        g_show = !hidden(key);
        m.toggle("Show", &g_show, "Off: it's not on the main menu. You can still reach it from Search All, Favorites and Key Bindings.", [key] {
            if (g_show) g_hidden.erase(key);
            else g_hidden.insert(key);
            save();
        });
    }
    m.action("Move Up", "Moves it up one place.", [key] { move(key, placeOf(key) - 1); })
        .val([key] { return util::fmt("%d / %d", placeOf(key) + 1, int(categories().size())); });
    m.action("Move Down", "Moves it down one place.", [key] { move(key, placeOf(key) + 1); });
    m.action("Move to Top", "Puts it first on the main menu.", [key] { move(key, 0); });
    m.action("Move to Bottom", "Puts it last on the main menu.", [key] { move(key, int(categories().size()) - 1); });
}

void changed() {
    save();
    ui::refresh();  // the row to type in comes and goes
}
// The row to type in, under a type that's set to Character.
void typeRow(ui::Menu& m, const char* label, const char* prompt, std::string* text) {
    m.action(label, "Type up to 3 characters. | and = can't be used, and some symbols may not show.", [prompt, text] {
        ui::textInput(prompt, *text, [text](const std::string& typed) {
            *text = homelayout::cleanChars(typed);
            changed();
        });
    })
        .val([text] { return *text; });
}
void buildCustomization(ui::Menu& m) {
    ui::IconLook& look = ui::iconLook;
    const std::vector<std::string> types{"Default", "Theme", "Character"};
    m.link("Order & Priority", g_orderMenu, "Choose which categories show on the main menu, and in what order.");
    m.toggle("Category Icons", &look.on, "Shows a small icon before each category's name.", save);
    m.list("Icon Type", &look.type, types, "Default: Kerosene's icons. Theme: your theme's icons, if it has them. Character: text you type.", changed);
    if (look.type == ui::IconLook::Character) typeRow(m, "Icon Text...", "Text before each category (up to 3 characters):", &look.text);
    m.integer("Icon Size", &look.size, ui::IconLook::kMinSize, ui::IconLook::kMaxSize, 5, "%d%%", "How big the category icons are.", save);
    m.list("End Icon Type", &look.endType, types, "What's at the end of every row that opens a page. Default: >. Theme: your theme's end icon, "
           "if it has one. Character: text you type.", changed);
    if (look.endType == ui::IconLook::Character) typeRow(m, "End Icon Text...", "Text at the end of rows (up to 3 characters):", &look.endText);
    m.action("Reset Category Customization", "Puts everything on this page back to normal. Press twice.", [] {
        const double now = util::now();
        if (g_resetAskedAt < 0 || now - g_resetAskedAt > 3.0) {
            g_resetAskedAt = now;
            return util::notify("Press it again to put the categories and icons back to normal");
        }
        g_resetAskedAt = -1;
        g_order.clear();
        g_hidden.clear();
        ui::iconLook = ui::IconLook{};
        changed();
        util::notify("Categories and icons are back to normal");
    });
}
}  // namespace

void arrange(ui::Menu& m) {
    g_usual.clear();
    for (const ui::Item& it : m.items) g_usual.push_back(it.key);
    std::vector<ui::Item> shown, off;
    for (const std::string& key : categories()) {
        const auto it = std::find_if(m.items.begin(), m.items.end(), [&](const ui::Item& i) { return i.key == key; });
        if (it == m.items.end()) continue;
        it->icon = homelayout::slug(key);
        (hidden(key) ? off : shown).push_back(std::move(*it));
    }
    m.shown = int(shown.size());
    m.items = std::move(shown);
    for (ui::Item& it : off) m.items.push_back(std::move(it));
}

int buildMenu() {
    load();
    g_menu = ui::create("Category Customization", "category_customization");
    g_orderMenu = ui::create("Order & Priority", "category_order");
    g_itemMenu = ui::create("Category", "category_item");
    for (const int id : {g_menu, g_orderMenu, g_itemMenu}) ui::get(id).remember = false;  // kept by save()
    for (const int id : {g_orderMenu, g_itemMenu}) ui::get(id).copies = true;  // named after the real categories: never favorited or searched as if they were
    ui::get(g_itemMenu).bindable = false;  // one page for every category: its rows act on the one opened last
    ui::get(g_menu).rebuild = buildCustomization;
    ui::get(g_orderMenu).rebuild = buildOrder;
    ui::get(g_itemMenu).rebuild = buildItem;
    ui::get(g_orderMenu).reorder = [](int from, int to) {
        const std::vector<std::string> now = categories();
        if (from < 0 || from >= int(now.size()) || !move(now[size_t(from)], to)) return false;
        ui::refresh();
        return true;
    };
    return g_menu;
}
}  // namespace homemenu
