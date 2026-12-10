// Kerosene - Map ESP: static world markers over the overlay, at the player's own height (the dataset has no Z).
//
// Data: Open GTA 6 Map by fbritoferreira, https://fbritoferreira.github.io/gta6/ - CC BY 4.0, and the gtadb.org
// contributors (CC BY 4.0). The file mods\Kerosene\mapmarkers.txt uses group|kind|x|y|type|name; its X/Y are
// already Kerosene's game-world coordinates, converted with gx = 32*x - 16384, gy = 16384 - 32*y.
//
// Everything is off by default. The scan is a bounded 2D loop over the loaded markers every 500 ms, split into
// ~0.3 ms slices; it never walks game memory. Labels are built when markers are selected, not in draw. Ground
// height is deliberately not asked for: using the player's Z + 1 m needs no risky native call. The overlay markers
// use Kerosene's public ui:: helpers with a small local style. Only the optional "Game Map Blips" call natives
// (engine::blips, behind SEH); "Show on Radar" gives Visuals' radar plain x/y/colour through mapesp_link.h.
#include "kerosene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "mapesp_link.h"

namespace mapesp {
namespace {

enum Group { G_LOOT, G_COLLECTIBLE, G_WEAPON, G_ACTIVITY, G_OTHER, G_COUNT };
const uint32_t kGroupColours[G_COUNT] = {0xffd040u, 0x40e0ffu, 0xff7406u, 0x80ff80u, 0xc0c0c0u};
const char* const kGroupNames[G_COUNT] = {"Loot", "Collectible", "Weapon", "Activity", "Other"};
const char* const kGroupKeys[G_COUNT] = {"loot", "collectible", "weapon", "activity", "other"};
const char* const kStyleNames[] = {"Dot", "Corners", "Frame", "Label only"};
constexpr int kStyleCount = 4;
constexpr double kScanEvery = 0.5;
constexpr double kSliceMs = 0.30;
constexpr size_t kLabelChars = 48;
constexpr float kTextSize = 0.0135f;

struct Settings {
    bool enabled = false;                                          // vis_map
    bool group[G_COUNT] = {true, true, true, true, false};          // vis_map_*
    int range = 150;                                               // vis_map_range, 25..1000 m
    int maxShown = 30;                                             // vis_map_max, 10..60
    bool showDist = true;                                          // vis_map_dist
    bool arrows = false;                                           // vis_map_arrows
    int style = 0;                                                 // vis_map_style
    int alpha = 60;                                                // vis_map_alpha, 20..100 %
    bool radarDots = false;                                        // vis_map_radar: dots on Visuals' overlay radar
    bool blips = false;                                            // vis_map_blips: the game's minimap / pause map
    int blipMax = 30;                                              // vis_map_blips_max, 10..60
};
Settings S;

double qpcMs() {
    static LARGE_INTEGER freq{};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) * 1000.0 / double(freq.QuadPart);
}

struct Marker {
    float x = 0, y = 0;
    int group = G_OTHER;
    std::string base;  // "type: name" or the longer of the two, already shortened
};
std::vector<Marker> g_markers;
bool g_loaded = false, g_missing = false;

int groupOf(const std::string& s) {
    for (int i = 0; i < G_COUNT; ++i)
        if (util::lower(s) == kGroupKeys[i]) return i;
    return -1;
}

// std::istringstream with the classic locale: a comma decimal separator in the game's locale must not change a
// coordinate. Reject trailing junk and non-finite values too.
bool number(const std::string& s, float* out) {
    if (s.empty()) return false;
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    float v = 0;
    in >> v;
    if (in.fail() || !std::isfinite(v)) return false;
    std::string tail;
    if (in >> tail) return false;
    *out = v;
    return true;
}

void loadData() {
    g_markers.clear();
    g_loaded = true;
    g_missing = false;
    const std::wstring path = util::dataDir() + L"mapmarkers.txt";
    if (!util::fileExists(path)) {
        g_missing = true;
        util::log("map: %s is missing; the Map ESP page has nothing to draw", "mods\\Kerosene\\mapmarkers.txt");
        return;
    }
    int bad = 0;
    for (const std::string& line : util::readLines(path)) {
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> f = util::split(line, '|');
        if (f.size() < 6) { ++bad; continue; }
        const int group = groupOf(f[0]);
        float x = 0, y = 0;
        if (group < 0 || !number(f[2], &x) || !number(f[3], &y)) { ++bad; continue; }
        const std::string type = util::trim(f[4]), name = util::trim(f[5]);
        if (type.empty() && name.empty()) { ++bad; continue; }
        Marker m;
        m.x = x;
        m.y = y;
        m.group = group;
        const std::string joined = name.empty() ? type : type.empty() ? name : type + ": " + name;
        m.base = util::utf8Prefix(joined, kLabelChars);
        g_markers.push_back(std::move(m));
    }
    if (bad) util::log("map: %zu markers (%d bad lines skipped)", g_markers.size(), bad);
    else util::log("map: %zu markers", g_markers.size());
}

// ---- selecting the nearest few, incrementally ---------------------------------------------------------
struct Shown {
    size_t idx = 0;         // index in g_markers: what a game blip is keyed by
    int group = G_OTHER;
    float x = 0, y = 0, d = 0;
    uint32_t colour = kGroupColours[G_OTHER];
    std::string text;       // "type: name  NN m", shortened and built once per pass
    std::string shortText;  // the same label without the distance
};
struct Sel {
    float d2 = 0;
    size_t i = 0;
};
struct Scan {
    bool active = false;
    size_t i = 0;
    Vector3 at{};
    float r2 = 0;
    int n = 0;
    std::vector<Sel> cands;
};
Scan g_scan;
std::vector<Shown> g_shown;
double g_nextScan = 0;

double g_statSince = 0, g_tickTotal = 0, g_tickMax = 0, g_lastMax = 0, g_scanMs = 0;
int g_tickCount = 0, g_passes = 0, g_earlyLogged = 0;

// Keep the candidate list ordered by distance and at most Max shown, so there is no sort of the whole dataset.
void addSel(Sel s) {
    std::vector<Sel>& v = g_scan.cands;
    if (v.size() >= size_t(g_scan.n) && s.d2 >= v.back().d2) return;
    const auto at = std::lower_bound(v.begin(), v.end(), s, [](const Sel& a, const Sel& b) { return a.d2 < b.d2; });
    if (v.size() >= size_t(g_scan.n)) v.pop_back();
    v.insert(at, s);
}

void beginScan(const Vector3& at) {
    Scan& s = g_scan;
    s.i = 0;
    s.at = at;
    s.r2 = float(S.range) * float(S.range);
    s.n = std::max(S.maxShown, S.blips ? S.blipMax : 0);  // the overlay draws the first Max shown; blips the first Max blips
    s.cands.clear();
    s.active = true;
}

// One time-sliced pass. The selected list is published only when the whole dataset was visited.
bool stepScan(double now) {
    Scan& s = g_scan;
    if (!s.active) return false;
    const double t0 = qpcMs();
    while (s.i < g_markers.size()) {
        const size_t end = std::min(g_markers.size(), s.i + size_t(256));
        for (; s.i < end; ++s.i) {
            const Marker& m = g_markers[s.i];
            if (!S.group[m.group]) continue;
            const float dx = m.x - s.at.x, dy = m.y - s.at.y;
            const float d2 = dx * dx + dy * dy;
            if (d2 <= s.r2) addSel(Sel{d2, s.i});
        }
        if (qpcMs() - t0 >= kSliceMs) break;
    }
    g_scanMs += qpcMs() - t0;
    if (s.i < g_markers.size()) return false;
    std::vector<Shown> out;
    out.reserve(s.cands.size());
    for (const Sel& c : s.cands) {
        const Marker& m = g_markers[c.i];
        Shown o;
        o.idx = c.i;
        o.group = m.group;
        o.x = m.x;
        o.y = m.y;
        o.d = std::sqrt(c.d2);
        o.colour = kGroupColours[m.group];
        o.shortText = m.base;
        o.text = util::utf8Prefix(m.base + "  " + util::fmt("%.0f m", o.d), kLabelChars);
        out.push_back(std::move(o));
    }
    g_shown.swap(out);
    s.active = false;
    s.cands.clear();
    g_nextScan = now + kScanEvery;
    ++g_passes;
    return true;
}

// ---- drawing -----------------------------------------------------------------------------------------
void marker(float sx, float sy, uint32_t c, int style) {
    auto seg = [](float x, float y, float w, float h, uint32_t col) { ui::rect(x, y, w, h, col); };
    const float hx = ui::PX(3.f), hy = ui::PY(3.f);
    const float t = std::max(1.f, ui::PX(1.f)), ty = std::max(1.f, ui::PY(1.f));
    if (style == 0) {  // a 2 px square with a 1 px dark edge
        const float ox = ui::PX(2.f), oy = ui::PY(2.f), ix = ui::PX(1.f), iy = ui::PY(1.f);
        seg(sx - ox, sy - oy, ox * 2, oy * 2, 0x00000080u);
        seg(sx - ix, sy - iy, ix * 2, iy * 2, c);
    } else if (style == 1) {  // short corner ticks, a third of each side
        const float lx = hx * 0.66f, ly = hy * 0.66f;
        auto corners = [&](float ox, float oy, uint32_t col) {
            const float x0 = sx - hx - ox, x1 = sx + hx + ox, y0 = sy - hy - oy, y1 = sy + hy + oy;
            seg(x0, y0, lx, ty, col);
            seg(x0, y1 - ty, lx, ty, col);
            seg(x1 - lx, y0, lx, ty, col);
            seg(x1 - lx, y1 - ty, lx, ty, col);
            seg(x0, y0, t, ly, col);
            seg(x1 - t, y0, t, ly, col);
            seg(x0, y1 - ly, t, ly, col);
            seg(x1 - t, y1 - ly, t, ly, col);
        };
        corners(ui::PX(1.f), ui::PY(1.f), 0x00000080u);
        corners(0.f, 0.f, c);
    } else if (style == 2) {  // the full frame
        auto frame = [&](float ox, float oy, uint32_t col) {
            seg(sx - hx - ox, sy - hy - oy, hx * 2 + 2 * ox, ty, col);
            seg(sx - hx - ox, sy + hy + oy - ty, hx * 2 + 2 * ox, ty, col);
            seg(sx - hx - ox, sy - hy - oy, t, hy * 2 + 2 * oy, col);
            seg(sx + hx + ox - t, sy - hy - oy, t, hy * 2 + 2 * oy, col);
        };
        frame(ui::PX(1.f), ui::PY(1.f), 0x00000080u);
        frame(0.f, 0.f, c);
    }
}

// The dataset is world-aligned and has no camera helper here, so an off-screen marker gets a small square at the
// matching edge of a world-aligned screen rectangle. It is a hint toward the marker, not a projected 3D arrow.
void edgeMarker(const Shown& s, const Vector3& me, uint32_t c, float a, const std::string& text) {
    const float dx = s.x - me.x, dy = s.y - me.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) return;
    const float x = 0.5f + dx / len * 0.44f;
    const float y = 0.5f - dy / len * 0.40f;
    const float w = ui::PX(7.f), h = ui::PY(7.f);
    ui::rect(x - w, y - h, w * 2, h * 2, 0x00000080u);
    ui::rect(x - w * 0.7f, y - h * 0.7f, w * 1.4f, h * 1.4f, c);
    if (!text.empty()) ui::text(text, x, y + ui::PY(11.f), kTextSize, c, 1);
}

void drawMarkers() {
    if (!S.enabled || ui::hidden() || g_shown.empty()) return;
    const Ped p = game::me();
    if (!p.valid()) return;
    const Vector3 me = game::coords(p);
    int drawn = 0;
    for (const Shown& s : g_shown) {
        if (drawn++ >= S.maxShown) break;  // the scan may hold more (Max blips); the overlay keeps its own cap
        float a = float(S.alpha) / 100.f;
        a = std::max(0.f, std::min(1.f, a));
        const uint32_t c = (s.colour & 0xFFFFFF00u) | uint32_t(a * 255.f + 0.5f);
        const Vector3 w{s.x, s.y, me.z + 1.f};  // no Z in the data: the player's height plus a metre
        float sx = 0.5f, sy = 0.5f;
        if (!game::worldToScreen(w, &sx, &sy)) {
            if (S.arrows) edgeMarker(s, me, c, a, S.showDist ? s.text : s.shortText);
            continue;
        }
        marker(sx, sy, c, S.style);  // style 3 is label only
        const std::string& text = S.showDist ? s.text : s.shortText;
        const float cy = sy + ui::PY(5.f) + kTextSize * 0.6f;
        ui::text(text, sx + ui::PX(1.f), cy + ui::PY(1.f), kTextSize, 0x00000080u, 1);
        ui::text(text, sx, cy, kTextSize, c, 1);
    }
}

// ---- game minimap / pause-map blips -------------------------------------------------------------------
// One game blip (a point blip made with BLIP_ADD_FOR_COORDS, the call Visuals' Minimap Blips already uses) per
// selected marker, nearest Max blips first. At most kBlipsPerTick are added per tick; blips whose marker left the
// set are removed; everything goes when the option, Map ESP or Clean Recording Mode turns off. The three natives run
// behind SEH (engine::blips::*Guarded): a fault switches Map ESP blips off for the session.
// Styles: only names already in Visuals' kBlipStyles list (seen drawing in game); the icon is the style's own. The
// data has no per-marker sprite.
constexpr int kBlipsPerTick = 3;
struct MarkerBlip { size_t idx = 0; int blip = 0; };
std::vector<MarkerBlip> g_blips;
bool g_blipOff = false;    // a blip native faulted this session
bool g_blipForce = false;  // sync on the next tick even without a new pass (after a clear, or adds still pending)
int g_blipAdds = 0, g_blipRemoves = 0;
bool g_blipLeftoversDone = false;
double g_blipFirst = 0;

std::wstring blipFile() { return util::dataDir() + L"mapesp_blips.txt"; }
void blipsWrite() {
    std::string t = util::fmt("%lu\n", (unsigned long)GetCurrentProcessId());
    for (const MarkerBlip& b : g_blips) t += util::fmt("%d\n", b.blip);
    util::writeFile(blipFile(), t);
}
// A hot reload (ViceHook's Insert) unloads this copy without removing its blips: take away what the last copy of
// this game process wrote down.
void blipsLeftovers() {
    g_blipLeftoversDone = true;
    const std::vector<std::string> lines = util::readLines(blipFile());
    if (lines.size() < 2 || strtoul(lines[0].c_str(), nullptr, 10) != GetCurrentProcessId()) return;
    int removed = 0;
    for (size_t i = 1; i < lines.size(); ++i) {
        int b = atoi(lines[i].c_str());
        if (engine::blips::existsGuarded(b)) { engine::blips::removeGuarded(b); ++removed; }
    }
    if (removed) util::log("map: removed %d blips left by the copy before a reload", removed);
    util::writeFile(blipFile(), util::fmt("%lu\n", (unsigned long)GetCurrentProcessId()));
}
void blipsClear() {
    if (g_blips.empty()) return;
    for (MarkerBlip& b : g_blips) { engine::blips::removeGuarded(b.blip); ++g_blipRemoves; }
    g_blips.clear();
    blipsWrite();
    g_blipForce = true;
}
// Style per group (Visuals' kBlipStyles names): loot white store, collectible teal companion, weapon dark red
// heat_vehicle, activity lavender, other light blue friendly.
uint32_t blipStyle(int group) {
    static const uint32_t styles[G_COUNT] = {util::joaat("blip_style_store"), util::joaat("blip_style_companion"),
                                             util::joaat("blip_style_heat_vehicle"), util::joaat("blip_style_activity"),
                                             util::joaat("blip_style_friendly")};
    return styles[group >= 0 && group < G_COUNT ? group : G_OTHER];
}
void blipsSync(bool published, float z) {
    if (!published && !g_blipForce) return;
    g_blipForce = false;
    const size_t want = std::min(g_shown.size(), size_t(S.blipMax));
    bool changed = false;
    auto wanted = [&](size_t idx) {
        for (size_t i = 0; i < want; ++i)
            if (g_shown[i].idx == idx) return true;
        return false;
    };
    for (size_t i = 0; i < g_blips.size();) {
        MarkerBlip& b = g_blips[i];
        const bool gone = !wanted(b.idx);
        if (gone || (published && !engine::blips::existsGuarded(b.blip))) {
            if (gone) { engine::blips::removeGuarded(b.blip); ++g_blipRemoves; }
            g_blips.erase(g_blips.begin() + i);
            changed = true;
        } else {
            ++i;
        }
    }
    int added = 0;
    for (size_t i = 0; i < want && !engine::blips::guardOff(); ++i) {
        const Shown& s = g_shown[i];
        bool have = false;
        for (const MarkerBlip& b : g_blips) if (b.idx == s.idx) { have = true; break; }
        if (have) continue;
        if (added >= kBlipsPerTick) { g_blipForce = true; break; }  // more to add: carry on next tick
        ++added;
        const int h = engine::blips::addGuarded(engine::Vec3{s.x, s.y, z}, blipStyle(s.group));
        if (h) { g_blips.push_back({s.idx, h}); ++g_blipAdds; changed = true; }
    }
    if (engine::blips::guardOff() && !g_blipOff) {
        g_blipOff = true;
        util::log("map: a blip native faulted; Map ESP blips are off for this session");
        blipsClear();
        g_blipForce = false;
        changed = false;
    }
    if (changed) blipsWrite();
}

// ---- settings, lifecycle, menu ------------------------------------------------------------------------
void save() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.seti("vis_map", S.enabled ? 1 : 0);
    for (int i = 0; i < G_COUNT; ++i)
        ini.seti(std::string("vis_map_") + kGroupKeys[i], S.group[i] ? 1 : 0);
    ini.seti("vis_map_range", S.range);
    ini.seti("vis_map_max", S.maxShown);
    ini.seti("vis_map_dist", S.showDist ? 1 : 0);
    ini.seti("vis_map_arrows", S.arrows ? 1 : 0);
    ini.seti("vis_map_style", S.style);
    ini.seti("vis_map_alpha", S.alpha);
    ini.seti("vis_map_radar", S.radarDots ? 1 : 0);
    ini.seti("vis_map_blips", S.blips ? 1 : 0);
    ini.seti("vis_map_blips_max", S.blipMax);
    ini.save(util::dataDir() + L"settings.ini", "Kerosene settings");
}

void buildRows(ui::Menu& m) {
    auto sv = [] { save(); };
    std::vector<std::string> groups;
    for (int i = 0; i < G_COUNT; ++i) groups.push_back(i18n::tr(kGroupNames[i]));
    std::vector<std::string> styles;
    for (int i = 0; i < kStyleCount; ++i) styles.push_back(i18n::tr(kStyleNames[i]));
    if (g_missing)
        m.info(i18n::tr("Map markers"), i18n::tr("Copy mapmarkers.txt into mods\\Kerosene to use this page."),
               [] { return i18n::tr("file missing"); })
            .na();
    else
        m.info(i18n::tr("Map markers"), i18n::tr("Open GTA 6 Map / gtadb.org markers, CC BY 4.0."),
               [] { return util::fmt(i18n::tr("%zu markers").c_str(), g_markers.size()); });
    m.toggle(i18n::tr("Map ESP"), &S.enabled,
             i18n::tr("Static world markers around you, from mods\\Kerosene\\mapmarkers.txt."), sv)
        .toggle(groups[G_LOOT], &S.group[G_LOOT], i18n::tr("Show the loot markers (gold)."), sv)
        .toggle(groups[G_COLLECTIBLE], &S.group[G_COLLECTIBLE], i18n::tr("Show the collectible markers (cyan)."), sv)
        .toggle(groups[G_WEAPON], &S.group[G_WEAPON], i18n::tr("Show the weapon markers (orange)."), sv)
        .toggle(groups[G_ACTIVITY], &S.group[G_ACTIVITY], i18n::tr("Show the activity markers (light green)."), sv)
        .toggle(groups[G_OTHER], &S.group[G_OTHER], i18n::tr("Show the other markers (grey)."), sv)
        .integer(i18n::tr("Range"), &S.range, 25, 1000, 25, "%d m", i18n::tr("Only markers this close are selected."), sv)
        .integer(i18n::tr("Max shown"), &S.maxShown, 10, 60, 5, "%d", i18n::tr("Nearest markers drawn."), sv)
        .toggle(i18n::tr("Show distance"), &S.showDist, i18n::tr("Append \"NN m\" to the marker label."), sv)
        .toggle(i18n::tr("Off-screen arrows"), &S.arrows, i18n::tr("Show an edge arrow toward markers you can't see."), sv)
        .toggle(i18n::tr("Show on Radar"), &S.radarDots,
                i18n::tr("Small dots in the group colours on Kerosene's overlay radar (Visuals > Radar must be on)."), sv)
        .toggle(i18n::tr("Game Map Blips"), &S.blips,
                i18n::tr("The nearest markers as the game's own blips on the minimap and pause map. Group colours via blip styles."),
                sv)
        .integer(i18n::tr("Max blips"), &S.blipMax, 10, 60, 5, "%d",
                 i18n::tr("Most game blips Map ESP makes at once (nearest markers first)."), sv)
        .list(i18n::tr("Marker style"), &S.style, styles,
              i18n::tr("Dot, corner ticks, a full frame, or just the label."), sv)
        .integer(i18n::tr("Marker opacity"), &S.alpha, 20, 100, 10, "%d %%",
                 i18n::tr("Marker and label opacity, per cent."), sv);
}

}  // namespace

void load() {
    util::Ini ini;
    if (ini.load(util::dataDir() + L"settings.ini")) {
        S.enabled = ini.geti("vis_map", 0) != 0;
        for (int i = 0; i < G_COUNT; ++i)
            S.group[i] = ini.geti(std::string("vis_map_") + kGroupKeys[i], i == G_OTHER ? 0 : 1) != 0;
        S.range = std::max(25, std::min(1000, ini.geti("vis_map_range", 150)));
        S.maxShown = std::max(10, std::min(60, ini.geti("vis_map_max", 30)));
        S.showDist = ini.geti("vis_map_dist", 1) != 0;
        S.arrows = ini.geti("vis_map_arrows", 0) != 0;
        S.style = std::max(0, std::min(kStyleCount - 1, ini.geti("vis_map_style", 0)));
        S.alpha = std::max(20, std::min(100, ini.geti("vis_map_alpha", 60)));
        S.radarDots = ini.geti("vis_map_radar", 0) != 0;
        S.blips = ini.geti("vis_map_blips", 0) != 0;
        S.blipMax = std::max(10, std::min(60, ini.geti("vis_map_blips_max", 30)));
    }
    loadData();  // the data file itself: once, when Kerosene starts
}

bool radarOn() { return S.enabled && S.radarDots && !g_shown.empty(); }

void forRadar(const std::function<void(float, float, uint32_t)>& fn) {
    int n = 0;
    for (const Shown& s : g_shown) {
        if (n++ >= S.maxShown) break;  // the same markers the overlay draws
        fn(s.x, s.y, kGroupColours[s.group]);
    }
}

void tick(double now) {
    const Ped me = game::me();
    if (!g_blipFirst) g_blipFirst = now;
    // Blips from a copy of Kerosene that was hot-reloaded: once, ~10 s after start, when the player exists.
    if (!g_blipLeftoversDone && now - g_blipFirst > 10.0 && me.valid()) {
        if (util::fileExists(blipFile()) && engine::blips::available()) blipsLeftovers();
        g_blipLeftoversDone = true;
    }
    if (!S.enabled || !g_loaded || g_markers.empty()) {
        if (!g_shown.empty()) g_shown.clear();
        if (g_scan.active) { g_scan.active = false; g_scan.cands.clear(); }
        blipsClear();
        g_statSince = 0;
        g_earlyLogged = 0;
        return;
    }
    if (!me.valid()) { blipsClear(); return; }
    const double t0 = qpcMs();
    if (!g_scan.active && now >= g_nextScan) beginScan(game::coords(me));
    const bool published = g_scan.active && stepScan(now);
    // Blips follow the same rules as Visuals' minimap blips: gone when off, in Clean Recording Mode (unless it is
    // set to show there), and once a native has faulted.
    if (!S.blips || g_blipOff || !engine::blips::available() || (ui::hidden() && !visuals::showInClean()))
        blipsClear();
    else
        blipsSync(published, game::coords(me).z);
    const double ms = qpcMs() - t0;
    g_tickTotal += ms;
    ++g_tickCount;
    if (ms > g_tickMax) g_tickMax = ms;
    if (!g_statSince) g_statSince = now;
    const double window = g_earlyLogged ? 30.0 : 5.0;
    if (now - g_statSince >= window) {
        util::log("map: tick %.1f ms total, %.3f ms avg, %.3f ms max; scan %.1f ms; %d passes, %d shown, %zu markers; blips %zu (+%d -%d)",
                  g_tickTotal, g_tickCount ? g_tickTotal / g_tickCount : 0.0, g_tickMax, g_scanMs, g_passes,
                  int(g_shown.size()), g_markers.size(), g_blips.size(), g_blipAdds, g_blipRemoves);
        g_lastMax = g_tickMax;
        g_statSince = now;
        g_tickTotal = g_tickMax = g_scanMs = 0;
        g_tickCount = g_passes = 0;
        g_blipAdds = g_blipRemoves = 0;
        g_earlyLogged = 1;
    }
}

void draw() {
    drawMarkers();
}

void reset() {
    const bool had = S.enabled || S.arrows || S.radarDots || S.blips;
    S.enabled = false;
    S.radarDots = false;
    S.blips = false;
    blipsClear();  // Turn Everything Off / Unload: the game's blips go too
    g_shown.clear();
    g_scan.active = false;
    g_scan.cands.clear();
    if (had) save();
}

// DLL detach: loader lock, no natives and no files. The marker list is only forgotten. Blips the game still holds are
// taken away by the next copy (mapesp_blips.txt), as for Visuals' minimap blips.
void shutdown() {
    g_shown.clear();
    g_scan.active = false;
    g_scan.cands.clear();
    g_blips.clear();
}

int buildMenu(int visualsMenu) {
    const int id = ui::create(i18n::tr("Map ESP").c_str(), "mapesp");
    ui::get(id).rebuild = [](ui::Menu& m) { buildRows(m); };
    if (visualsMenu >= 0)
        ui::get(visualsMenu).link(i18n::tr("Map ESP"), id,
                                  i18n::tr("Static loot, collectible, weapon and activity markers from the Open GTA 6 Map data."));
    return id;
}

}  // namespace mapesp
