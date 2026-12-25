// The simulator's phone app run (KEROSENE_SIM_PHONE=1): a stand-in for ViceHook's phone calls, and for the painter, which
// keeps the Model it is given. The app is opened as the game opens it and worked with the menu's own keys. Every switch the
// phone can reach is then flipped there and in the menu, and must do the same: the value, and the natives called for it.
#include "kerosene.h"
#include "phoneapp.h"
#include "phoneapp_ui.h"
#include "workshop_harness.h"

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <thread>

std::set<std::string> simCallsSince(double t);  // sim.cpp

namespace {
std::mutex gLock;
phoneapp::Model gModel;          // the last one drawn
uint32_t gTile = 0, gFocused = 0;
BOOL gUp = FALSE;
void (*gSelect)(const char*, const char*, void*) = nullptr;
std::atomic<int> gShowTakes{0};       // ms it takes to put a picture on the phone
std::atomic<bool> gShowing{false};    // and one is on its way
int gShown = 0, gShows = 0, gNames = 0;  // the layer on the phone, how often one was put there, names drawn

BOOL vhAdd(uint32_t id, uint64_t) { gTile = id; return TRUE; }
BOOL vhRemove(uint32_t) { gTile = 0; return TRUE; }
uint32_t vhFocused() { return gFocused; }
BOOL vhShow(int layer) {
    if (const int ms = layer ? gShowTakes.load() : 0) gShowing = true, std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    std::lock_guard<std::mutex> hold(gLock);
    gShown = layer, ++gShows, gShowing = false;
    return TRUE;
}
BOOL vhScreenOpen() { return gUp; }
int vhSubscribe(HMODULE, const char* event, void (*fn)(const char*, const char*, void*), void*) { if (std::string(event) == "phone_select") gSelect = fn; return 1; }
int vhLayerBegin(int) { static int n = 40; return ++n; }
void vhLayerEnd() {}
int vhTexture(const uint32_t*, int, int) { static int n = 0; return n++; }
BOOL vhPixels(int, const uint32_t*, int, int) { return TRUE; }
void vhImage(int, float, float, float, float, float) {}

phoneapp::Model model() { std::lock_guard<std::mutex> hold(gLock); return gModel; }
// The painter is a real thread: what it was given last is waited for.
bool shows(const std::function<bool(const phoneapp::Model&)>& ok) {
    for (int i = 0; i < 300; ++i) {
        if (ok(model())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
struct Where { int menu; std::string key; };
struct Flip { bool from = false, to = false, shown = true; std::set<std::string> on, off; };
std::map<std::pair<int, std::string>, Flip> gPhone;

int indexOf(int menu, const std::string& key, ui::Type type) {
    const auto& items = ui::get(menu).items;
    for (size_t i = 0; i < items.size(); ++i) if (items[i].key == key && items[i].type == type) return int(i);
    return -1;
}
// Kerosene looks at the game all the time, on timers of its own: only calls that change something tell what a press does.
bool looks(const std::string& call) {
    const size_t at = call[0] == '_';
    for (const char* w : {"GET_", "IS_", "HAS_", "DOES_", "VI_GET_", "VI_IS_", "0x", "INVENTORY_GET", "ARE_"}) if (call.compare(at, strlen(w), w) == 0) return true;
    return false;
}
// What a press makes Kerosene change in the game, that it wasn't changing just before.
std::set<std::string> effects(WsHarness& h, const std::function<void()>& press) {
    double t = util::now();
    h.frames(90);
    const std::set<std::string> before = simCallsSince(t);
    t = util::now();
    press();
    h.frames(45);
    std::set<std::string> out;
    for (const std::string& s : simCallsSince(t)) if (!before.count(s) && !looks(s)) out.insert(s);
    return out;
}
}  // namespace

namespace phoneapp {
struct Screen::Painter { uint32_t px[1] = {}; };
Screen::Screen(std::wstring, std::wstring) : p(new Painter) {}
Screen::~Screen() = default;
const uint32_t* Screen::draw(const Model& m, double) { std::lock_guard<std::mutex> hold(gLock); gModel = m; return p->px; }
const uint32_t* Screen::drawName(const Model&) { std::lock_guard<std::mutex> hold(gLock); ++gNames; return p->px; }
bool Screen::moving() const { return false; }
std::string Screen::error() const { return {}; }
}  // namespace phoneapp

bool phoneTest(WsHarness& h) {
    auto& x = simVhExports();
    x["phoneAppAdd"] = (FARPROC)(void*)&vhAdd, x["phoneAppRemove"] = (FARPROC)(void*)&vhRemove, x["phoneFocusedApp"] = (FARPROC)(void*)&vhFocused;
    x["phoneScreenShow"] = (FARPROC)(void*)&vhShow, x["phoneScreenOpen"] = (FARPROC)(void*)&vhScreenOpen, x["eventSubscribe"] = (FARPROC)(void*)&vhSubscribe;
    x["layerBegin"] = (FARPROC)(void*)&vhLayerBegin, x["layerEnd"] = (FARPROC)(void*)&vhLayerEnd, x["createTextureFromPixels"] = (FARPROC)(void*)&vhTexture;
    x["setTexturePixels"] = (FARPROC)(void*)&vhPixels, x["drawImage"] = (FARPROC)(void*)&vhImage;
    h.attach();
    printf("== the phone app\n");
    h.check(gTile != 0 && gSelect, "its tile is added, and it hears the phone");
    const auto openApp = [&] {
        gUp = TRUE, gFocused = gTile;
        h.frames(3);
        gSelect("phone_select", util::fmt("{\"focused\":%u,\"item\":%u}", gTile, 0xE15DE0A1u).c_str(), nullptr);
        h.frames(10);
        return ui::phoneNavOn();
    };
    h.check(openApp() && !ui::isOpen(), "choosing the tile opens it, the menu stays closed");
    h.check(shows([](const phoneapp::Model& m) { return m.home && m.total > 5 && m.quickAt == 0; }), "the first page is drawn, on its first quick tile");
    const int home = ui::currentMenu();

    // Two switches do more the first time they're used (a weather picked, the cameras tried): that is over with here.
    for (int id = 0; id < ui::menuCount(); ++id)
        for (const char* key : {"Keep This Weather", "Ghost Observer Mode"})
            if (const int i = indexOf(id, key, ui::Type::Toggle); i >= 0) ui::runRow(id, i), h.frames(200), ui::runRow(id, i), h.frames(200);

    printf("-- the quick tiles\n");
    static const struct { const char *label, *page, *key; ui::Type type; int right, down; } kQuick[] = {
        {"God Mode", "Player", "God Mode", ui::Type::Toggle, 0, 0}, {"Never Wanted", "Wanted Level", "Never Wanted", ui::Type::Toggle, 1, 0},
        {"Infinite Ammo", "Ammo", "Infinite Ammo", ui::Type::Toggle, 0, 1}, {"Indestructible", "Protection & Repair", "Indestructible", ui::Type::Toggle, 1, 1},
        {"Heal", "Player", "Heal & Restore Vitals", ui::Type::Action, 0, 2}, {"Lose cops", "Wanted Level", "Clear Wanted Level", ui::Type::Action, 1, 2},
        {"Fix car", "Vehicle", "Instant Repair", ui::Type::Action, 2, 2}, {"Waypoint", "Teleport", "Teleport to Waypoint", ui::Type::Action, 3, 2}};
    h.vehicle(true), h.wanted(3);
    h.frames(30);
    for (int i = 0; i < 8; ++i) {
        const auto& q = kQuick[i];
        for (int k = 0; k < 6; ++k) h.tap(VK_UP);
        for (int k = 0; k < 4; ++k) h.tap(VK_LEFT);
        for (int k = 0; k < q.down; ++k) h.tap(VK_DOWN);
        for (int k = 0; k < q.right; ++k) h.tap(VK_RIGHT);
        h.frames(8);
        int menu = -1;
        for (int id = 0; id < ui::menuCount() && menu < 0; ++id) if (ui::get(id).title == q.page && indexOf(id, q.key, q.type) >= 0) menu = id;
        const bool there = shows([&](const phoneapp::Model& m) { return m.quickAt == i && m.quick[i].there && m.quick[i].label == util::toWide(q.label); });
        h.check(there && menu >= 0, util::fmt("%s: there, with the focus, and the menu has it on %s", q.label, q.page));
        if (!there || menu < 0) continue;
        if (q.type == ui::Type::Toggle) {
            bool* b = ui::get(menu).items[size_t(indexOf(menu, q.key, q.type))].b;
            const bool was = *b;
            auto fx = effects(h, [&] { h.tap(VK_RETURN); });
            const bool on = *b != was, drawn = shows([&](const phoneapp::Model& m) { return m.quick[i].on == !was; });
            // the menu's own row, flipped there, shows on the phone
            ui::runRow(menu, indexOf(menu, q.key, q.type));
            h.frames(10);
            const bool back = *b == was && shows([&](const phoneapp::Model& m) { return m.quick[i].on == was; });
            std::string said;
            for (const auto& s : fx) if (said.size() < 90) said += (said.empty() ? "" : ", ") + s;
            h.check(on && drawn && back, util::fmt("%s: the phone flips the menu's switch, the menu flips the phone's [%s]", q.label, said.c_str()));
        } else {
            auto phone = effects(h, [&] { h.tap(VK_RETURN); });
            h.frames(900);  // Lose Cops watches for the stars coming back for a while
            h.wanted(3), h.frames(30);
            auto menuDid = effects(h, [&] { ui::runRow(menu, indexOf(menu, q.key, q.type)); });
            h.wanted(3), h.frames(30);
            std::string said;
            for (const auto& s : phone) if (said.size() < 90) said += (said.empty() ? "" : ", ") + s;
            for (const auto& s : phone) if (!menuDid.count(s)) printf("        only the phone: %s\n", s.c_str());
            for (const auto& s : menuDid) if (!phone.count(s)) printf("        only the menu: %s\n", s.c_str());
            h.check(phone == menuDid, util::fmt("%s: does on the phone what it does in the menu [%s]", q.label, said.c_str()));
        }
    }

    printf("-- every switch on the pages\n");
    std::set<int> seen{home};
    int pages = 0, dead = 0, rebuilt = 0, gone = 0, odd = 0, stuck = 0;
    std::vector<std::string> closed;
    std::vector<int> path;
    // Down to row `want` of the page (its place on the page), with the keys.
    const auto go = [&](int menu, int want) {
        for (int n = 0; n < 400 && ui::phoneNavOn() && ui::currentMenu() == menu; ++n) {
            if (ui::selected() == want && (menu != home || model().quickAt < 0)) return true;
            h.tap(VK_DOWN);
            if (menu == home) h.frames(7), shows([&](const phoneapp::Model& m) { return m.home; });
        }
        return false;
    };
    std::function<void(int)> walk = [&](int menu) {
        ++pages;
        std::vector<Where> rows;
        for (const auto& it : ui::get(menu).items) rows.push_back({menu, it.key});
        const bool longList = rows.size() > 90;
        // What the page shows, against what the menu's has: the rows that are no use on the phone, and no other, are left out.
        int left = 0;
        for (const auto& it : ui::get(menu).items)
            left += it.type == ui::Type::Toggle ? it.key == "Invisible" || it.key == "Noclip" : it.key == "Noclip Speed" || it.key == "Noclip Transparency" || it.key == "Noclip Hotkey" || it.key == "Noclip Faster Hotkey" || it.key == "Noclip Slower Hotkey";
        gone += left;
        if (!shows([&](const phoneapp::Model& m) {
                if (m.total != int(rows.size()) - left) return false;
                for (const auto& row : m.rows) if (row.kind == phoneapp::RowKind::Switch && (row.label == L"Invisible" || row.label == L"Noclip")) return false;
                return true;
            })) ++odd, printf("    %s: %d rows, the phone has %d\n", ui::get(menu).title.c_str(), int(rows.size()) - left, model().total);
        for (size_t r = 0; r < rows.size() && !longList; ++r) {
            if (r >= ui::get(menu).items.size()) break;
            const ui::Item it = ui::get(menu).items[r];
            const bool hidden = it.key == "Invisible" || it.key == "Noclip" || it.key == "Hide From Capture";  // the last one closes the app: below
            if (it.type == ui::Type::Toggle && !hidden && it.b && !gPhone.count({menu, it.key})) {
                if (!go(menu, int(r))) { printf("    can't reach %s > %s\n", ui::get(menu).title.c_str(), it.key.c_str()); ++dead; return; }
                bool* b = it.b;
                Flip f;
                f.from = *b;
                f.on = effects(h, [&] { h.tap(VK_RETURN); });
                f.to = *b;
                const auto& now = ui::get(menu).items;
                const bool moved = size_t(ui::selected()) >= now.size() || now[size_t(ui::selected())].key != it.key;
                if (ui::phoneNavOn() && ui::currentMenu() == menu && moved) {  // it lists more rows above itself: another row is under the focus now, as in the menu
                    *b = f.from;
                    ui::refresh();
                    ++rebuilt;
                } else if (ui::phoneNavOn()) {
                    f.shown = shows([&](const phoneapp::Model& m) { const int at = m.at - m.first; return at >= 0 && at < int(m.rows.size()) && m.rows[size_t(at)].on == f.to; });
                    f.off = effects(h, [&] { h.tap(VK_RETURN); });
                    const bool drawn = shows([&](const phoneapp::Model& m) { const int at = m.at - m.first; return at >= 0 && at < int(m.rows.size()) && m.rows[size_t(at)].on == f.from; });
                    if (*b != f.from || !drawn) { ++stuck; printf("    doesn't go back: %s > %s\n", ui::get(menu).title.c_str(), it.key.c_str()); *b = f.from; }
                }
                gPhone[{menu, it.key}] = f;
                if (!ui::phoneNavOn() || ui::currentMenu() != menu) { closed.push_back(ui::get(menu).title + " > " + it.key); return; }
            } else if (it.type == ui::Type::Link && it.target >= 0 && !seen.count(it.target) && path.size() < 4 && it.key != "Search All" && it.key != "Workshop") {
                seen.insert(it.target);
                if (!go(menu, int(r))) { ++dead; return; }
                h.tap(VK_RETURN); h.frames(10);
                if (!ui::phoneNavOn()) return;
                if (ui::currentMenu() == menu) continue;
                const int in = ui::currentMenu();
                path.push_back(menu);
                walk(in);
                path.pop_back();
                for (int n = 0; n < 4 && ui::phoneNavOn() && ui::currentMenu() != menu; ++n) { h.tap(VK_BACK); h.frames(3); }
                if (ui::currentMenu() != menu) return;
            }
        }
    };
    for (int k = 0; k < 6; ++k) h.tap(VK_UP);
    walk(home);
    h.check(pages > 40 && gPhone.size() > 100, util::fmt("walked %d pages with the phone's keys, %d switches flipped", pages, int(gPhone.size())));
    h.check(!dead, util::fmt("every row is reached (%d not)", dead));
    h.check(!stuck, util::fmt("a second press puts each switch back (%d not)", stuck));
    h.check(!odd && gone == 7, util::fmt("each page has the menu's rows, without Invisible and the six Noclip rows (%d left out, %d pages differ)", gone, odd));
    for (const auto& s : closed) printf("    left the app: %s\n", s.c_str());
    printf("    %d switches rebuilt their page\n", rebuilt);
    int got = -1;  // the hotkey being set
    {
        // What has the keys first: a text box, then Key Bindings' picking.
        for (int n = 0; n < 8 && ui::phoneDepth() > 1; ++n) h.tap(VK_BACK), h.frames(3);
        int player = -1;
        for (int id = 0; id < ui::menuCount(); ++id) if (ui::get(id).title == "Player" && indexOf(id, "God Mode", ui::Type::Toggle) >= 0) player = id;
        ui::push(player);
        h.frames(5);
        const int god = indexOf(player, "God Mode", ui::Type::Toggle);
        ui::select(god);
        bool* b = ui::get(player).items[size_t(god)].b;
        const bool was = *b;
        std::string typed;
        ui::textInput("A name", "", [&](const std::string& v) { typed = v; });
        h.frames(5);
        h.tap('A'), h.tap('B'), h.tap(VK_LEFT), h.frames(10);
        h.check(shows([](const phoneapp::Model& m) { return m.typed.size() == 2 && m.typedAt == 1; }), "a text box shows on the phone, with its caret");
        h.tap(VK_RETURN), h.frames(5);
        h.check(typed.size() == 2 && *b == was, "the Enter that ends it isn't one for the row under it");
        int menu = -1, index = -1;
        ui::pickRow([&](int m, int i) { menu = m, index = i; });
        h.frames(2), h.tap(VK_RETURN), h.frames(5);
        h.check(menu == player && index == god && *b == was, "Key Bindings: Enter picks the row and doesn't run it");
        const int link = indexOf(player, "Movement", ui::Type::Link);
        ui::select(link);
        ui::pickRow([&](int m, int i) { menu = m, index = i; });
        h.frames(2), h.tap(VK_RIGHT), h.frames(5);
        h.check(index == link && ui::currentMenu() == player, "and Right picks a link's page");
        const int movement = ui::get(player).items[size_t(link)].target;
        const int hidden = indexOf(movement, "Noclip", ui::Type::Toggle), shown = phoneapp::shownRow(movement, hidden);
        h.check(hidden >= 0 && shown >= 0 && shown != hidden && ui::get(movement).items[size_t(shown)].key.rfind("Noclip", 0) != 0, "a row the phone leaves out is never the one picked");
        // Search All: Down goes from row to row as the phone shows them, and the title is the text box.
        int search = -1;
        for (int id = 0; id < ui::menuCount(); ++id) if (indexOf(id, "Search", ui::Type::Action) >= 0 && ui::get(id).search) search = id;
        if (search < 0) for (int id = 0; id < ui::menuCount(); ++id) if (ui::get(id).search) search = id;
        ui::push(search);
        h.frames(5);
        if (!ui::textInputLiveActive()) ui::select(0), h.tap(VK_RETURN), h.frames(3);
        for (char c : std::string("INVISIBLE")) h.tap(c);
        h.frames(10);
        const bool typing = ui::textInputLiveActive();
        h.check(typing && shows([](const phoneapp::Model& m) { return m.title == L"invisible|"; }), "Search All shows what you type, with its caret");
        int steps = 0, stood = 0;
        for (int at = phoneapp::shownRow(search, ui::selected()), n = 0; n < 6; ++n) {
            const int next = phoneapp::shownRow(search, at, 1);
            h.tap(VK_DOWN), h.frames(2);
            if (next != at) ++steps, stood += ui::selected() != next;
            at = next;
        }
        h.check(steps > 0 && !stood, util::fmt("and Down moves to the next row shown (%d of %d)", steps - stood, steps));
        if (ui::textInputActive()) ui::textInputStop();
        ui::pickRow([&](int, int) {});
        got = -1;
        ui::captureKey([&](int vk) { got = vk; });
    }
    h.frames(3);
    const BOOL phone = gUp;
    const bool setting = ui::capturingKey();
    gUp = FALSE;
    h.frames(3);
    h.check(setting && got == 0 && !ui::capturingKey() && !ui::phoneNavOn(), "the phone going away cancels a hotkey being set");
    gUp = phone;
    h.frames(3);
    openApp();
    ui::pickRow([&](int, int) {});
    const bool left = ui::phoneNavOn();
    for (int n = 0; n < 8 && ui::phoneNavOn(); ++n) { h.tap(VK_BACK); h.frames(3); }
    h.check(left && !ui::phoneNavOn(), "Back leaves it");
    h.check(!ui::pickingRow(), "and a binding being picked is cancelled");
    {
        using namespace std::chrono;
        const auto count = [](int& n) { std::lock_guard<std::mutex> hold(gLock); return n; };
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(1200));  // the name's three times more are over
        const int shows = count(gShows);
        std::this_thread::sleep_for(milliseconds(700));
        h.check(count(gNames) > 0 && count(gShows) == shows, "its name is under the tile, and isn't put there for ever");
        gFocused = 1;
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(50));
        // Another mod's app opens while our name is up: its screen isn't taken off with ours.
        gFocused = gTile;
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(1200));
        const int before = count(gShows), ours = count(gShown);
        const HANDLE other = CreateEventW(nullptr, TRUE, TRUE, (L"Local\\ViceHook.PhoneApp.Open." + std::to_wstring(GetCurrentProcessId())).c_str());
        h.frames(10);
        std::this_thread::sleep_for(milliseconds(700));
        h.check(ours != 0 && count(gShows) == before, "another mod's app opening over our name keeps its screen");
        const int names = count(gNames);
        h.frames(10);
        std::this_thread::sleep_for(milliseconds(300));
        h.check(count(gNames) == names, "with another mod's app open the focus on our tile shows no name");
        h.check(!openApp(), "and choosing it doesn't open ours over it");
        CloseHandle(other);
        h.check(openApp(), "with that one closed it opens");
        const HANDLE seen = OpenEventW(SYNCHRONIZE, FALSE, simEvents().empty() ? L"" : simEvents().begin()->first.c_str());
        h.check(seen != nullptr, "and the others can tell that it's open");
        CloseHandle(seen);
        h.tap(VK_BACK), h.frames(5);
        h.check(!ui::phoneNavOn() && simEvents().empty(), "and closed again");

        ui::settings.cleanMode = true;
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(50));
        h.check(count(gShown) == 0, "Clean Recording Mode: no name");
        ui::settings.cleanMode = false;
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(50));
        h.check(count(gShown) != 0, "and it's back after it");

        // The phone is in the game's picture, so Hide From Capture closes the app.
        openApp();
        ui::hideFromCapture(true);
        h.frames(5);
        std::this_thread::sleep_for(milliseconds(50));
        h.check(!ui::phoneNavOn() && count(gShown) == 0 && simEvents().empty(), "Hide From Capture closes the app, and its name goes too");
        h.check(!openApp(), "and it doesn't open while that is on");
        ui::hideFromCapture(false);
        h.check(openApp(), "with it off again it opens");
        h.tap(VK_BACK), h.frames(5);

        // A key binding on a key the phone app uses.
        const std::wstring ini = util::dataDir() + L"settings.ini";
        std::string was;
        for (const std::string& line : util::readLines(ini)) was += line + "\n";
        util::writeFile(ini, "keybind.1=G|none|0|1|Player|God Mode\n");
        keybinds::load();
        int player = -1;
        for (int id = 0; id < ui::menuCount(); ++id) if (ui::get(id).title == "Player" && indexOf(id, "God Mode", ui::Type::Toggle) >= 0) player = id;
        bool* god = ui::get(player).items[size_t(indexOf(player, "God Mode", ui::Type::Toggle))].b;
        const bool start = *god;
        h.tap('G'), h.frames(3);
        const bool ran = *god != start;
        *god = start;
        openApp();
        h.tap('G'), h.frames(3);
        h.check(ran && *god == start && ui::phoneNavOn(), "key bindings wait while the phone app is open, as with the menu");
        util::writeFile(ini, was);
        keybinds::load();

        // Rows run by something else (Key Bindings > Try It) stay on the phone when they need a page or a text box.
        ui::Menu& page = ui::get(player);
        page.items.emplace_back();
        page.items.back().type = ui::Type::Action, page.items.back().key = page.items.back().label = "Ask";
        page.items.back().fn = [] { ui::textInput("Name", "", [](const std::string&) {}); };
        ui::runRow(player, int(page.items.size()) - 1);
        h.frames(3);
        h.check(ui::textInputActive() && ui::phoneNavOn() && !ui::isOpen(), "a row that asks for a name asks on the phone");
        ui::textInputStop();
        page.items.pop_back();
        const int link = indexOf(0, "Player", ui::Type::Link);
        ui::runRow(0, link);
        h.frames(3);
        h.check(ui::phoneNavOn() && !ui::isOpen() && ui::currentMenu() == ui::get(0).items[size_t(link)].target, "and a link opens its page there");

        int search = -1;
        for (int id = 0; id < ui::menuCount(); ++id) if (ui::get(id).search) search = id;
        ui::push(search);
        h.frames(5);
        if (!ui::textInputLiveActive()) ui::select(0), h.tap(VK_RETURN), h.frames(3);
        const bool typing = ui::textInputLiveActive();
        h.tap(ui::hotkey(ui::Hotkey::Menu)), h.frames(5);
        h.check(typing && !ui::phoneNavOn() && !ui::isOpen(), "the menu key closes Search All on the phone at the first press");
    }
    gUp = FALSE, gFocused = 0;
    h.frames(120);

    int same = 0, flipped = 0, acted = 0;
    for (auto& [at, f] : gPhone) {
        const int i = indexOf(at.first, at.second, ui::Type::Toggle);
        const std::string name = ui::get(at.first).title + " > " + at.second;
        if (i < 0) { printf("    gone: %s\n", name.c_str()); continue; }
        bool* b = ui::get(at.first).items[size_t(i)].b;
        *b = f.from;
        std::set<std::string> on;
        bool to = f.from;
        for (int n = 0; n < 5 && (!n || on != f.on); ++n) {  // again: what Earthquake pushes and when a car is fired is left to chance
            on = effects(h, [&] { ui::runRow(at.first, i); });
            to = *b;
            if (to != f.from) ui::runRow(at.first, i);
            h.frames(45);
        }
        flipped += f.to != f.from, acted += !f.on.empty();
        const bool ok = to == f.to && on == f.on && f.shown;
        same += ok;
        if (ok) continue;
        printf("    %s: phone %d->%d, menu %d->%d%s\n", name.c_str(), f.from, f.to, f.from, to, f.shown ? "" : ", not shown");
        for (const auto& s : f.on) if (!on.count(s)) printf("        only the phone: %s\n", s.c_str());
        for (const auto& s : on) if (!f.on.count(s)) printf("        only the menu: %s\n", s.c_str());
    }
    printf("    %d switches: %d changed, %d asked something of the game at once\n", int(gPhone.size()), flipped, acted);
    h.check(same == int(gPhone.size()), util::fmt("each does the same as in the menu (%d of %d)", same, int(gPhone.size())));
    openApp();
    // The unload handler may not wait: not even for a picture on its way to the phone.
    gShowTakes = 400;
    for (int i = 0; i < 2000 && !gShowing; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const bool onItsWay = gShowing;
    double took = 0;
    {
        using namespace std::chrono;
        const auto t = steady_clock::now();
        phoneapp::stop();
        took = duration<double>(steady_clock::now() - t).count();
    }
    gShowTakes = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    h.check(onItsWay && took < 0.1, util::fmt("unloading doesn't wait for the painter (%.0f ms)", took * 1000));
    { std::lock_guard<std::mutex> hold(gLock); h.check(!gTile && gShown == 0 && !ui::phoneNavOn() && simEvents().empty(), "Unload Kerosene: the tile, the picture and the keys go"); }
    return true;
}
