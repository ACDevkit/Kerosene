// Kerosene - where the mission's objective is (0.15.1): Teleport to Objective, and Visuals > Objective Marker.
//
// No native lists the map's blips, so this looks through the list the game's own minimap draws from. It only reads: the
// layout was read in the 1.0.2.1 executable, with Menyoo's src/hook.rs as a guide (menyoo-dx12 4.3.1, MIT, Copyright (c)
// 2026 joeplenty, see release/THIRD-PARTY.txt). The place itself comes from GET_BLIP_COORDS, so one that moves is followed.
//
//   An objective  is a blip in one of the styles the game has for them (kMain, kSecondary). What the minimap leaves out,
//                 hidden or on its way out, doesn't count, nor do Kerosene's own blips and an addon's markers.
//   The main one  isn't in a secondary style, unless there are only those. Of several it's the one the map's line leads
//                 to (a blip's line: your waypoint has its own), or without a line the one nearest to you.
//   No such blip  but a line: the end of the line.
#include "kerosene.h"
#include "undo.h"

#include <cmath>
#include <cstring>

namespace objective {
namespace {
// The first five are the ones the game's code pairs with its objective markers.
constexpr uint32_t kMain[] = {0x1857A152u,        // blip_style_objective
                              0x11E99D5Eu,        // blip_style_objective_kill_target
                              0xED9B5A10u};       // the one for an area (objective_marker_area_primary; its name isn't known)
constexpr uint32_t kSecondary[] = {0x25C1C0DDu,   // blip_style_objective_secondary
                                   0x3E772F40u,   // the one for an area (objective_marker_area_secondary)
                                   0x0C19DA63u,   // blip_style_objective_minor and
                                   0x3EE98B8Eu};  // blip_style_loot_objective: in the game's map data (src/lab.cpp has them)

constexpr uint32_t kBlips = 0x7BC6828, kLines = 0x7BC7E88;  // pointers in the game's image: its blips, the lines on the map
struct Code { uint32_t at; uint8_t bytes[8]; };
constexpr Code kReaders[] = {{0xC1A91C, {0x48, 0x8B, 0x0D, 0x05, 0xBF, 0xFA, 0x06, 0x89}},   // mov rcx, [kBlips]
                             {0x936F40, {0x48, 0x8B, 0x15, 0x41, 0x0F, 0x29, 0x07, 0x48}}};  // mov rdx, [kLines]
constexpr uint32_t kCircle = 0x66247C0, kBox = 0x61976A0;  // what a blip's place object begins with when it's an area
constexpr uint64_t kBlipCoords = 0x684259FCDFE3CE68ull, kLineFound = 0x41605FF979625534ull, kOnEntity = 0x7072A1E116098987ull;

// Guarded in the game (no C++ objects in it: SEH rules); in the simulator the image is a test's.
#if defined(_WIN32) && defined(_MSC_VER)
uintptr_t image() { return reinterpret_cast<uintptr_t>(getGameBase()); }
bool peek(uintptr_t at, void* to, size_t n) {
    bool ok = false;
    __try {
        memcpy(to, reinterpret_cast<const void*>(at), n);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return ok;
}
#else
uintptr_t g_testImage = 0;
uintptr_t image() { return g_testImage; }
bool peek(uintptr_t at, void* to, size_t n) { return at && memcpy(to, reinterpret_cast<const void*>(at), n); }
#endif
template <class T> T field(const uint8_t* p, size_t at) {
    T v;
    memcpy(&v, p + at, sizeof v);
    return v;
}
template <size_t N> bool in(const uint32_t (&styles)[N], uint32_t style) {
    return std::find(styles, styles + N, style) != styles + N;
}
float flat(const Vector3& a, const Vector3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

// How far an area reaches from its middle: a circle's radius, for a box as far as its corners (which way it's turned isn't
// known): nobody who's in it is taken anywhere. A point, or someone: 0.
float reach(uintptr_t place) {
    uintptr_t kind = 0;
    float size[2] = {};
    if (!peek(place, &kind, sizeof kind)) return 0.f;
    if (kind == image() + kCircle && peek(place + 0x30, size, sizeof(float))) return size[0];
    if (kind == image() + kBox && peek(place + 0x40, size, sizeof size)) return std::hypot(size[0], size[1]) / 2.f;
    return 0.f;
}

struct Found { int blip; bool main; float radius; };
std::vector<Found> onMap() {
    std::vector<Found> out;
    uintptr_t list = 0;
    uint8_t head[0x34];  // +0 the first blip, +8 a blip's size, +0xC how many fit, +0x28 a word for each, +0x30 its bits "in use"
    if (!peek(image() + kBlips, &list, sizeof list) || !list || !peek(list, head, sizeof head)) return out;
    const uint32_t size = field<uint32_t>(head, 8), fit = field<uint32_t>(head, 0xC), inUse = field<uint32_t>(head, 0x30);
    uint8_t b[0x150];  // a blip: +0x88 its style, +0xB0 its place, +0x114 flags, +0x140 its id, +0x14A being removed
    if (size < sizeof b || size > 0x1000 || !fit || fit > 0x4000 || !inUse) return out;
    std::vector<uint32_t> words(fit);
    if (!peek(field<uintptr_t>(head, 0x28), words.data(), fit * sizeof(uint32_t))) return out;
    for (uint32_t i = 0; i < fit; ++i) {
        if ((words[i] & inUse) != inUse || !peek(field<uintptr_t>(head, 0) + uintptr_t(i) * size, b, sizeof b)) continue;
        if (b[0x14A] || (field<uint16_t>(b, 0x114) & 0x2023) != 3) continue;  // the minimap's own test
        const uint32_t style = field<uint32_t>(b, 0x88);
        const bool main = in(kMain, style);
        if (main || in(kSecondary, style)) out.push_back({field<int>(b, 0x140), main, main ? reach(field<uintptr_t>(b, 0xB0)) : 0.f});
    }
    return out;
}

// The far end of the line the map draws to a blip.
bool lineEnd(const Vector3& me, Vector3* out) {
    uintptr_t gps = 0, line = 0;
    int points = 0;
    float a[3], b[3];
    if (!PATHFIND::GET_GPS_BLIP_ROUTE_FOUND() || !peek(image() + kLines, &gps, sizeof gps) || !gps ||
        !peek(gps + 0x30, &line, sizeof line) || !line) return false;
    line += 0x2FB90 + 0x10;  // the second line's points (the first line is your waypoint's): how many, then from +0x90 on
    if (!peek(line, &points, sizeof points) || points < 2 || points > 2561 || !peek(line + 0x90, a, sizeof a) ||
        !peek(line + 0x90 + 16 * size_t(points - 1), b, sizeof b)) return false;
    const Vector3 first = game::vec(a[0], a[1], a[2]), last = game::vec(b[0], b[1], b[2]);
    *out = flat(last, me) >= flat(first, me) ? last : first;
    return std::isfinite(out->x) && std::isfinite(out->y) && std::isfinite(out->z);
}

struct Goal { bool there = false; int blip = 0; Vector3 at{}; };  // blip 0: the line's end
std::vector<Main> g_mains;
Goal look() {
    Goal g;
    const Vector3 me = game::coords(game::mover());
    const bool line = lineEnd(me, &g.at);
    g.there = line;
    const Vector3 from = g.there ? g.at : me;
    float best = 0.f;
    bool main = false;
    for (const Found& f : onMap()) {
        if (visuals::ownBlip(f.blip) || undo::isMarker(f.blip)) continue;
        const Vector3 at = HUD::GET_BLIP_COORDS(f.blip);
        if (f.main) g_mains.push_back({f.blip, toVec3(at), f.radius, MAP::_IS_BLIP_ATTACHED_TO_ANY_ENTITY(f.blip) != FALSE});
        const float d = flat(at, from);
        if (g.blip && (f.main != main ? main : d >= best)) continue;
        g.there = true;
        g.blip = f.blip;
        main = f.main;
        best = d;
    }
    if (g_mains.empty() && line) g_mains.push_back({0, toVec3(g.at), 0.f, false});
    return g;
}
Goal g_goal;
double g_next = 0;
void lookNow(double now) {
    g_next = now + 0.5;
    g_mains.clear();
    g_goal = supported() ? look() : Goal{};
}
}  // namespace

bool supported() {
    if (getGameVersion() != KEROSENE_GAME_BUILD || !image() || !game::nativeOk(kBlipCoords) || !game::nativeOk(kLineFound) ||
        !game::nativeOk(kOnEntity)) return false;
    uint8_t now[8];
    for (const Code& c : kReaders)
        if (!peek(image() + c.at, now, sizeof now) || memcmp(now, c.bytes, sizeof now)) return false;
    return true;
}

bool find(engine::Vec3* out) {
    const double now = util::now();
    if (now >= g_next) lookNow(now);  // twice a second; the place of the one found every time
    if (!g_goal.there) return false;
    const Vector3 at = g_goal.blip ? HUD::GET_BLIP_COORDS(g_goal.blip) : g_goal.at;
    *out = toVec3(at);
    return at.x != 0.f || at.y != 0.f;  // 0, 0, 0: the blip is gone
}

const std::vector<Main>& mains() {
    lookNow(util::now());
    return g_mains;
}

#if !(defined(_WIN32) && defined(_MSC_VER))
void setTestImage(void* p) { g_testImage = reinterpret_cast<uintptr_t>(p); g_next = 0; }  // simulator only
#endif
}  // namespace objective
