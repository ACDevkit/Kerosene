// Kerosene - the phone app. See phoneapp.h.
//
// ViceHook puts the tile on the phone's home screen (phoneAppAdd), says when it's chosen (the phone_select event) and draws
// a picture over the phone's screen (phoneScreenShow). The pages are the menu's own, walked with ui::phoneNav, so every row
// does what it does in the menu and shows the same value. A thread of its own draws the pictures; the UI fiber only fills
// in a Model.
#include "kerosene.h"
#include "phoneapp.h"
#include "phoneapp_ui.h"

#include <objbase.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

extern HMODULE g_module;  // main.cpp

namespace phoneapp {
namespace {

constexpr uint32_t kChosen = 0xE15DE0A1;               // phone_select's item when a home tile is chosen
constexpr uint64_t kIcon = 0x7F76BAFA77B67264ull;      // APP_ICON_DEFAULT, a placeholder no app of the game's shows
// Kerosene's K in the placeholder's place, in memory only: where the picture is in ttdb_ui.ttpf of build 1.0.2.1 (its size
// there, and with the room after it: the game may ask for either).
constexpr uint64_t kTileAt = 419537408;
constexpr uint32_t kTileStored[] = {11708, 12288};
const unsigned char kTilePicture[16384] = {
#include "phoneapp_tile.inc"
};
uint32_t appId() { static const uint32_t id = util::joaat("kerosene_phone_app"); return id; }

// Looked up at run time: an older ViceHook has no phone apps, and Kerosene still loads on it.
struct Hook {
    BOOL (*add)(uint32_t, uint64_t) = nullptr;
    BOOL (*remove)(uint32_t) = nullptr;
    uint32_t (*focused)() = nullptr;
    BOOL (*show)(int) = nullptr;
    BOOL (*screenOpen)() = nullptr;
    int (*subscribe)(HMODULE, const char*, void (*)(const char*, const char*, void*), void*) = nullptr;
    int (*layerBegin)(int) = nullptr;
    void (*layerEnd)() = nullptr;
    int (*texture)(const uint32_t*, int, int) = nullptr;
    BOOL (*setPixels)(int, const uint32_t*, int, int) = nullptr;
    void (*image)(int, float, float, float, float, float) = nullptr;
} hook;

enum class Show : uint8_t { Nothing, Yield, Name, App };  // Yield: another mod's app has the phone, so nothing is put there or taken off
struct Shared {                          // with the painter
    std::mutex lock;
    std::condition_variable wake;
    Show want = Show::Nothing;
    bool fresh = false;                  // the model changed
    Model model;
    std::string error;
    std::wstring folder;
} g;
// Not under the lock: stop() runs in ViceHook's unload handler, which must not wait for the painter.
std::atomic<bool> g_quit{false}, g_up{false};  // g_up: a picture of ours is on the phone
enum Putting { Idle, Busy, Over };
std::atomic<unsigned> g_cleared{0};      // see cleared() in phoneapp.h
std::atomic<int> g_putting{Idle};        // whether the painter is in phoneScreenShow; Over: nothing more of ours goes there

int g_state = 0;                         // 0 not started, 1 running, -1 can't run here
bool g_chosen = false, g_open = false, g_linger = false;
double g_modelAt = 0;
int g_quickAt = 0;                       // the quick tile with the focus on the first page, -1: its rows have it
struct QuickRow {
    const char *page, *key;              // the page's English title and the row's key
    ui::Type type;
    const char* label;
    Icon icon;
    int menu = -1;
    double pressedUntil = 0;
};
QuickRow g_quick[kSwitches + kButtons] = {
    {"Player", "God Mode", ui::Type::Toggle, "God Mode", Icon::Shield},
    {"Wanted Level", "Never Wanted", ui::Type::Toggle, "Never Wanted", Icon::Wanted},
    {"Ammo", "Infinite Ammo", ui::Type::Toggle, "Infinite Ammo", Icon::Infinity},
    {"Protection & Repair", "Indestructible", ui::Type::Toggle, "Indestructible", Icon::Vehicle},
    {"Player", "Heal & Restore Vitals", ui::Type::Action, "Heal", Icon::Heal},
    {"Wanted Level", "Clear Wanted Level", ui::Type::Action, "Lose cops", Icon::Clear},
    {"Vehicle", "Instant Repair", ui::Type::Action, "Fix car", Icon::Fix},
    {"Teleport", "Teleport to Waypoint", ui::Type::Action, "Waypoint", Icon::Waypoint},
};

// ---- the painter's thread --------------------------------------------------------------------------------------------
void clear() { hook.show(0), ++g_cleared; }
bool otherInFront();
void put(int layer) {
    int idle = Idle;
    if (!g_putting.compare_exchange_strong(idle, Busy)) return;
    if (layer) hook.show(layer);
    else clear();
    g_up = layer != 0;
    int busy = Busy;
    if (!g_putting.compare_exchange_strong(busy, Idle) && layer && !otherInFront()) clear();  // stop() came meanwhile and left taking it off to this
}
void paint() {
    Screen screen(g.folder + L"banner.png", L"");
    // Two pictures in two layers, shown in turn: ViceHook paints the phone again when the layer changes.
    int textures[2] = {-1, -1}, layers[2] = {0, 0}, turn = 0;
    Show shown = Show::Nothing;
    bool again = false;
    int names = 0;                       // how often the name is still put there again
    for (;;) {
        Show want;
        Model model;
        {
            std::unique_lock<std::mutex> hold(g.lock);
            const auto ready = [&] { return g_quit || g.fresh || g.want != shown; };
            const auto changed = [&] { return g_quit || g.want != shown; };
            constexpr std::chrono::milliseconds kLook{500};  // g_quit is set without the lock, so its wake can be missed
            // The app is shown again now and then even when nothing changed, the name a few times: another mod's app may have
            // cleared the phone's screen.
            if (shown == Show::Name && names <= 0) while (!g.wake.wait_for(hold, kLook, ready)) {}
            else if (shown == Show::Nothing || shown == Show::Yield) while (!g.wake.wait_for(hold, kLook, changed)) {}
            else g.wake.wait_for(hold, std::chrono::milliseconds(again ? 16 : 200), ready);
            if (g_quit) break;
            want = g.want;
            if (want == shown && !g.fresh && !again) {
                hold.unlock();
                if (want == Show::Name) --names;
                if (layers[turn]) put(layers[turn]);
                continue;
            }
            g.fresh = false;
            model = g.model;
        }
        again = false;
        if (want == Show::Nothing || want == Show::Yield) {
            if (want == Show::Nothing) put(0);
            shown = want;
            continue;
        }
        const uint32_t* px = want == Show::App ? screen.draw(model, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()) : screen.drawName(model);
        shown = want;
        if (want == Show::Name) names = 3;
        if (!px) {
            put(0);
            std::lock_guard<std::mutex> hold(g.lock);
            if (g.error.empty()) g.error = screen.error().empty() ? "the picture could not be drawn" : screen.error();
            continue;
        }
        turn ^= 1;
        if (textures[turn] < 0) textures[turn] = hook.texture(px, kWidth, kHeight);
        else hook.setPixels(textures[turn], px, kWidth, kHeight);
        if (!layers[turn] && textures[turn] >= 0) {
            const int layer = hook.layerBegin(0);
            if (layer > 0) {
                hook.image(textures[turn], 0, 0, 1, 1, 1);
                hook.layerEnd();
                layers[turn] = layer;
            }
        }
        if (layers[turn]) put(layers[turn]);
        again = want == Show::App && screen.moving();
    }
}
DWORD WINAPI painterMain(void* self) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    paint();
    if (com) CoUninitialize();
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);  // the thread's own reference to Kerosene
    return 0;
}
void want(Show s) {
    {
        std::lock_guard<std::mutex> hold(g.lock);
        if (g.want == s) return;
        g.want = s;
    }
    g.wake.notify_all();
}

// One phone app at a time, whoever made it: the home screen under an open one still hears the stick, so its focus can come to
// another app's tile. An open app holds this event of the game's process, and the others neither show a name nor open.
const wchar_t* frontName() {
    static const std::wstring name = L"Local\\ViceHook.PhoneApp.Open." + std::to_wstring(static_cast<unsigned long>(GetCurrentProcessId()));
    return name.c_str();  // the painter asks too
}
void holdFront(bool open) {
    static HANDLE mine = nullptr;
    if (open && !mine) mine = CreateEventW(nullptr, TRUE, TRUE, frontName());
    else if (!open && mine) CloseHandle(mine), mine = nullptr;
}
bool otherInFront() {  // another mod's; only asked while ours is closed
    const HANDLE theirs = OpenEventW(SYNCHRONIZE, FALSE, frontName());
    if (theirs) CloseHandle(theirs);
    return theirs != nullptr;
}

unsigned number(const char* json, const char* key) {
    const char* at = strstr(json, key);
    return at ? unsigned(strtoul(at + strlen(key), nullptr, 10)) : 0;
}
void onSelect(const char*, const char* json, void*) {
    if (json && number(json, "\"focused\":") == appId() && number(json, "\"item\":") == kChosen) g_chosen = true;
}
bool start() {
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const auto find = [&](auto& f, const char* name) {
        f = vh ? reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(vh, name))) : nullptr;
        return f != nullptr;
    };
    bool all = find(hook.add, "phoneAppAdd");
    all &= find(hook.remove, "phoneAppRemove");
    all &= find(hook.focused, "phoneFocusedApp");
    all &= find(hook.show, "phoneScreenShow");
    all &= find(hook.screenOpen, "phoneScreenOpen");
    all &= find(hook.subscribe, "eventSubscribe");
    all &= find(hook.layerBegin, "layerBegin");
    all &= find(hook.layerEnd, "layerEnd");
    all &= find(hook.texture, "createTextureFromPixels");
    all &= find(hook.setPixels, "setTexturePixels");
    all &= find(hook.image, "drawImage");
    if (!all) return util::log("phone app: this ViceHook has no phone apps (0.26.0 and newer have)"), false;
    if (!hook.add(appId(), kIcon)) return util::log("phone app: this game build's phone isn't supported, or it takes no more apps"), false;
    hook.focused();  // the first call starts ViceHook's look at the phone
    if (!hook.subscribe(g_module, "phone_select", &onSelect, nullptr)) {
        hook.remove(appId());
        return util::log("phone app: no phone events from ViceHook"), false;
    }
    g.folder = util::dataDir();
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<const wchar_t*>(&painterMain), &self)) return hook.remove(appId()), false;
    HANDLE thread = CreateThread(nullptr, 0, painterMain, self, 0, nullptr);
    if (!thread) {
        FreeLibrary(self);
        hook.remove(appId());
        return util::log("phone app: no thread to draw on"), false;
    }
    using Swap = int (*)(const char*, uint64_t, uint32_t, uint32_t, const void*);
    if (Swap swap = nullptr; getGameVersion() == KEROSENE_GAME_BUILD && find(swap, "textureSwapAdd"))
        for (const uint32_t stored : kTileStored) swap("ttdb_ui.ttpf", kTileAt, stored, sizeof kTilePicture, kTilePicture);
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(thread);
    util::onPluginUnload(&stop);
    util::log("phone app: added to the phone's home screen");
    return true;
}

// ---- what is shown ---------------------------------------------------------------------------------------------------
std::wstring words(const std::string& s) { return util::toWide(i18n::tr(s)); }

// The quick tiles' rows: looked for on their page each time, as a page can be built again with other rows before them.
int quickIndex(QuickRow& q) {
    const auto at = [&](int menu) {
        const std::vector<ui::Item>& items = ui::get(menu).items;
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].type == q.type && items[i].key == q.key) return int(i);
        return -1;
    };
    if (q.menu == -2) return -1;
    if (q.menu < 0) {
        q.menu = -2;
        for (int id = 0; id < ui::menuCount(); ++id) {  // its own page first, or else any page that has the row
            if (at(id) < 0) continue;
            if (ui::get(id).title == q.page) { q.menu = id; break; }
            if (q.menu < 0) q.menu = id;
        }
        if (q.menu < 0) return util::log("phone app: no row \"%s\" on the page \"%s\"", q.key, q.page), -1;
    }
    return at(q.menu);
}
// Rows that are no use with the phone in your hand (flying needs the keys and the camera, and hiding you hides the phone):
// the menu keeps them, the phone leaves them out.
bool onPhone(const ui::Item& it) {
    if (it.type == ui::Type::Toggle) return it.key != "Invisible" && it.key != "Noclip";
    return it.key != "Noclip Speed" && it.key != "Noclip Transparency" && it.key != "Noclip Hotkey" && it.key != "Noclip Faster Hotkey" &&
           it.key != "Noclip Slower Hotkey";
}
// The page's rows on the phone, as their places on the page. `at`: the selected one's place among them, or the next one's.
std::vector<int> shownRows(int menu, int& at, int selected = ui::selected()) {
    const std::vector<ui::Item>& items = ui::get(menu).items;
    std::vector<int> rows;
    rows.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) if (onPhone(items[i])) rows.push_back(int(i));
    at = std::max(0, std::min(int(std::lower_bound(rows.begin(), rows.end(), selected) - rows.begin()), int(rows.size()) - 1));
    return rows;
}
Icon pageIcon(const std::string& key) {
    static const struct { const char* key; Icon icon; } kPages[] = {
        {"Search All", Icon::Search}, {"Favorites", Icon::Favorites}, {"Player", Icon::Player}, {"Weapons", Icon::Weapons},
        {"Vehicle", Icon::Vehicle}, {"Teleport", Icon::Teleport}, {"Spawner", Icon::Spawner}, {"World", Icon::World},
        {"NPC Inspector", Icon::NPC}, {"Visuals", Icon::Visuals}, {"Creator & Freecam", Icon::Creator}, {"Spooner", Icon::Spooner},
        {"Sandbox", Icon::Sandbox}, {"Mission", Icon::Mission}, {"Workshop", Icon::Workshop}, {"Addons", Icon::Addons},
        {"Settings", Icon::Settings}};
    for (const auto& p : kPages) if (key == p.key) return p.icon;
    return Icon::None;
}
Row rowOf(const ui::Item& it, bool home) {
    Row r;
    r.label = words(it.label);
    r.steps = it.adjustable();
    switch (it.type) {
    case ui::Type::Toggle: r.kind = RowKind::Switch, r.on = *it.b; break;
    case ui::Type::Int:
    case ui::Type::Float: r.kind = RowKind::Slider, r.part = ui::rowPart(it); break;
    case ui::Type::List: r.kind = RowKind::Value; break;
    case ui::Type::Link: r.kind = RowKind::Link; break;
    case ui::Type::Info: r.kind = RowKind::Info; break;
    default: break;
    }
    if (it.type != ui::Type::Toggle) r.value = util::toWide(ui::rowValue(it));
    if (it.swatch) r.swatch = it.swatch();
    if (home) r.icon = pageIcon(it.key);
    r.tag = it.badge == ui::Badge::NA ? RowTag::Missing : it.badge == ui::Badge::Exp ? RowTag::Experimental : RowTag::None;
    return r;
}
void colours(Colours& c) {
    const ui::PanelLook& l = ui::panelLook();
    c.base = l.panel, c.text = l.textSel, c.dim = l.textDim, c.muted = l.textMuted, c.accent = ui::accent();
    if (ui::settings.accent == ui::kChristmasAccent) c.top = 0x4A1024FF;
    else if (ui::settings.accent >= ui::kAccentCount) c.top = l.titleBar;  // a theme file's own colours
}
void fill(double now) {
    Model m;
    const int menu = ui::currentMenu();
    const ui::Menu& page = ui::get(menu);
    m.home = ui::phoneDepth() <= 1;
    m.page = unsigned(ui::phoneDepth()) << 20 ^ unsigned(menu);
    const std::vector<int> shown = shownRows(menu, m.at);
    m.total = int(shown.size());
    m.first = std::max(0, m.at - 16);
    for (int i = m.first; i < std::min(m.total, m.at + 17); ++i) m.rows.push_back(rowOf(page.items[size_t(shown[size_t(i)])], m.home));
    if (m.home) {
        m.quickAt = g_quickAt;
        m.activeText = util::toWide("v" + std::string(KEROSENE_VERSION_STRING).substr(0, std::string(KEROSENE_VERSION_STRING).find('-')));
        for (int i = 0; i < kSwitches + kButtons; ++i) {
            QuickRow& q = g_quick[i];
            const int at = quickIndex(q);
            m.quick[i].label = words(q.label);
            m.quick[i].icon = q.icon;
            m.quick[i].there = at >= 0;
            if (at >= 0 && i < kSwitches) m.quick[i].on = *ui::get(q.menu).items[size_t(at)].b;
            if (now < q.pressedUntil) m.quick[i].pressed = true;
        }
    } else {
        m.title = page.search && !page.search->empty() ? util::toWide(*page.search) : words(page.title);
        if (std::string none, typed; ui::textInputLiveActive()) {  // Search All: its title is the text box
            size_t caret = 0;
            bool all = false;
            ui::textInputShown(&none, &typed, &caret, &all);
            m.title = util::toWide(typed.substr(0, caret)) + L"|" + util::toWide(typed.substr(caret));
        }
        m.up = words(ui::phoneDepth() == 2 ? std::string("Kerosene") : ui::phoneUpTitle());
        if (m.total) m.about = words(page.items[size_t(shown[size_t(m.at)])].desc);
    }
    std::string prompt, value;
    size_t caret = 0;
    if (ui::textInputShown(&prompt, &value, &caret, &m.typedAll)) {
        m.typing = words(prompt), m.typed = util::toWide(value);
        m.typedAt = int(util::toWide(value.substr(0, caret)).size());
    }
    else if (ui::capturingKey()) m.typing = words("Press the new key");
    colours(m.colours);
    for (std::wstring* w : {&m.words.on, &m.words.off, &m.words.missing, &m.words.empty, &m.words.notHere, &m.words.experimental, &m.words.type, &m.words.finish})
        *w = words(util::toUtf8(*w));
    {
        std::lock_guard<std::mutex> hold(g.lock);
        g.model = std::move(m);
        g.fresh = true;
    }
    g.wake.notify_all();
}

// ---- the keys --------------------------------------------------------------------------------------------------------
void leave() {
    if (!g_open) return;
    g_open = false;
    holdFront(false);
    ui::phoneNav(false);
}
void useQuick(int i, double now) {
    QuickRow& q = g_quick[i];
    const int at = quickIndex(q);
    if (at < 0) return;
    if (i >= kSwitches) q.pressedUntil = now + 0.35;
    ui::phoneUse(q.menu, at, 0);
}
// The first page's quick tiles: two by two, then four in a row, then the rows.
bool moveQuick(int dx, int dy) {
    int& at = g_quickAt;
    if (at < kSwitches) {
        const int col = at % 2, line = at / 2;
        if (dx && col + dx >= 0 && col + dx < 2) at += dx;
        else if (dy > 0) at = line ? kSwitches + col * 2 : at + 2;
        else if (dy < 0 && line) at -= 2;
        else return false;
    } else {
        const int col = at - kSwitches;
        if (dx && col + dx >= 0 && col + dx < kButtons) at += dx;
        else if (dy < 0) at = 2 + col / 2;
        else if (dy > 0) at = -1, ui::select(0);
        else return false;
    }
    return true;
}
bool keys(double now) {  // true: something changed
    using K = ui::PhoneKey;
    const bool home = ui::phoneDepth() <= 1;
    const int dy = ui::phoneKey(K::Down, true) - ui::phoneKey(K::Up, true), dx = ui::phoneKey(K::Right, true) - ui::phoneKey(K::Left, true);
    if (ui::phoneKey(K::Back, false)) {
        if (home) leave();
        else ui::pop();
        return true;
    }
    if (home && g_quickAt >= 0) {
        if ((dx || dy) && moveQuick(dy ? 0 : dx, dy)) return ui::keyClick(), true;
        if (ui::phoneKey(K::Ok, false)) return useQuick(g_quickAt, now), true;
        return false;
    }
    const int menu = ui::currentMenu();
    int at = 0;  // among the rows shown
    const std::vector<int> rows = shownRows(menu, at);
    const int total = int(rows.size());
    if (total <= 0) return false;
    const auto select = [&](int i) { ui::select(rows[size_t(i)]); };
    if (dy) {
        if (home && dy < 0 && at <= 0) g_quickAt = kSwitches;
        else if (at + dy >= 0 && at + dy < total) select(at + dy);
        else if (ui::phoneKey(dy > 0 ? K::Down : K::Up, false)) select(dy > 0 ? 0 : total - 1);  // a new press goes round
        else return false;
        return ui::keyClick(), true;
    }
    if (dx) {
        const ui::Item& it = ui::get(menu).items[size_t(rows[size_t(at)])];
        const bool bind = dx > 0 && ui::pickingRow() && it.type == ui::Type::Link;  // Key Bindings: Right binds the page
        const bool own = it.adjustable() || (dx > 0 && it.onRight) || bind;
        if (own && (it.adjustable() || ui::phoneKey(K::Right, false))) ui::phoneUse(menu, rows[size_t(at)], dx);
        else if (!own && total > 10) select(std::max(0, std::min(total - 1, at + dx * 9))), ui::keyClick();  // a screenful
        else return false;
        return true;
    }
    if (ui::phoneKey(K::Ok, false)) return ui::phoneUse(menu, rows[size_t(at)], 0), true;
    return false;
}
}  // namespace

void shutdown() {
    g_quit = true;
    g.wake.notify_all();
}
void stop() {
    if (g_state != 1) return;
    g_state = -1;
    g_open = false;
    holdFront(false);
    ui::phoneNav(false);
    hook.remove(appId());
    shutdown();
    if (g_putting.exchange(Over) == Idle && g_up.exchange(false) && !otherInFront() && !addons::phoneInFront()) clear();  // else the painter takes it off itself
}
bool inFront() { return g_open; }
unsigned cleared() { return g_cleared; }
int shownRow(int menu, int index, int by) {
    int at = 0;
    const std::vector<int> rows = shownRows(menu, at, index);
    return rows.empty() ? -1 : rows[size_t(std::clamp(at + by, 0, int(rows.size()) - 1))];
}

void tick(double now) {
    if (g_state < 0) return;
    if (!g_state) {
        if (!game::me().valid()) return;  // in the world first
        g_state = start() ? 1 : -1;
        return;
    }
    {
        std::string error;
        { std::lock_guard<std::mutex> hold(g.lock); error = g.error; }
        if (!error.empty()) {  // nothing to see on the phone: the keys are the game's again
            util::log("phone app: %s", error.c_str());
            return stop();
        }
    }
    const bool up = hook.screenOpen() != FALSE;
    const bool other = up && !g_open && (otherInFront() || addons::phoneInFront());
    // Hide From Capture leaves out ViceHook's own window. The phone is in the game's picture, so what is on it would be recorded.
    const bool unseen = ui::hidesFromCapture();
    bool changed = false;
    const bool chosen = g_chosen;
    g_chosen = false;
    if (g_open && (!up || ui::isOpen() || !ui::phoneNavOn())) {
        leave();  // the phone went away, or the menu opened over it
    } else if (g_open && unseen) {
        leave();
        changed = true;
        util::notify("The phone app is closed while Hide From Capture is on: the phone would be recorded");
    } else if (g_open) {
        if (g_linger) g_linger = ui::phoneKeysHeld();
        else changed = keys(now);
    } else if (chosen && up && !ui::isOpen() && !other && unseen) {
        util::notify("The phone app is closed while Hide From Capture is on: the phone would be recorded");
    } else if (chosen && up && !ui::isOpen() && !other) {
        ui::phoneNav(true);
        g_open = ui::phoneNavOn();
        holdFront(g_open);
        g_quickAt = 0;
        changed = true;
        g_linger = true;  // the press that chose the tile isn't one for the app
        util::log("phone app: opened");
    }
    if (g_open) {
        pads::block((ui::textInputActive() || ui::capturingKey() ? VH_BLOCK_KEYBOARD : pads::kBlockMenuKeys) | VH_BLOCK_PAD_NAV);
        if (changed || now >= g_modelAt) fill(now), g_modelAt = now + 0.1;
        want(Show::App);
        return;
    }
    // The phone under it mustn't get the press that closed the app: kept until it's let go.
    static bool closing = false;
    if (changed) closing = true;
    if (closing && (closing = ui::phoneKeysHeld())) pads::block(pads::kBlockMenuKeys | VH_BLOCK_PAD_NAV);
    const bool named = up && !ui::isOpen() && !ui::hidden() && !unseen && !other && hook.focused() == appId();
    if (named) {
        std::lock_guard<std::mutex> hold(g.lock);
        Colours c;
        colours(c);
        if (!(g.model.colours == c)) g.model.colours = c, g.fresh = true;
    }
    // phoneScreenShow(0) takes off whatever is on the phone, so not while it's another app's: that one covers ours.
    want(named ? Show::Name : other ? Show::Yield : Show::Nothing);
}

}  // namespace phoneapp
