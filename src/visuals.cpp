// Kerosene - Visuals: ESP for peds and vehicles, waypoint marker, crosshair, radar and an info panel, drawn on
// ViceHook's overlay. On the engine (core.h + engine.h only, no hook code; see ENGINE.md).
//
// Everything is built on calls already proven in game: GET_SCREEN_COORD_FROM_WORLD_COORD (NPC Inspector marker),
// the nearby ped / vehicle scan (World, NPC Inspector), health, position and IS_PED_IN_COMBAT (Bodyguards), the
// waypoint pair (Teleport to Waypoint) and the rendered camera (freecam). The one unverified call is
// IS_PLAYER_FREE_AIMING, behind the crosshair's "Only When Aiming" (EXP).
//
// What gets drawn is chosen, never "everything": each kind has its own switch, category filters, a maximum
// distance and a maximum count (the nearest that pass the filters). The scan runs 4 times a second and spreads
// through the peds' own nearby lists (see discover()); each frame only re-reads positions and projects them.
//
// Recording: ViceHook draws in its own window on top of the game, so a recording of the game's own picture
// (OBS Game Capture) never contains Kerosene. Clean Recording Mode hides it all for display capture as before;
// Hide From Capture (EXP, ui::hideFromCapture) keeps it on your screen and out of captures and screenshots.
// "Show In Clean Mode" keeps the visuals drawn in clean mode (for use together with Hide From Capture).
//
// Settings: settings.ini, keys vis_*.
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <map>

namespace visuals {
namespace {
namespace ent = engine::entity;
using engine::Handle;
using engine::Vec3;

// ---- palette ----------------------------------------------------------------------------------
const char* const kColourNames[] = {"Theme Accent", "White", "Red", "Orange", "Yellow", "Green", "Cyan", "Blue", "Purple", "Pink", "Grey"};
const uint32_t kColours[] = {0, 0xFFFFFFFF, 0xFF4848FF, 0xFF9A2EFF, 0xFFE14AFF, 0x4CE06AFF, 0x3EE0F0FF, 0x4A90FFFF, 0xA66BFFFF, 0xFF6BC8FF, 0xA0A0A8FF};
constexpr int kColourCount = int(sizeof(kColours) / sizeof(kColours[0]));

// ---- ped categories (from the category in peds.txt) -------------------------------------------
enum PedCat { POLICE, GANG, CIVIL, ANIMAL, STORY, OTHER, GUARD, PEDCAT_COUNT };
const char* const kPedCatNames[] = {"Police", "Gang", "Civilian", "Animal", "Story", "Ped", "Bodyguard"};

// ---- vehicle categories (from vehicles.txt) and box sizes (length, width, height in m) ---------
enum VehCat { CARS, BIKES, AIR, BOATS, EMERGENCY, TRAILERS, VEHCAT_COUNT };
const float kVehDims[VEHCAT_COUNT][3] = {{4.6f, 2.0f, 1.5f}, {2.2f, 0.8f, 1.3f}, {12.f, 11.f, 4.f}, {7.f, 2.6f, 2.2f}, {5.4f, 2.2f, 2.2f}, {9.f, 2.6f, 3.6f}};

// ---- settings (settings.ini, vis_*) -----------------------------------------------------------
struct Settings {
    // Ped ESP
    bool ped = false;
    bool pedCat[PEDCAT_COUNT] = {true, true, true, false, true, true, true};
    bool pedHostileOnly = false, pedDead = false, pedInVehicles = false, pedArrows = true;
    int pedDist = 100, pedMax = 15;
    int pedBox = 2;  // 0 off, 1 full, 2 corners
    bool pedType = true, pedName = false, pedDistance = true, pedHealth = true, pedTracer = false, pedHead = false;
    // Vehicle ESP
    bool veh = false;
    bool vehCat[VEHCAT_COUNT] = {true, true, true, true, true, false};
    int vehDist = 150, vehMax = 10;
    int vehBox = 2;
    bool vehName = true, vehDistance = true, vehHealth = false, vehTracer = false;
    // Waypoint
    bool wp = false, wpDistance = true, wpArrow = true;
    // Crosshair
    bool ch = false, chOutline = true, chAiming = false;
    int chStyle = 2, chSize = 7, chThick = 2, chGap = 3;
    // Radar
    bool radar = false, radarRotate = true, radarPeds = true, radarVehicles = true, radarWaypoint = true;
    int radarPlace = 0, radarSize = 1, radarRange = 1;
    // Info panel
    bool info = false, infoCoords = true, infoHeading = true, infoSpeed = true, infoTime = true, infoFps = true,
         infoWanted = false, infoCounts = false;
    int infoPlace = 0, infoUnits = 0;
    // Style
    int textSize = 1, thick = 1, opacity = 100, tracerFrom = 0;
    bool outline = true, fade = true;
    int colPed[PEDCAT_COUNT] = {7, 2, 1, 5, 4, 10, 6};  // Blue, Red, White, Green, Yellow, Grey, Cyan
    int colHostile = 3, colVeh = 6, colWaypoint = 0, colCrosshair = 5, colRadar = 0;
    // Recording
    bool hideCapture = false, showInClean = false;
};
Settings S;

const char* const kBoxNames[] = {"Off", "Full Box", "Corners"};
const char* const kTextNames[] = {"Small", "Medium", "Large"};
const float kTextSizes[] = {0.0115f, 0.0135f, 0.0160f};
const char* const kTracerNames[] = {"Bottom", "Centre", "Top"};
const char* const kChStyleNames[] = {"Dot", "Cross", "Cross + Dot", "T-Shape", "Square"};
const char* const kCornerNames[] = {"Top Right", "Bottom Right", "Top Left", "Bottom Left"};
const char* const kRadarSizeNames[] = {"Small", "Medium", "Large"};
const float kRadarSizes[] = {0.16f, 0.21f, 0.27f};
const char* const kRangeNames[] = {"50 m", "100 m", "200 m", "400 m"};
const float kRanges[] = {50.f, 100.f, 200.f, 400.f};
const char* const kInfoPlaceNames[] = {"Top Right", "Bottom Right", "Top Centre", "Bottom Centre"};
const char* const kUnitNames[] = {"mph", "km/h"};

std::wstring iniPath() { return util::dataDir() + L"settings.ini"; }

// One table for loading and saving every setting.
struct BoolKey { const char* key; bool* v; };
struct IntKey { const char* key; int* v; int mn, mx; };
std::vector<BoolKey> boolKeys() {
    std::vector<BoolKey> k = {
        {"vis_ped", &S.ped}, {"vis_ped_hostile_only", &S.pedHostileOnly}, {"vis_ped_dead", &S.pedDead},
        {"vis_ped_in_vehicles", &S.pedInVehicles}, {"vis_ped_arrows", &S.pedArrows}, {"vis_ped_type", &S.pedType},
        {"vis_ped_name", &S.pedName}, {"vis_ped_distance", &S.pedDistance}, {"vis_ped_health", &S.pedHealth},
        {"vis_ped_tracer", &S.pedTracer}, {"vis_ped_head", &S.pedHead},
        {"vis_veh", &S.veh}, {"vis_veh_name", &S.vehName}, {"vis_veh_distance", &S.vehDistance},
        {"vis_veh_health", &S.vehHealth}, {"vis_veh_tracer", &S.vehTracer},
        {"vis_wp", &S.wp}, {"vis_wp_distance", &S.wpDistance}, {"vis_wp_arrow", &S.wpArrow},
        {"vis_ch", &S.ch}, {"vis_ch_outline", &S.chOutline}, {"vis_ch_aiming", &S.chAiming},
        {"vis_radar", &S.radar}, {"vis_radar_rotate", &S.radarRotate}, {"vis_radar_peds", &S.radarPeds},
        {"vis_radar_vehicles", &S.radarVehicles}, {"vis_radar_waypoint", &S.radarWaypoint},
        {"vis_info", &S.info}, {"vis_info_coords", &S.infoCoords}, {"vis_info_heading", &S.infoHeading},
        {"vis_info_speed", &S.infoSpeed}, {"vis_info_time", &S.infoTime}, {"vis_info_fps", &S.infoFps},
        {"vis_info_wanted", &S.infoWanted}, {"vis_info_counts", &S.infoCounts},
        {"vis_outline", &S.outline}, {"vis_fade", &S.fade},
        {"vis_hide_capture", &S.hideCapture}, {"vis_show_in_clean", &S.showInClean},
    };
    static const char* const pc[PEDCAT_COUNT] = {"vis_ped_police", "vis_ped_gangs", "vis_ped_civilians", "vis_ped_animals",
                                                  "vis_ped_story", "vis_ped_other", "vis_ped_bodyguards"};
    for (int i = 0; i < PEDCAT_COUNT; ++i) k.push_back({pc[i], &S.pedCat[i]});
    static const char* const vc[VEHCAT_COUNT] = {"vis_veh_cars", "vis_veh_bikes", "vis_veh_air", "vis_veh_boats",
                                                 "vis_veh_emergency", "vis_veh_trailers"};
    for (int i = 0; i < VEHCAT_COUNT; ++i) k.push_back({vc[i], &S.vehCat[i]});
    return k;
}
std::vector<IntKey> intKeys() {
    std::vector<IntKey> k = {
        {"vis_ped_dist", &S.pedDist, 10, 500}, {"vis_ped_max", &S.pedMax, 1, 64}, {"vis_ped_box", &S.pedBox, 0, 2},
        {"vis_veh_dist", &S.vehDist, 10, 500}, {"vis_veh_max", &S.vehMax, 1, 48}, {"vis_veh_box", &S.vehBox, 0, 2},
        {"vis_ch_style", &S.chStyle, 0, 4}, {"vis_ch_size", &S.chSize, 1, 30}, {"vis_ch_thick", &S.chThick, 1, 6},
        {"vis_ch_gap", &S.chGap, 0, 16},
        {"vis_radar_place", &S.radarPlace, 0, 3}, {"vis_radar_size", &S.radarSize, 0, 2}, {"vis_radar_range", &S.radarRange, 0, 3},
        {"vis_info_place", &S.infoPlace, 0, 3}, {"vis_info_units", &S.infoUnits, 0, 1},
        {"vis_text_size", &S.textSize, 0, 2}, {"vis_thickness", &S.thick, 1, 4}, {"vis_opacity", &S.opacity, 20, 100},
        {"vis_tracer_from", &S.tracerFrom, 0, 2},
        {"vis_col_hostile", &S.colHostile, 0, kColourCount - 1}, {"vis_col_vehicles", &S.colVeh, 0, kColourCount - 1},
        {"vis_col_waypoint", &S.colWaypoint, 0, kColourCount - 1}, {"vis_col_crosshair", &S.colCrosshair, 0, kColourCount - 1},
        {"vis_col_radar", &S.colRadar, 0, kColourCount - 1},
    };
    static const char* const pc[PEDCAT_COUNT] = {"vis_col_police", "vis_col_gangs", "vis_col_civilians", "vis_col_animals",
                                                  "vis_col_story", "vis_col_other", "vis_col_bodyguards"};
    for (int i = 0; i < PEDCAT_COUNT; ++i) k.push_back({pc[i], &S.colPed[i], 0, kColourCount - 1});
    return k;
}

void save() {
    util::Ini ini;
    ini.load(iniPath());  // keep everything else in settings.ini
    for (const BoolKey& b : boolKeys()) ini.seti(b.key, *b.v ? 1 : 0);
    for (const IntKey& i : intKeys()) ini.seti(i.key, *i.v);
    ini.save(iniPath(), "Kerosene settings");
}

// ---- scan (4 times a second) ------------------------------------------------------------------
struct PedEntry { Handle h; int cat = OTHER; bool hostile = false; std::string name; float d = 0; };
struct VehEntry { Handle h; int cat = CARS; std::string name; float d = 0; };
std::vector<PedEntry> g_peds;
std::vector<VehEntry> g_vehs;
double g_nextScan = 0;
std::map<uint64_t, std::pair<int, std::string>> g_pedInfo, g_vehInfo;  // model key -> category, display name

// By model, worked out once: the category in peds.txt, and any ped the game says isn't human is an animal
// (pigeons and other birds aren't all in the list, and would otherwise count as "Other Peds").
std::pair<int, std::string> pedInfo(uint64_t key, const Handle& sample) {
    auto it = g_pedInfo.find(key);
    if (it != g_pedInfo.end()) return it->second;
    int cat = OTHER;
    std::string name;
    if (const models::Model* m = models::find(models::PEDS, key)) {
        const std::string& c = m->category;
        if (c == "Police & Law") cat = POLICE;
        else if (c == "Gangs") cat = GANG;
        else if (c == "Ambient Female" || c == "Ambient Male" || c == "Service & Workers") cat = CIVIL;
        else if (c == "Animals") cat = ANIMAL;
        else if (c == "Story Characters" || c == "Player & Protagonists") cat = STORY;
        name = models::prettyName(m->name);
    }
    if (cat != ANIMAL && !engine::ped::isHuman(sample)) cat = ANIMAL;
    return g_pedInfo[key] = {cat, name};
}

std::pair<int, std::string> vehInfo(uint64_t key) {
    auto it = g_vehInfo.find(key);
    if (it != g_vehInfo.end()) return it->second;
    int cat = CARS;
    std::string name = "Vehicle";
    if (const models::Model* m = models::find(models::VEHICLES, key)) {
        const std::string& c = m->category;
        if (c == "Motorcycles & Bicycles") cat = BIKES;
        else if (c == "Helicopters" || c == "Planes") cat = AIR;
        else if (c == "Boats") cat = BOATS;
        else if (c == "Emergency & Military") cat = EMERGENCY;
        else if (c == "Trailers & Trains") cat = TRAILERS;
        name = models::prettyName(m->name);
    }
    return g_vehInfo[key] = {cat, name};
}

float radarRange() { return kRanges[S.radarRange]; }

// Finding what's around you. The player's own nearby list is short (the game keeps about 16 peds in it), so the
// search spreads: your list, then each scan the lists of 6 live, human peds already found, in turn. What's found is
// kept while it exists and stays in range, so the count and distance settings are what limit the ESP, not the
// game's short list. No GET_CLOSEST_* probes: GET_CLOSEST_VEHICLE faulted (0xC0000005) on load and blacked out the
// game (2026-12-05).
std::vector<Handle> g_knownPeds, g_knownVehs;
size_t g_pedCursor = 0;
// Nothing runs until you've been in control for this long: loading, respawning and character switches
// stream the world in, and that is when natives fault.
constexpr double kSettle = 10.0;
double g_readySince = -1;
Handle g_lastPlayer;
constexpr size_t kKnownCap = 400;

void addUnique(std::vector<Handle>& v, const Handle& h) {
    if (!h.valid() || v.size() >= kKnownCap) return;
    for (const Handle& o : v)
        if (o == h) return;
    v.push_back(h);
}

void prune(std::vector<Handle>& v, Vec3 at, float r) {
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Handle& h) {
                return r <= 0 || !ent::exists(h) || engine::dist(ent::position(h), at) > r * 1.15f;
            }), v.end());
}

void discover(const Handle& me, Vec3 at, float pedR, float vehR) {
    if (pedR > 0) for (const Handle& p : engine::world::pedsNear(me, 128)) addUnique(g_knownPeds, p);
    if (vehR > 0) for (const Handle& v : engine::world::vehiclesNear(me, 128)) addUnique(g_knownVehs, v);
    const size_t n = g_knownPeds.size();
    for (int k = 0; k < 6 && n > 0; ++k) {
        const Handle src = g_knownPeds[g_pedCursor++ % n];
        if (!ent::exists(src) || ent::isDead(src) || !engine::ped::isHuman(src)) continue;
        if (engine::dist(ent::position(src), at) > std::max(pedR, vehR)) continue;
        if (pedR > 0) for (const Handle& p : engine::world::pedsNear(src, 128)) addUnique(g_knownPeds, p);
        if (vehR > 0) for (const Handle& v : engine::world::vehiclesNear(src, 64)) addUnique(g_knownVehs, v);
    }
    prune(g_knownPeds, at, pedR);
    prune(g_knownVehs, at, vehR);
}

void scan() {
    const Handle me = engine::world::player();
    g_peds.clear();
    g_vehs.clear();
    if (!me.valid()) return;
    const Vec3 at = ent::position(me);
    float pedR = 0, vehR = 0;
    if (S.ped) pedR = float(S.pedDist);
    if (S.radar && S.radarPeds) pedR = std::max(pedR, radarRange());
    if (S.info && S.infoCounts) pedR = std::max(pedR, float(S.pedDist));
    if (S.veh) vehR = float(S.vehDist);
    if (S.radar && S.radarVehicles) vehR = std::max(vehR, radarRange());
    if (S.info && S.infoCounts) vehR = std::max(vehR, float(S.vehDist));
    discover(me, at, pedR, vehR);
    // Cheapest tests first: most of what's known is filtered by distance or type before the rest is asked.
    for (const Handle& p : g_knownPeds) {
        PedEntry e;
        e.h = p;
        e.d = engine::dist(ent::position(p), at);
        if (e.d > pedR) continue;
        const auto info = pedInfo(ent::model(p), p);
        e.cat = bodyguards::isBodyguard(p) ? GUARD : info.first;
        if (!S.pedCat[e.cat]) continue;
        if (!S.pedDead && ent::isDead(p)) continue;
        if (!S.pedInVehicles && engine::ped::vehicleUsing(p).valid()) continue;
        e.name = info.second;
        e.hostile = engine::ped::inCombatWith(p, me);
        if (S.pedHostileOnly && !e.hostile) continue;
        g_peds.push_back(e);
    }
    std::sort(g_peds.begin(), g_peds.end(), [](const PedEntry& a, const PedEntry& b) { return a.d < b.d; });
    for (const Handle& v : g_knownVehs) {
        VehEntry e;
        e.h = v;
        e.d = engine::dist(ent::position(v), at);
        if (e.d > vehR) continue;
        const auto info = vehInfo(ent::model(v));
        e.cat = info.first;
        if (!S.vehCat[e.cat]) continue;
        e.name = info.second;
        g_vehs.push_back(e);
    }
    std::sort(g_vehs.begin(), g_vehs.end(), [](const VehEntry& a, const VehEntry& b) { return a.d < b.d; });
}

// ---- frame counter (Info panel) ---------------------------------------------------------------
int g_frames = 0;
double g_fpsSince = 0;
float g_fps = 0;

// ---- drawing helpers --------------------------------------------------------------------------
uint32_t colour(int idx) {
    if (idx <= 0 || idx >= kColourCount) return (ui::accent() & 0xFFFFFF00u) | 0xFFu;
    return kColours[idx];
}
uint32_t alpha(uint32_t c, float a) {
    a = std::max(0.f, std::min(1.f, a));
    return (c & 0xFFFFFF00u) | uint32_t(float(c & 0xFFu) * a + 0.5f);
}
float baseAlpha() { return float(S.opacity) / 100.f; }
float textSize() { return kTextSizes[S.textSize]; }
float textW(const std::string& s, float size) { return float(util::utf8Len(s)) * size * 0.56f / ui::winAspect(); }

void label(const std::string& s, float x, float cy, uint32_t c, float a) {
    if (s.empty()) return;
    const float size = textSize();
    if (S.outline) ui::text(s, x + ui::PX(1), cy + ui::PY(1), size, alpha(0x000000FF, 0.75f * a), 1);
    ui::text(s, x, cy, size, alpha(c, a), 1);
}

// A rectangle edge or a corner bracket box, thickness in pixels, with an optional dark outline.
void boxShape(float x, float y, float w, float h, uint32_t c, float a, bool corners) {
    const float tx = ui::PX(float(S.thick)), ty = ui::PY(float(S.thick));
    auto shape = [&](float ox, float oy, float ex, float ey, uint32_t col) {
        const float X = x - ox, Y = y - oy, W = w + 2 * ox, H = h + 2 * oy, TX = tx + 2 * ox, TY = ty + 2 * oy;
        if (!corners) {
            ui::rect(X, Y, W, TY, col);
            ui::rect(X, Y + H - TY, W, TY, col);
            ui::rect(X, Y, TX, H, col);
            ui::rect(X + W - TX, Y, TX, H, col);
            return;
        }
        const float lx = W * 0.28f + ex, ly = H * 0.22f + ey;
        ui::rect(X, Y, lx, TY, col);             ui::rect(X, Y, TX, ly, col);
        ui::rect(X + W - lx, Y, lx, TY, col);    ui::rect(X + W - TX, Y, TX, ly, col);
        ui::rect(X, Y + H - TY, lx, TY, col);    ui::rect(X, Y + H - ly, TX, ly, col);
        ui::rect(X + W - lx, Y + H - TY, lx, TY, col); ui::rect(X + W - TX, Y + H - ly, TX, ly, col);
    };
    if (S.outline) shape(ui::PX(1), ui::PY(1), 0, 0, alpha(0x000000FF, 0.6f * a));
    shape(0, 0, 0, 0, alpha(c, a));
}

// A dotted line (the overlay draws rectangles only).
void dotted(float x0, float y0, float x1, float y1, uint32_t c, float a) {
    const float px = (x1 - x0) / ui::PX(1), py = (y1 - y0) / ui::PY(1);
    const int n = std::max(2, std::min(24, int(std::sqrt(px * px + py * py) / 16.f)));  // each dot is one overlay rectangle
    const float sx = ui::PX(float(S.thick + 1)), sy = ui::PY(float(S.thick + 1));
    for (int i = 0; i <= n; ++i) {
        const float t = float(i) / float(n);
        ui::rect(x0 + (x1 - x0) * t - sx * 0.5f, y0 + (y1 - y0) * t - sy * 0.5f, sx, sy, alpha(c, a));
    }
}

// Vertical health bar to the left of a box.
void healthBar(float x, float y, float h, int hp, int maxHp, float a) {
    if (maxHp <= 0) return;
    const float f = std::max(0.f, std::min(1.f, float(hp) / float(maxHp)));
    const float w = ui::PX(3), gap = ui::PX(4);
    const uint32_t c = f > 0.6f ? 0x4CE06AFF : f > 0.3f ? 0xFFE14AFF : 0xFF4848FF;
    ui::rect(x - gap - w - ui::PX(1), y - ui::PY(1), w + ui::PX(2), h + ui::PY(2), alpha(0x000000FF, 0.7f * a));
    ui::rect(x - gap - w, y + h * (1.f - f), w, h * f, alpha(c, a));
}

void tracerOrigin(float* x, float* y) {
    *x = 0.5f;
    *y = S.tracerFrom == 0 ? 1.f : S.tracerFrom == 1 ? 0.5f : 0.f;
}

// Where a point lies relative to where the camera looks: right and forward, in metres (ignores pitch).
void cameraLocal(Vec3 p, float* right, float* fwd) {
    const Vec3 c = engine::screen::cameraPosition();
    const float yaw = engine::screen::cameraYaw();
    const float dx = p.x - c.x, dy = p.y - c.y;
    *right = dx * std::cos(yaw) + dy * std::sin(yaw);
    *fwd = -dx * std::sin(yaw) + dy * std::cos(yaw);
}

// A marker on an ellipse near the screen edge, in the direction of something off screen.
void edgeArrow(Vec3 p, uint32_t c, float a, const std::string& text) {
    float r, f;
    cameraLocal(p, &r, &f);
    const float ang = std::atan2(r, f);
    const float x = 0.5f + std::sin(ang) * 0.44f, y = 0.5f - std::cos(ang) * 0.40f;
    const float s = ui::PX(9), sy = ui::PY(9);
    ui::rect(x - s * 0.5f - ui::PX(1), y - sy * 0.5f - ui::PY(1), s + ui::PX(2), sy + ui::PY(2), alpha(0x000000FF, 0.7f * a));
    ui::rect(x - s * 0.5f, y - sy * 0.5f, s, sy, alpha(c, a));
    if (!text.empty()) label(text, x, y + sy + textSize() * 0.6f, c, a);
}

std::string metres(float d) { return d >= 1000.f ? util::fmt("%.1f km", d / 1000.f) : util::fmt("%.0f m", d); }

// ---- the parts ----------------------------------------------------------------------------------
void drawPeds(Vec3 me) {
    int drawn = 0;
    float ox, oy;
    tracerOrigin(&ox, &oy);
    for (const PedEntry& e : g_peds) {
        if (drawn >= S.pedMax) break;
        if (!ent::exists(e.h)) continue;
        const Vec3 p = ent::position(e.h);
        const float d = engine::dist(p, me);
        if (d > float(S.pedDist)) continue;
        ++drawn;
        const uint32_t c = e.hostile ? colour(S.colHostile) : colour(S.colPed[e.cat]);
        const float a = baseAlpha() * (S.fade ? 1.f - 0.55f * d / float(S.pedDist) : 1.f);
        float hx, hy, fx, fy;
        const bool headOk = engine::screen::project({p.x, p.y, p.z + 0.85f}, &hx, &hy);
        const bool footOk = engine::screen::project({p.x, p.y, p.z - 1.0f}, &fx, &fy);
        if (!headOk || !footOk) {
            if (S.pedArrows && e.hostile) edgeArrow(p, c, a, metres(d));
            continue;
        }
        const float h = std::max(ui::PY(6), fy - hy), w = h * 0.42f / ui::winAspect();
        const float x = (hx + fx) * 0.5f - w * 0.5f, y = hy;
        if (S.pedBox) boxShape(x, y, w, h, c, a, S.pedBox == 2);
        if (S.pedHealth) healthBar(x, y, h, ent::health(e.h), ent::maxHealth(e.h), a);
        if (S.pedHead) ui::rect(hx - ui::PX(2), hy + h * 0.06f - ui::PY(2), ui::PX(4), ui::PY(4), alpha(c, a));
        if (S.pedTracer) dotted(ox, oy, (hx + fx) * 0.5f, S.tracerFrom == 2 ? hy : fy, c, a * 0.8f);
        // One label line (text is the overlay's costliest item): "Police  34 m", the model name on a second line.
        const float line = textSize() * 1.15f;
        std::string top;
        if (S.pedType) top = e.hostile ? std::string(kPedCatNames[e.cat]) + " (hostile)" : kPedCatNames[e.cat];
        if (S.pedDistance) top += (top.empty() ? "" : "  ") + metres(d);
        float ty = y - line * 0.6f;
        if (!top.empty()) { label(top, x + w * 0.5f, ty, c, a); ty -= line; }
        if (S.pedName && !e.name.empty()) label(e.name, x + w * 0.5f, ty, c, a);
    }
}

void drawVehicles(Vec3 me) {
    int drawn = 0;
    float ox, oy;
    tracerOrigin(&ox, &oy);
    const uint32_t c = colour(S.colVeh);
    for (const VehEntry& e : g_vehs) {
        if (drawn >= S.vehMax) break;
        if (!ent::exists(e.h)) continue;
        const Vec3 p = ent::position(e.h);
        const float d = engine::dist(p, me);
        if (d > float(S.vehDist)) continue;
        ++drawn;
        const float a = baseAlpha() * (S.fade ? 1.f - 0.55f * d / float(S.vehDist) : 1.f);
        // The 8 corners of a box the size of this kind of vehicle, turned with it; the 2D box encloses them.
        const float* dim = kVehDims[e.cat];
        const float hd = ent::heading(e.h);
        const float fxv = -std::sin(hd), fyv = std::cos(hd), rxv = std::cos(hd), ryv = std::sin(hd);
        float x0 = 2, y0 = 2, x1 = -1, y1 = -1;
        int seen = 0;
        for (int i = 0; i < 8; ++i) {
            const float l = (i & 1 ? 0.5f : -0.5f) * dim[0], wv = (i & 2 ? 0.5f : -0.5f) * dim[1], z = i & 4 ? dim[2] - 0.6f : -0.6f;
            float sx, sy;
            if (!engine::screen::project({p.x + fxv * l + rxv * wv, p.y + fyv * l + ryv * wv, p.z + z}, &sx, &sy)) continue;
            ++seen;
            x0 = std::min(x0, sx); x1 = std::max(x1, sx);
            y0 = std::min(y0, sy); y1 = std::max(y1, sy);
        }
        if (seen < 4) continue;
        const float w = x1 - x0, h = y1 - y0;
        if (S.vehBox) boxShape(x0, y0, w, h, c, a, S.vehBox == 2);
        if (S.vehHealth) healthBar(x0, y0, h, ent::health(e.h), ent::maxHealth(e.h), a);
        if (S.vehTracer) dotted(ox, oy, x0 + w * 0.5f, S.tracerFrom == 2 ? y0 : y1, c, a * 0.8f);
        std::string top = S.vehName ? e.name : std::string();
        if (S.vehDistance) top += (top.empty() ? "" : "  ") + metres(d);
        if (!top.empty()) label(top, x0 + w * 0.5f, y0 - textSize() * 0.7f, c, a);
    }
}

void drawWaypoint(Vec3 me) {
    Vec3 w;
    if (!engine::world::waypoint(&w)) return;
    if (w.z == 0.f) w.z = me.z;  // not streamed in yet: use your height
    const float d = engine::dist2d(w, me);
    const uint32_t c = colour(S.colWaypoint);
    const float a = baseAlpha();
    float sx, sy;
    if (engine::screen::project({w.x, w.y, w.z + 2.f}, &sx, &sy)) {
        // A diamond from pixel rows.
        for (int r = -7; r <= 7; ++r) {
            const float half = ui::PX(float(8 - std::abs(r)));
            ui::rect(sx - half, sy + ui::PY(float(r)), half * 2.f, ui::PY(1), alpha(r == -7 || r == 7 ? 0x000000FF : c, a));
        }
        label("Waypoint", sx, sy - ui::PY(16), c, a);
        if (S.wpDistance) label(metres(d), sx, sy + ui::PY(18), c, a);
    } else if (S.wpArrow) {
        edgeArrow(w, c, a, S.wpDistance ? "Waypoint " + metres(d) : "Waypoint");
    }
}

void drawCrosshair() {
    if (S.chAiming && !engine::world::playerAiming()) return;
    const uint32_t c = alpha(colour(S.colCrosshair), baseAlpha());
    const uint32_t o = alpha(0x000000FF, 0.75f * baseAlpha());
    const float t = float(S.chThick), len = float(S.chSize), gap = float(S.chGap);
    auto bar = [&](float px, float py, float pw, float ph) {  // pixels from the centre
        if (S.chOutline) ui::rect(0.5f + ui::PX(px - 1), 0.5f + ui::PY(py - 1), ui::PX(pw + 2), ui::PY(ph + 2), o);
        ui::rect(0.5f + ui::PX(px), 0.5f + ui::PY(py), ui::PX(pw), ui::PY(ph), c);
    };
    const bool arms = S.chStyle == 1 || S.chStyle == 2 || S.chStyle == 3;
    if (arms) {
        bar(-gap - len, -t / 2, len, t);       // left
        bar(gap, -t / 2, len, t);              // right
        bar(-t / 2, gap, t, len);              // down
        if (S.chStyle != 3) bar(-t / 2, -gap - len, t, len);  // up (not on the T)
    }
    if (S.chStyle == 0 || S.chStyle == 2) bar(-t / 2 - 0.5f, -t / 2 - 0.5f, t + 1, t + 1);
    if (S.chStyle == 4) {
        const float r = len + gap;
        bar(-r, -r, 2 * r, t);
        bar(-r, r - t, 2 * r, t);
        bar(-r, -r, t, 2 * r);
        bar(r - t, -r, t, 2 * r);
    }
}

void radarRect(float* x, float* y, float* w, float* h) {
    const float aspect = ui::winAspect();
    *h = kRadarSizes[S.radarSize];
    *w = *h / aspect;
    const float mx = 0.020f / aspect;
    const bool right = S.radarPlace == 0 || S.radarPlace == 1, top = S.radarPlace == 0 || S.radarPlace == 2;
    *x = right ? 1.f - *w - mx : mx;
    *y = top ? 0.050f : 0.950f - *h;
}

void drawRadar(Vec3 me) {
    float x, y, w, h;
    radarRect(&x, &y, &w, &h);
    const float a = baseAlpha();
    const uint32_t frame = colour(S.colRadar);
    ui::rect(x, y, w, h, alpha(0x0A0713FF, 0.78f * a));
    ui::rect(x, y, w, ui::PY(2), alpha(frame, a));
    ui::rect(x, y + h * 0.5f, w, ui::PY(1), alpha(0xFFFFFFFF, 0.10f * a));
    ui::rect(x + w * 0.5f, y, ui::PX(1), h, alpha(0xFFFFFFFF, 0.10f * a));
    label(kRangeNames[S.radarRange], x + w - textW(kRangeNames[S.radarRange], textSize()) * 0.5f - ui::PX(6), y + h - textSize() * 0.8f, 0xFFFFFFFF, 0.6f * a);
    const float range = radarRange();
    const float yaw = S.radarRotate ? engine::screen::cameraYaw() : 0.f;
    const float cs = std::cos(yaw), sn = std::sin(yaw);
    const float cx = x + w * 0.5f, cy = y + h * 0.5f;
    // In the panel, or on its edge when clamp is set. Returns false when outside and not clamped.
    auto place = [&](Vec3 p, bool clamp, float* px, float* py) {
        const float dx = p.x - me.x, dy = p.y - me.y;
        float rr = dx * cs + dy * sn, ff = -dx * sn + dy * cs;
        float nx = rr / range, ny = ff / range;
        const float m = std::max(std::fabs(nx), std::fabs(ny));
        if (m > 0.94f) {
            if (!clamp) return false;
            nx *= 0.94f / m;
            ny *= 0.94f / m;
        }
        *px = cx + nx * w * 0.5f;
        *py = cy - ny * h * 0.5f;
        return true;
    };
    const float dot = 4.f;
    if (S.radarVehicles)
        for (const VehEntry& e : g_vehs) {
            if (!ent::exists(e.h)) continue;
            float px, py;
            if (!place(ent::position(e.h), false, &px, &py)) continue;
            ui::rect(px - ui::PX(dot), py - ui::PY(dot * 0.6f), ui::PX(dot * 2), ui::PY(dot * 1.2f), alpha(colour(S.colVeh), 0.8f * a));
        }
    if (S.radarPeds)
        for (const PedEntry& e : g_peds) {
            if (!ent::exists(e.h)) continue;
            float px, py;
            if (!place(ent::position(e.h), false, &px, &py)) continue;
            const uint32_t c = e.hostile ? colour(S.colHostile) : colour(S.colPed[e.cat]);
            ui::rect(px - ui::PX(dot * 0.5f), py - ui::PY(dot * 0.5f), ui::PX(dot), ui::PY(dot), alpha(c, a));
        }
    Vec3 wpt;
    if (S.radarWaypoint && engine::world::waypoint(&wpt)) {
        float px, py;
        place(wpt, true, &px, &py);
        ui::rect(px - ui::PX(4), py - ui::PY(4), ui::PX(8), ui::PY(8), alpha(0x000000FF, a));
        ui::rect(px - ui::PX(3), py - ui::PY(3), ui::PX(6), ui::PY(6), alpha(colour(S.colWaypoint), a));
    }
    // You: a small chevron pointing where the camera looks (up when the radar turns with the camera).
    float px = cx, py = cy;
    if (!S.radarRotate) {  // north up: point the chevron's tip in the camera's direction
        const float yw = engine::screen::cameraYaw();
        px = cx - std::sin(yw) * ui::PX(5);
        py = cy - std::cos(yw) * ui::PY(5);
    }
    for (int r = 0; r < 6; ++r) {
        const float half = ui::PX(float(r) * 0.8f + 1.f);
        ui::rect(cx - half, cy - ui::PY(3) + ui::PY(float(r)), half * 2.f, ui::PY(1), alpha(frame, a));
    }
    if (!S.radarRotate) ui::rect(px - ui::PX(1.5f), py - ui::PY(1.5f), ui::PX(3), ui::PY(3), alpha(0xFFFFFFFF, a));
}

const char* compass(float deg) {  // GTA heading: 0 north, counter-clockwise
    static const char* const k[] = {"N", "NW", "W", "SW", "S", "SE", "E", "NE"};
    return k[int(std::fmod(deg + 22.5f + 360.f, 360.f) / 45.f) % 8];
}

void drawInfo(Vec3 me, const Handle& player) {
    std::vector<std::string> lines;
    if (S.infoCoords) lines.push_back(util::fmt("X %.1f  Y %.1f  Z %.1f", me.x, me.y, me.z));
    if (S.infoHeading) {
        const float deg = std::fmod(ent::heading(player) * 57.29578f + 360.f, 360.f);
        lines.push_back(util::fmt("Heading %.0f° %s", deg, compass(deg)));
    }
    if (S.infoSpeed) {
        const Handle v = engine::world::playerVehicle();
        const float mps = ent::speed(v.valid() ? v : player);
        lines.push_back(util::fmt("Speed %.0f %s", mps * (S.infoUnits == 0 ? 2.2369363f : 3.6f), kUnitNames[S.infoUnits]));
    }
    if (S.infoTime) {
        int hh = 0, mm = 0;
        engine::world::clock(&hh, &mm);
        lines.push_back(util::fmt("Time %02d:%02d", hh, mm));
    }
    if (S.infoFps) lines.push_back(util::fmt("FPS %.0f", g_fps));
    if (S.infoWanted) lines.push_back(util::fmt("Wanted %d", engine::world::wantedLevel()));
    if (S.infoCounts) {
        int p = 0, v = 0;
        for (const PedEntry& e : g_peds) p += e.d <= float(S.pedDist);
        for (const VehEntry& e : g_vehs) v += e.d <= float(S.vehDist);
        lines.push_back(util::fmt("Peds %d  Vehicles %d", p, v));
    }
    if (lines.empty()) return;
    const float size = textSize(), line = size * 1.35f, pad = ui::PY(8);
    float w = 0;
    for (const std::string& l : lines) w = std::max(w, textW(l, size));
    w += ui::PX(20);
    const float h = line * float(lines.size()) + pad;
    float x = 1.f - w - 0.020f / ui::winAspect(), y = 0.050f;
    if (S.infoPlace == 1) y = 0.950f - h;
    if (S.infoPlace == 2) { x = 0.5f - w * 0.5f; y = 0.020f; }
    if (S.infoPlace == 3) { x = 0.5f - w * 0.5f; y = 0.975f - h; }
    // Stack under / over the radar when they share a corner.
    if (S.radar && (S.infoPlace == 0 || S.infoPlace == 1) && S.radarPlace == S.infoPlace) {
        float rx, ry, rw, rh;
        radarRect(&rx, &ry, &rw, &rh);
        x = rx + rw - w;
        y = S.infoPlace == 0 ? ry + rh + ui::PY(8) : ry - h - ui::PY(8);
    }
    const float a = baseAlpha();
    ui::rect(x, y, w, h, alpha(0x0A0713FF, 0.78f * a));
    ui::rect(x, y, ui::PX(2), h, alpha(ui::accent(), a));
    for (size_t i = 0; i < lines.size(); ++i)
        ui::text(lines[i], x + ui::PX(10), y + pad * 0.5f + line * (float(i) + 0.5f), size, alpha(0xFFFFFFFF, a), 0);
}

bool anyOn() { return S.ped || S.veh || S.wp || S.ch || S.radar || S.info; }
std::vector<std::string> names(const char* const* a, int n) { return std::vector<std::string>(a, a + n); }
}  // namespace

// ---- public -------------------------------------------------------------------------------------
void load() {
    util::Ini ini;
    if (ini.load(iniPath())) {
        for (const BoolKey& b : boolKeys()) *b.v = ini.geti(b.key, *b.v ? 1 : 0) != 0;
        for (const IntKey& i : intKeys()) *i.v = std::max(i.mn, std::min(i.mx, ini.geti(i.key, *i.v)));
    }
    if (S.hideCapture) ui::hideFromCapture(true);
}

void reset() {
    const bool had = anyOn() || S.hideCapture;
    S.ped = S.veh = S.wp = S.ch = S.radar = S.info = false;
    if (S.hideCapture) { S.hideCapture = false; ui::hideFromCapture(false); }
    g_peds.clear();
    g_vehs.clear();
    g_knownPeds.clear();
    g_knownVehs.clear();
    if (had) save();
}

void tick(double now) {
    ++g_frames;
    if (now - g_fpsSince >= 0.5) {
        g_fps = g_fpsSince > 0 ? float(g_frames / (now - g_fpsSince)) : 0.f;
        g_frames = 0;
        g_fpsSince = now;
    }
    if (!anyOn()) return;
    const Handle me = engine::world::player();
    if (!me.valid() || me != g_lastPlayer || ent::isDead(me)) {
        g_lastPlayer = me;
        g_readySince = -1;
        g_peds.clear();
        g_vehs.clear();
        g_knownPeds.clear();
        g_knownVehs.clear();
        return;
    }
    if (g_readySince < 0) g_readySince = now;
    if (now - g_readySince < kSettle) return;
    if (now >= g_nextScan) {
        g_nextScan = now + 0.25;
        scan();
    }
}

void draw() {
    if (!anyOn() || g_readySince < 0 || util::now() - g_readySince < kSettle) return;
    if (ui::hidden() && !S.showInClean) return;
    const Handle me = engine::world::player();
    if (!me.valid()) return;
    const Vec3 at = ent::position(me);
    if (S.veh) drawVehicles(at);
    if (S.ped) drawPeds(at);
    if (S.wp) drawWaypoint(at);
    if (S.radar) drawRadar(at);
    if (S.info) drawInfo(at, me);
    if (S.ch) drawCrosshair();
}

int buildMenu() {
    auto sv = [] { save(); };
    auto colours = names(kColourNames, kColourCount);

    const int pedM = ui::create("Ped ESP");
    ui::get(pedM)
        .toggle("Show Peds", &S.ped, "Boxes, labels and health over the peds around you that pass the filters below.", sv)
        .integer("Max Distance", &S.pedDist, 10, 500, 10, "%d m", "Peds further away are not drawn. The game only has peds loaded within a few hundred metres, so very far settings find no more.", sv)
        .integer("Max Peds Drawn", &S.pedMax, 1, 64, 1, "%d", "Only the nearest this many are drawn.", sv)
        .toggle("Police & Law", &S.pedCat[POLICE], "Show police, security and other law peds.", sv)
        .toggle("Gangs", &S.pedCat[GANG], "Show gang members.", sv)
        .toggle("Civilians & Workers", &S.pedCat[CIVIL], "Show ambient people and service workers.", sv)
        .toggle("Animals", &S.pedCat[ANIMAL], "Show animals: birds, dogs, fish and any other ped the game says isn't human.", sv)
        .toggle("Story Characters", &S.pedCat[STORY], "Show story characters.", sv)
        .toggle("Other Peds", &S.pedCat[OTHER], "Mission peds and people not in the lists.", sv)
        .toggle("Your Bodyguards", &S.pedCat[GUARD], "Show the guards from the Bodyguards page.", sv)
        .toggle("Only Hostile", &S.pedHostileOnly, "Only peds fighting you.", sv)
        .toggle("Include Dead", &S.pedDead, "Also draw dead peds.", sv)
        .toggle("Include Peds In Vehicles", &S.pedInVehicles, "Also draw drivers and passengers.", sv)
        .list("Box", &S.pedBox, names(kBoxNames, 3), "A full box, corner brackets or none.", sv)
        .toggle("Type", &S.pedType, "Police, Gang, Civilian... above the box (and \"hostile\" when fighting you).", sv)
        .toggle("Model Name", &S.pedName, "The ped's model name, when it's in the list.", sv)
        .toggle("Distance", &S.pedDistance, "Metres from you, beside the type.", sv)
        .toggle("Health Bar", &S.pedHealth, "Green to red, left of the box.", sv)
        .toggle("Tracer", &S.pedTracer, "A dotted line from the screen edge to the ped (origin in Colours & Style).", sv)
        .toggle("Head Dot", &S.pedHead, "A dot at the head.", sv)
        .toggle("Off-Screen Threat Arrows", &S.pedArrows, "Hostile peds you can't see show as a marker at the screen edge, toward them.", sv);

    const int vehM = ui::create("Vehicle ESP");
    ui::get(vehM)
        .toggle("Show Vehicles", &S.veh, "Boxes and labels over the vehicles around you that pass the filters below (not yours).", sv)
        .integer("Max Distance", &S.vehDist, 10, 500, 10, "%d m", "Vehicles further away are not drawn.", sv)
        .integer("Max Vehicles Drawn", &S.vehMax, 1, 48, 1, "%d", "Only the nearest this many are drawn.", sv)
        .toggle("Cars, SUVs & Trucks", &S.vehCat[CARS], "Every road vehicle not listed below.", sv)
        .toggle("Motorcycles & Bicycles", &S.vehCat[BIKES], "Two wheels.", sv)
        .toggle("Helicopters & Planes", &S.vehCat[AIR], "Aircraft.", sv)
        .toggle("Boats", &S.vehCat[BOATS], "Boats.", sv)
        .toggle("Emergency & Military", &S.vehCat[EMERGENCY], "Police cars, ambulances, fire trucks, military.", sv)
        .toggle("Trailers & Trains", &S.vehCat[TRAILERS], "Trailers, trains and carriages.", sv)
        .list("Box", &S.vehBox, names(kBoxNames, 3), "A full box, corner brackets or none. Sized by the kind of vehicle and turned with it.", sv)
        .toggle("Name", &S.vehName, "The vehicle's name.", sv)
        .toggle("Distance", &S.vehDistance, "Metres from you.", sv)
        .toggle("Health Bar", &S.vehHealth, "The vehicle's body health.", sv)
        .toggle("Tracer", &S.vehTracer, "A dotted line from the screen edge to the vehicle.", sv);

    const int wpM = ui::create("Waypoint Marker");
    ui::get(wpM)
        .toggle("Show Waypoint", &S.wp, "A marker in the world where your map waypoint is.", sv)
        .toggle("Distance", &S.wpDistance, "How far away it is.", sv)
        .toggle("Off-Screen Arrow", &S.wpArrow, "When it's behind you or off screen, a marker at the screen edge points to it.", sv);

    const int chM = ui::create("Crosshair");
    ui::get(chM)
        .toggle("Show Crosshair", &S.ch, "Your own crosshair in the middle of the screen.", sv)
        .list("Style", &S.chStyle, names(kChStyleNames, 5), "Dot, cross, cross with a dot, T-shape or square.", sv)
        .integer("Size", &S.chSize, 1, 30, 1, "%d px", "Arm length.", sv)
        .integer("Thickness", &S.chThick, 1, 6, 1, "%d px", "Line thickness.", sv)
        .integer("Gap", &S.chGap, 0, 16, 1, "%d px", "Space in the middle.", sv)
        .toggle("Outline", &S.chOutline, "A dark edge so it shows on bright scenes.", sv)
        .toggle("Only When Aiming", &S.chAiming, "Only while you aim a weapon (IS_PLAYER_FREE_AIMING, not yet verified in GTA VI).", sv).exp();

    const int radarM = ui::create("Radar");
    ui::get(radarM)
        .toggle("Show Radar", &S.radar, "A square radar with the peds, vehicles and waypoint around you.", sv)
        .list("Position", &S.radarPlace, names(kCornerNames, 4), "Which corner it sits in.", sv)
        .list("Size", &S.radarSize, names(kRadarSizeNames, 3), "How big it is.", sv)
        .list("Range", &S.radarRange, names(kRangeNames, 4), "Distance from the centre to the edge.", sv)
        .toggle("Turn With Camera", &S.radarRotate, "On: up is where you look. Off: north is up.", sv)
        .toggle("Peds", &S.radarPeds, "Peds as dots, with the Ped ESP filters and colours.", sv)
        .toggle("Vehicles", &S.radarVehicles, "Vehicles as small bars, with the Vehicle ESP filters.", sv)
        .toggle("Waypoint", &S.radarWaypoint, "Your waypoint, held on the edge when it's out of range.", sv);

    const int infoM = ui::create("Info Panel");
    ui::get(infoM)
        .toggle("Show Info Panel", &S.info, "A small panel with the lines below.", sv)
        .list("Position", &S.infoPlace, names(kInfoPlaceNames, 4), "Where it sits. In the radar's corner it stacks with the radar.", sv)
        .toggle("Coordinates", &S.infoCoords, "X, Y, Z.", sv)
        .toggle("Heading", &S.infoHeading, "Degrees and compass direction.", sv)
        .toggle("Speed", &S.infoSpeed, "Yours, or your vehicle's.", sv)
        .list("Speed Units", &S.infoUnits, names(kUnitNames, 2), "mph or km/h.", sv)
        .toggle("Game Time", &S.infoTime, "The in-game clock.", sv)
        .toggle("FPS", &S.infoFps, "Frames per second.", sv)
        .toggle("Wanted Level", &S.infoWanted, "Your stars. EXP: the engine reads them with the player index, which the native table disputes; compare with the HUD.", sv).exp()
        .toggle("Nearby Counts", &S.infoCounts, "Peds and vehicles within the ESP distances that pass the filters.", sv);

    const int styleM = ui::create("Colours & Style");
    ui::get(styleM)
        .list("Text Size", &S.textSize, names(kTextNames, 3), "Labels on the ESP, radar and info panel.", sv)
        .integer("Line Thickness", &S.thick, 1, 4, 1, "%d px", "Boxes and tracers.", sv)
        .integer("Opacity", &S.opacity, 20, 100, 5, "%d%%", "How solid everything is drawn.", sv)
        .toggle("Outline", &S.outline, "Dark edges behind boxes and text so they read on any background.", sv)
        .toggle("Fade With Distance", &S.fade, "Further things are drawn fainter.", sv)
        .list("Tracer Origin", &S.tracerFrom, names(kTracerNames, 3), "Where tracers start.", sv)
        .list("Police", &S.colPed[POLICE], colours, "Colour for police and law.", sv)
        .list("Gangs", &S.colPed[GANG], colours, "Colour for gang members.", sv)
        .list("Civilians", &S.colPed[CIVIL], colours, "Colour for ambient people and workers.", sv)
        .list("Animals", &S.colPed[ANIMAL], colours, "Colour for animals.", sv)
        .list("Story Characters", &S.colPed[STORY], colours, "Colour for story characters.", sv)
        .list("Other Peds", &S.colPed[OTHER], colours, "Colour for everyone else.", sv)
        .list("Bodyguards", &S.colPed[GUARD], colours, "Colour for your bodyguards.", sv)
        .list("Hostile", &S.colHostile, colours, "Any ped fighting you, whatever its type.", sv)
        .list("Vehicles", &S.colVeh, colours, "Colour for vehicles.", sv)
        .list("Waypoint", &S.colWaypoint, colours, "Colour for the waypoint marker.", sv)
        .list("Crosshair", &S.colCrosshair, colours, "Colour for the crosshair.", sv)
        .list("Radar Frame", &S.colRadar, colours, "Colour for the radar's edge and your marker.", sv);

    const int recM = ui::create("Recording & Capture");
    ui::get(recM)
        .toggle("Hide From Capture", &S.hideCapture,
                "You still see the menu and visuals, but screen recordings, display capture (OBS), screenshots and screen "
                "sharing don't. Windows 10 2004 or later. OBS Game Capture never records Kerosene anyway: it draws in its own window.",
                [] { ui::hideFromCapture(S.hideCapture); save(); })
        .exp()
        .val([] {
            const int st = ui::captureState();
            if (!S.hideCapture) return std::string();
            return std::string(st == 1 ? "Hidden" : st == -1 ? "Refused" : "Waiting");
        })
        .toggle("Show In Clean Mode", &S.showInClean,
                "Keep drawing the visuals while Clean Recording Mode is on. Use it with Hide From Capture, or they will be recorded.", sv)
        .info("Clean Recording Mode", "Hides everything Kerosene draws (menu closed). Switch it with its hotkey or in Menu Settings.",
              [] { return std::string(ui::settings.cleanMode ? "On" : "Off") + "  (" + ui::keyName(ui::hotkey(ui::Hotkey::CleanMode)) + ")"; });

    const int id = ui::create("Visuals");
    ui::get(id)
        .link("Ped ESP", pedM, "Boxes, type, name, distance, health and tracers over the peds you choose.")
        .link("Vehicle ESP", vehM, "Boxes, names and distance over the vehicles you choose.")
        .link("Waypoint Marker", wpM, "Your map waypoint in the world, with distance.")
        .link("Crosshair", chM, "Your own crosshair: style, size, gap, colour.")
        .link("Radar", radarM, "A radar of peds, vehicles and the waypoint around you.")
        .link("Info Panel", infoM, "Coordinates, heading, speed, game time, FPS.")
        .link("Colours & Style", styleM, "Colours by type, text size, thickness, opacity.")
        .link("Recording & Capture", recM, "Hide From Capture, and visuals in Clean Recording Mode.")
        .action("Turn All Visuals Off", "Switches every visual off (your settings stay).", [] {
            const bool cap = S.hideCapture;
            reset();
            if (cap) { S.hideCapture = true; ui::hideFromCapture(true); save(); }  // capture choice isn't a visual
            util::notify("Visuals off");
        });
    return id;
}

}  // namespace visuals
