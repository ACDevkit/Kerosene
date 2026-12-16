// Kerosene - vehicle pictures (0.13.0, Discord: "Vehicle Spawn Previews"): each vehicle's own picture from the game,
// in a card beside the menu when its row is selected (in a category, a search, Search All or Favorites).
//
// Where they come from: the game's own studio pictures of its vehicles (the Progress menu's Vehicles page), kept in its
// texture store data\ttdb\ui\ttdb_ui.ttpf as GRID_SML_L_VEH_<MODEL>. Kerosene ships no picture and writes none: it
// reads the one picture asked for from that file (one read of ~100 KB), decodes it in memory (ttpf.cpp: zlib or
// BCPack, then BC7) on a thread of its own, and hands the pixels to ViceHook's overlay (createTextureFromPixels, new in
// Kerosene's ViceHook). Nothing runs on the game's threads, so scrolling stays smooth; a picture shows a few
// milliseconds after its row is selected and stays cached (the last 24). Without that ViceHook, or without the store
// (another build, a moved file), the card says so and nothing else changes.
//
// The idea is from kipavy's pull request #221 (a picture card beside the Vehicle Spawner, from a folder of your own)
// and afkarxyz's #151 (picture packs); the store's format is from bcpack-rs (Ahmet Dedeler) and the research notes in
// research/vehicles/PICTURES.md.
#include "kerosene.h"
#include "picture_keys.h"
#include "extra_picture_keys.h"
#if __has_include("ttpf.h")
#include "ttpf.h"
#else  // (while ttpf.cpp is being written: no pictures)
namespace ttpf {
struct Picture { int width = 0, height = 0; std::vector<uint32_t> bgra; };
inline bool open(const std::wstring&, std::string* why) { if (why) *why = "no picture reader in this build"; return false; }
inline bool isOpen() { return false; }
inline uint64_t name64(const std::string&) { return 0; }
inline bool has(uint64_t) { return false; }
inline bool decode(uint64_t, Picture*, int, std::string*) { return false; }
}  // namespace ttpf
#endif

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace vpreview {
namespace {
using CreateFn = int (*)(const uint32_t*, int, int);
using SetFn = BOOL (*)(int, const uint32_t*, int, int);
CreateFn g_create = nullptr;
SetFn g_set = nullptr;

constexpr size_t kSlots = 24;  // pictures kept (512 x 256: 512 KB each)
struct Slot { int tex = -1; uint64_t texture = 0, used = 0; float aspect = 2.f; };
enum class State { Unknown, Queued, Ready, None, Failed };
struct Entry { State state = State::Unknown; int slot = -1; std::string why; };

std::mutex g_lock;
std::condition_variable g_cv;
std::atomic<bool> g_stop{false}, g_running{false};
bool g_started = false;
constexpr double kIdle = 20.0;  // the thread ends after this long with nothing asked (as pads.cpp's reader does)
std::string g_storeWhy;  // why there are no pictures at all ("" while it works)
bool g_storeOpen = false;
// Cache by texture so variants and props sharing art use one decode and one slot.
std::deque<uint64_t> g_queue;
std::map<uint64_t, Entry> g_entries;
Slot g_slots[kSlots];
uint64_t g_useClock = 1;

// The game's picture names that aren't GRID_SML_L_VEH_<MODEL> (research/vehicles/PICTURES.md): spelled with an
// underscore, or only as one of the model's presets.
const std::pair<const char*, const char*> kNames[] = {
    {"cometretro", "GRID_SML_L_VEH_COMET_RETRO"},
    {"italirsx", "GRID_SML_L_VEH_ITALI_RSX"},
    {"wymankitcar", "GRID_SML_L_VEH_WYMAN_KITCAR"},
    {"216cstreamer", "GRID_SML_L_VEH_216C_STREAMER"},
    {"comet7", "GRID_SML_L_VEH_COMET7_EXCON_MOTEL_SALTON_PRESET1"},
    {"gauntlet5", "GRID_SML_L_VEH_GAUNTLET5_EXCON_SHIPPINGCONTAINER_PRESET1"},
    {"tulip2", "GRID_SML_L_VEH_TULIP2_CMP_S4S_IMPORTGARAGE_PRESET01"},
    {"baller8", "GRID_SML_L_VEH_BALLER8_UNIQUE_WASHINGTONBEACH_BLACK_PRESET1"},
    {"coastguard", "GRID_SML_L_VEH_COASTGUARD_POLICE"},
    {"polmav", "GRID_SML_L_VEH_POLMAV_UNIQUE_POLICESPECIAL_PRESET1"},
    {"digger", "GRID_SML_L_VEH_DIGGER_BUCKET"},
    {"taco", "GRID_SML_L_VEH_TACO_TRUCK"},
    {"inflatableflamingo", "GRID_SML_L_VEH_FLAMINGO"},
};
std::string textureName(const std::string& model) {
    for (const auto& [m, n] : kNames)
        if (model == m) return n;
    std::string up = "GRID_SML_L_VEH_";
    for (char c : model) up += char(c >= 'a' && c <= 'z' ? c - 32 : c);
    return up;
}

// The store, data\ttdb\ui\ttdb_ui.ttpf under the game's folder. Where that folder is depends on how the game runs: the
// game's own module or the process's executable (a plain start), the working directory, a path on the command line,
// or the launcher's settings (Vodka maps the game into vodka.exe, which lives elsewhere: its launcher-config.json in
// %APPDATA%\app.skuza.vodka names the folder as paths.gameDir). settings.ini's game_folder= wins over all of them.
// Each folder tried, and up to 4 above it. *tried: what was looked at (for the log).
std::wstring storeUnder(std::wstring dir) {
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/' || dir.back() == L'"')) dir.pop_back();
    for (int up = 0; up < 5 && !dir.empty(); ++up) {
        const std::wstring p = dir + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
        if (util::fileExists(p)) return p;
        const size_t cut = dir.find_last_of(L"\\/");
        if (cut == std::wstring::npos) break;
        dir.resize(cut);
    }
    return std::wstring();
}
std::wstring jsonString(const std::string& json, const char* key) {  // "key": "C:\\Games\\..." (no full JSON parser needed)
    const size_t k = json.find(std::string("\"") + key + "\"");
    if (k == std::string::npos) return std::wstring();
    size_t q = json.find('"', json.find(':', k) + 1);
    std::string v;
    for (size_t i = q + 1; q != std::string::npos && i < json.size() && json[i] != '"'; ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        v += json[i];
    }
    return util::toWide(v);
}
std::wstring findStore(std::string* tried) {
    if (const char* sim = getenv("KEROSENE_SIM_TTPF")) return util::toWide(sim);
    std::vector<std::wstring> dirs;
    {
        util::Ini ini;
        ini.load(util::dataDir() + L"settings.ini");
        if (const std::string own = ini.get("game_folder", ""); !own.empty()) dirs.push_back(util::toWide(own));
    }
#if defined(_WIN32) && defined(_MSC_VER)
    wchar_t buf[2048] = {};
    for (HMODULE m : {reinterpret_cast<HMODULE>(getGameBase()), GetModuleHandleW(nullptr)})
        if (m && GetModuleFileNameW(m, buf, 2047)) dirs.push_back(buf);
    if (GetCurrentDirectoryW(2047, buf)) dirs.push_back(buf);
    if (GetEnvironmentVariableW(L"APPDATA", buf, 2047)) {  // Vodka's launcher settings
        const std::wstring cfg = std::wstring(buf) + L"\\app.skuza.vodka\\launcher-config.json";
        if (FILE* f = _wfopen(cfg.c_str(), L"rb")) {
            std::string json(64 * 1024, '\0');
            json.resize(fread(&json[0], 1, json.size(), f));
            fclose(f);
            if (const std::wstring g = jsonString(json, "gameDir"); !g.empty()) dirs.push_back(g);
        }
    }
#endif
    for (const std::wstring& d : dirs) {
        if (tried) *tried += (tried->empty() ? "" : "; ") + util::toUtf8(d);
        if (const std::wstring p = storeUnder(d); !p.empty()) return p;
    }
    return std::wstring();
}

// The thread: opens the store once, then decodes what's asked, newest first. It holds its own reference to
// Kerosene.asi and ends by itself after kIdle seconds with nothing asked, or when Kerosene unloads, so a plugin
// reload never waits on it and the DLL is never unmapped under it (pads.cpp's reader does the same).
void worker() {
    if (!ttpf::isOpen()) {
        std::string tried;
        const std::wstring path = findStore(&tried);
        std::string why;
        const bool ok = !path.empty() && ttpf::open(path, &why);
        std::lock_guard<std::mutex> lk(g_lock);
        g_storeOpen = ok;  // (once: not found stays not found this session)
        g_storeWhy = path.empty() ? "the game's picture store wasn't found: set game_folder= in settings.ini (the log says where it looked)" : ok ? "" : why;
        util::log("vpreview: %s", ok ? util::fmt("the game's pictures, from %s", util::toUtf8(path).c_str()).c_str()
                                     : util::fmt("%s (looked under: %s; settings.ini game_folder= sets it)", g_storeWhy.c_str(),
                                                 tried.c_str()).c_str());
    }
    for (;;) {
        uint64_t key;
        {
            std::unique_lock<std::mutex> lk(g_lock);
            if (!g_cv.wait_for(lk, std::chrono::milliseconds(int(kIdle * 1000)), [] { return g_stop.load() || !g_queue.empty(); }) ||
                g_stop) {
                g_running = false;
                return;
            }
            key = g_queue.front();
            g_queue.pop_front();
        }
        ttpf::Picture pic;
        std::string why;
        const bool have = g_storeOpen && ttpf::has(key);
        const double t0 = util::now();
        const bool ok = have && ttpf::decode(key, &pic, 1, &why) && pic.width > 0 && pic.height > 0;
        std::lock_guard<std::mutex> lk(g_lock);
        Entry& e = g_entries[key];
        if (!have) {
            e.state = State::None;
            continue;
        }
        if (!ok) {
            e.state = State::Failed;
            e.why = why;
            util::log("vpreview: texture %016llX: %s", (unsigned long long)key, why.c_str());
            continue;
        }
        // a slot: a free one, else the one used longest ago (its model goes back to unknown)
        size_t best = 0;
        for (size_t i = 0; i < kSlots; ++i) {
            if (!g_slots[i].texture) { best = i; break; }
            if (g_slots[i].used < g_slots[best].used) best = i;
        }
        Slot& s = g_slots[best];
        if (s.texture) g_entries[s.texture] = Entry{};
        bool shown = false;
        if (s.tex < 0) {
            s.tex = g_create(pic.bgra.data(), pic.width, pic.height);
            shown = s.tex >= 0;
        } else {
            shown = g_set(s.tex, pic.bgra.data(), pic.width, pic.height) != FALSE;
        }
        if (!shown) {
            e.state = State::Failed;
            e.why = "ViceHook didn't take the picture";
            continue;
        }
        s.texture = key;
        s.aspect = float(pic.width) / float(pic.height);
        s.used = g_useClock++;
        e.state = State::Ready;
        e.slot = int(best);
        static int logged = 0;
        if (logged++ < 3) util::log("vpreview: %016llX decoded in %.1f ms (%dx%d)", (unsigned long long)key, (util::now() - t0) * 1000.0, pic.width, pic.height);
    }
}

#if defined(_WIN32) && defined(_MSC_VER)
DWORD WINAPI threadMain(LPVOID self) {
    worker();
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
    return 0;
}
void ensureThread() {
    if (g_running || g_stop) return;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&threadMain), &self)) return;
    g_running = true;
    HANDLE t = CreateThread(nullptr, 256 * 1024, threadMain, self, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) {
        g_running = false;
        FreeLibrary(self);
        return;
    }
    CloseHandle(t);
}
#else  // the simulator
void ensureThread() {
    if (g_running || g_stop) return;
    g_running = true;
    std::thread(worker).detach();
}
#endif

bool start() {
    if (g_started) return g_create != nullptr;
    g_started = true;
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
        g_create = reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(vh, "createTextureFromPixels")));
        g_set = reinterpret_cast<SetFn>(reinterpret_cast<void*>(GetProcAddress(vh, "setTexturePixels")));
    }
    if (!g_create || !g_set) {
        g_create = nullptr;
        g_storeWhy = "needs Kerosene 0.13.0's ViceHook.dll (it draws pictures from memory)";
        util::log("vpreview: off: %s", g_storeWhy.c_str());
        return false;
    }
    return true;
}

// Missing art is normal. Only a store or overlay problem warrants a
// diagnostic card. Individual decode failures are already logged by the worker.
bool picture(uint64_t key, ui::Card* c, bool icon, bool vehicle = false) {
    if (!key || !ui::settings.pictures) return false;
    if (!start()) {
        if (!vehicle) return false;
        c->note = i18n::tr(g_storeWhy);
        return true;
    }
    std::lock_guard<std::mutex> lk(g_lock);
    Entry& e = g_entries[key];
    switch (e.state) {
    case State::Ready:
        c->tex = g_slots[size_t(e.slot)].tex;
        if (icon) c->iconAspect = g_slots[size_t(e.slot)].aspect;
        g_slots[size_t(e.slot)].used = g_useClock++;
        return true;
    case State::None:
        if (!vehicle || g_storeWhy.empty()) return false;
        c->note = i18n::tr(g_storeWhy);
        return true;
    case State::Failed:
        return false;
    case State::Unknown:
        ensureThread();
        if (!g_running) return false;
        e.state = State::Queued;
        g_queue.push_front(key);
        if (g_queue.size() > 8) {  // scrolled past: only the latest few still wanted
            g_entries[g_queue.back()].state = State::Unknown;
            g_queue.pop_back();
        }
        g_cv.notify_one();
        [[fallthrough]];
    case State::Queued:
        ensureThread();  // (it ended while this waited: idle, never in practice)
        // Avoid even a one-frame placeholder on a missing model. has()
        // only consults the in-memory index after the worker opens it.
        if (!g_storeOpen || !ttpf::has(key)) return false;
        c->loading = true;
        return true;
    }
    return true;
}

// The card for a vehicle row (ui::cardFor "vehicle": "<model key>|<setup>").
bool fill(const std::string& id, ui::Card* c) {
    const size_t bar = id.find('|');
    const uint64_t key = strtoull(id.substr(0, bar).c_str(), nullptr, 16);
    const models::Model* m = models::find(models::VEHICLES, key);
    if (!m || !ui::settings.pictures) return false;
    // the name is the row's (a version's own name too); tags: its category, then its spawn code
    if (!picture(ttpf::name64(textureName(m->name)), c, false, true)) return false;
    if (!m->category.empty()) c->tags.push_back(i18n::name("category", m->category, m->category));
    c->tags.push_back(m->name);
    c->aspect = 2.f;
    return true;
}

// Thing IDs are fixed-width hex strings produced by the model and item lists.
// Fail closed on malformed references, including IDs from old favorites.
template<size_t N>
auto mapped(const picture_keys::Binding (&rows)[N], size_t digits, bool icon) {
    return [&rows, digits, icon](const std::string& id, ui::Card* c) {
        if (!ui::settings.pictures || id.size() != digits ||
            id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        const auto key = picture_keys::lookup(rows, strtoull(id.c_str(), nullptr, 16));
        return picture(key, c, icon);
    };
}
}  // namespace

bool* enabled() { return &ui::settings.pictures; }  // Settings > Appearance > Picture Previews (saved there)
void init() {
    ui::cardFor("vehicle", fill);
    ui::cardFor("base_vehicle", [](const std::string& id, ui::Card* c) {
        if (!fill(id, c)) return false;
        c->tags.front() = i18n::tr("Base model");
        return true;
    });
    ui::cardFor("base_icon", [](const std::string& id, ui::Card* c) {
        if (!mapped(picture_keys::weapons, 8, true)(id, c)) return false;
        c->tags.push_back(i18n::tr("Base icon"));
        return true;
    });
    ui::cardFor("vehicle_part", mapped(picture_keys::vehicleParts, 8, true));
    ui::cardFor("wardrobe", [](const std::string& id, ui::Card* c) {
        if (mapped(picture_keys::styles, 8, true)(id, c)) return true;
        if (mapped(picture_keys::tattoos, 8, true)(id, c)) {
            c->light = true;
            return true;
        }
        if (!mapped(picture_keys::categoryIcons, 8, true)(id, c)) return false;
        c->tags.push_back(i18n::tr("Category icon"));
        return true;
    });
    ui::cardFor("paint_rgb", [](const std::string& id, ui::Card* c) {
        if (!ui::settings.pictures || id.size() != 8 || id.compare(0, 2, "00") != 0 ||
            id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        c->swatch = int32_t(strtoul(id.c_str(), nullptr, 16));
        c->tags.push_back("#" + id.substr(2));
        return true;
    });
    ui::cardFor("ped", mapped(picture_keys::animals, 16, false));
    ui::cardFor("weapon", mapped(picture_keys::weapons, 8, true));
    // A unique variant has its own favorite ID, but only the base item has
    // a catalog icon. Label the shared art and leave the row identity alone.
    ui::cardFor("weapon_variant", [](const std::string& id, ui::Card* c) {
        if (!ui::settings.pictures || id.size() != 8 ||
            id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        const auto base = weapons::variantPictureBase(uint32_t(strtoul(id.c_str(), nullptr, 16)));
        if (!picture(picture_keys::lookup(picture_keys::weapons, base), c, true)) return false;
        c->tags.push_back(i18n::tr("Base icon"));
        return true;
    });
    ui::cardFor("item", [](const std::string& id, ui::Card* c) {
        if (mapped(picture_keys::items, 8, true)(id, c)) return true;
        if (!mapped(picture_keys::wildlife, 8, false)(id, c)) return false;
        c->tags.push_back(i18n::tr("Species"));
        return true;
    });
    // A Spooner row places the model at the crosshair. Keep it distinct
    // from a regular spawner favorite even when it reuses the same art.
    ui::cardFor("spooner", [](const std::string& id, ui::Card* c) {
        if (!ui::settings.pictures || id.size() != 16 ||
            id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        const auto model = strtoull(id.c_str(), nullptr, 16);
        if (const auto icon = picture_keys::lookup(picture_keys::props, model)) return picture(icon, c, true);
        if (const auto photo = picture_keys::lookup(picture_keys::animals, model)) return picture(photo, c, false);
        return fill(id, c);
    });
}
// DllMain detach: the thread is told to end (it holds its own reference to the DLL, so it's never waited on here).
void shutdown() {
    {
        std::lock_guard<std::mutex> lk(g_lock);
        g_stop = true;
    }
    g_cv.notify_all();
}
}  // namespace vpreview
