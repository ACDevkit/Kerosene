// Kerosene - the room under the map: Vehicle > Test Room, and where the 3D
// Workshops open. A closed room of flat white panels (the game's own doors), 60 m under where you are, as big as the vehicle needs, with
// lamps over it. Nothing happens there: no traffic, no people.
//
// You (or the vehicle you drive) are held still while the room is built, moved in, and moved back to the exact spot you came
// from. That spot is noted on disk first, so a crash, a reload or a save made inside doesn't leave you down there. The note
// is for that place only: in another save, or anywhere else, nobody is moved. Whoever falls under the map with no room (a save
// made inside, loaded later) goes to the spot noted for that place, else to the nearest street.
//
// The building and moving wait for the game: a job on the worker fiber. tick (UI fiber) watches and draws the cabin's light.
// The room's own light comes from lamps, objects of the game: a light drawn by a script is missing in every frame the script
// misses, about one in a second, and the whole room blinked (seen in game). The cabin's still does, so it starts off.
//
// Quick and smooth: the walls and lamps are asked for all at once (one by one they took two seconds), the picture is dark for
// the moment you're moved, and a vehicle is put back exactly as it stood. Moved with SET_ENTITY_COORDS it ended up its own height
// too high and dropped, 0.8 m for a truck (measured in game).
#include "kerosene.h"
#include "room_layout.h"
#include "vhx.h"

#include <algorithm>
#include <cmath>

namespace testroom {
namespace {
constexpr uint64_t kPanel = 0x332C44D90000E4A5ull;  // prop_am_door_ind_01a_16m3x5m9x7m5
constexpr uint64_t kLamp = 0x2F07F5FBC22339E2ull;   // prop_am_light_panel_fluoro_02a, 0.7 x 1.5 m, shines down
constexpr uint64_t kHallLamp = 0xC60432507CBF0128ull;  // prop_am_light_highbay_02a, a bell 0.6 m wide, for tall rooms
constexpr uint64_t kBeamLamp = 0x1AB46F3800841B28ull;  // prop_am_light_search_01a, a searchlight: it shines 20 m and more
constexpr uint64_t kLampPower = 0x53A80D1BF83F0785ull;  // _SET_LIGHTS_INTENSITY_FOR_ENTITY
constexpr float kDeep = 60.f;
constexpr float kDryX = -2397.67f, kDryY = -5776.39f;  // no water under the map here (tried in game): for boats
const wchar_t* kStateFile = L"state.ini";

enum class State { Out, Going, In, Leaving };
State g_state = State::Out;
bool g_use = true, g_loaded = false, g_forWorkshop = false;
bool g_refused = false;  // no room for this opening of the workshop: it opens where you are, until its page is closed
bool g_leave = false;    // the way back failed: again as soon as it can
int g_light = 100, g_cabin = 0;
bool g_bright = false;   // the picture is held brighter, in the room
int g_done = 0, g_all = 0;  // panels and lamps, while it's built
double g_wanted = 0.;       // the workshop was last open (or may take until then)
int g_menu = -1, g_frame = 0;
double g_coverSince = 0., g_coverUntil = 0., g_coverAt = 0.;  // the picture is dark from .. till; last drawn
float g_dark = 0.f;

struct Room {
    roomplan::Plan plan;
    Vector3 floor{};             // the middle of the floor's surface
    std::vector<Object> pieces;  // as in the plan
    std::vector<Object> lamps;   // as in the plan, or none: the lights are drawn then
    size_t floors = 0;
    Vehicle car;                 // the one it was made for
    room::P3 middle{};           // the middle of its box, from its origin
    float up = 1.05f;            // its origin over the floor
};
float g_top = 0.f;               // the ceiling of the first room that held
Room g_room, g_old;             // g_old: the one before, while a bigger or smaller one is made
Vehicle g_tried;                // looked at already: it fits, or no room could be made for it
double g_newSince = 0.;
struct Home {
    Vector3 at{};
    float heading = 0.f;
    Vector3 rot{};       // how it stood, tilt and all
    bool tilt = false;   // rot is known (it isn't in the note on disk)
    bool foot = false;   // you came on foot (nor is this)
    float low = 0.f;     // the ground under your vehicle, from its origin; 0: you were on foot, or it isn't known
    Vehicle car;  // the one you came in
    Ped who;      // you: a switch to the other lead leaves this one down there
};
Home g_home;
// The picture is dark while one of these lives: the jump, the lamps coming on and the game's exposure settling aren't seen.
struct Cover {
    Cover() { g_coverSince = util::now(), g_coverUntil = 1e18; }
    ~Cover() { g_coverUntil = util::now() + 0.12; }
    void wait() const {  // till it is
        while (g_dark < 1.f && util::now() - g_coverSince < 0.3) WAIT(0);
    }
};
struct Parked { Entity e; Vector3 at{}; double near_ = 0.; };
std::vector<Parked> g_parked;  // put back up there while you weren't: held until the ground under it has loaded

std::vector<Object> g_made;     // of the room being built, till they're in it: a reload in the middle takes them away
std::vector<Entity> g_rubbish;  // taken away once you're safely out
std::vector<Entity> g_guests;   // what Kerosene spawned in the room, as last seen while you were in it
double g_clearAt = 0.;
bool g_clearing = false;        // the note stays until then: the landing can still send you back down
int g_clearFrames = 0;          // spent on it
double g_retryAt = 0.;
double g_powerAt = 0.;          // when the lamps' strength is set again
double g_noteAt = 0.;           // when the note on disk is looked at (once)
bool g_noteRead = false;

room::P3 p3(const Vector3& v) { return {v.x, v.y, v.z}; }
Vector3 world(room::P3 p) { return game::vec(g_room.floor.x + p.x, g_room.floor.y + p.y, g_room.floor.z + p.z); }
room::P3 local(const Vector3& v) { return p3(v) - p3(g_room.floor); }
bool usable(const Entity& e) { return game::exists(e) && !ENTITY::IS_ENTITY_DEAD(e); }

void loadOptions() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    if (!ini.load(util::dataDir() + kStateFile)) return;
    g_use = ini.geti("room_use", 1) != 0;
    g_light = std::clamp(ini.geti("room_lamps", 100), 0, 400);
    g_cabin = std::clamp(ini.geti("room_cabin", 0), 0, 400);
}
template <class F> bool store(F&& change) {
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    change(ini);
    return ini.save(util::dataDir() + kStateFile, "# Kerosene runtime state (used to recover after a hot reload)\n");
}
void saveOptions() {
    store([](util::Ini& i) { i.seti("room_use", g_use), i.seti("room_lamps", g_light), i.seti("room_cabin", g_cabin); });
}
// The last places the room was made at, the newest first: a save made in one of them may be loaded any time later.
constexpr size_t kNotes = 12;
struct Note { Vector3 home{}; float heading = 0.f, x = 0.f, y = 0.f; };  // x, y: the room's
std::vector<Note> readNotes(const util::Ini& ini) {
    std::vector<Note> all;
    const std::string s = ini.get("room_places");
    for (size_t i = 0; i < s.size() && all.size() < kNotes;) {
        const size_t end = std::min(s.find('|', i), s.size());
        Note n;
        if (std::sscanf(s.substr(i, end - i).c_str(), "%f %f %f %f %f %f", &n.home.x, &n.home.y, &n.home.z, &n.heading, &n.x, &n.y) == 6 &&
            std::isfinite(n.home.x + n.home.y + n.home.z + n.heading + n.x + n.y)) all.push_back(n);
        i = end + 1;
    }
    return all;
}
bool flying() { return noclip::active() || freecam::active() || spooner::active(); }
// Under the map, where this room is or was.
bool below(const Vector3& at) { return roomplan::stillBelow(p3(at), {g_room.floor.x, g_room.floor.y, std::min(g_home.at.z, 0.f) - kDeep}); }
bool writeNote() {
    return store([](util::Ini& i) {
        const Note mine{g_home.at, g_home.heading, g_room.floor.x, g_room.floor.y};
        std::vector<Note> all{mine};
        for (const Note& n : readNotes(i))
            if (std::hypot(n.x - mine.x, n.y - mine.y) > 3.f && all.size() < kNotes) all.push_back(n);
        std::string s;
        for (const Note& n : all) s += util::fmt("%s%.2f %.2f %.2f %.4f %.2f %.2f", s.empty() ? "" : "|", n.home.x, n.home.y, n.home.z, n.heading, n.x, n.y);
        i.set("room_places", s);
        i.seti("room_on", 1);
    });
}
void dropNote() { store([](util::Ini& i) { i.seti("room_on", 0); }); }

void still(const Entity& e) {
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    ENTITY::SET_ENTITY_VELOCITY(e, game::vec(0.f, 0.f, 0.f));
}
void letGo(const Entity& e) {
    if (!game::exists(e)) return;
    if (game::isPed(e) && player::state().freeze) return;
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(e, game::vec(0.f, 0.f, -0.2f));  // a vehicle at rest stays in the air otherwise (seen in game)
}

// With its origin exactly there. SET_ENTITY_COORDS adds a vehicle's own height.
void put(const Entity& e, Vector3 at) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, -1.f); }
void putHome(const Entity& e) {
    put(e, g_home.at);
    if (g_home.tilt) ENTITY::SET_ENTITY_ROTATION(e, g_home.rot, 2, TRUE);
    else ENTITY::SET_ENTITY_HEADING(e, g_home.heading);
}

// The vehicle's box; an implausible answer (or none) leaves a usual car's. vehicles::bodyBounds knows none this big.
void boxOf(const Entity& e, room::P3* lo, room::P3* hi) {
    *lo = {-1.1f, -2.6f, -0.7f}, *hi = {1.1f, 2.6f, 1.1f};
    constexpr uint64_t kDims = 0x2FAB58182347222Aull;  // GET_MODEL_DIMENSIONS
    const uint64_t model = game::modelOf(e);
    if (!model || !game::nativeOk(kDims)) return;
    alignas(16) float mn[8] = {}, mx[8] = {};
    vh::invoke<void>(kDims, model, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const room::P3 a{mn[0], mn[1], mn[2]}, b{mx[0], mx[1], mx[2]}, size = b - a;
    const float most = std::max({size.x, size.y, size.z}), least = std::min({size.x, size.y, size.z});
    if (!std::isfinite(most) || !std::isfinite(least) || least < 0.2f || most < 0.8f || most > 90.f || size.z > 40.f || a.z < -20.f || a.z > 1.f) return;
    *lo = a, *hi = b;
}

// The first solid thing on the way. Worker fiber: the game may need a few frames to answer.
bool ray(Vector3 from, Vector3 to, const Entity& ignore, Vector3* at) {
    for (int i = 0; i < 8; ++i) {
        const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, ignore, 7);
        alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
        const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);  // GET_SHAPE_TEST_RESULT
        if (st == 2) {
            memcpy(at, end, sizeof(*at));
            return (hit[0] & 0xFF) != 0;
        }
        WAIT(0);
    }
    return false;
}
bool floorThere(room::P3 at, const Entity& ignore, std::string* saw) {
    Vector3 p;
    const bool hit = ray(world(at + room::P3{0.f, 0.f, 3.f}), world(at + room::P3{0.f, 0.f, -3.f}), ignore, &p);
    *saw += hit ? util::fmt(" %+.2f", p.z - g_room.floor.z) : " nothing";
    return hit && std::fabs(p.z - g_room.floor.z) < 0.4f;
}

// Water at x, y: a room under it would be full of it.
bool water(const Entity& e, Vector3 at) {
    if (ENTITY::IS_ENTITY_IN_WATER(e)) return true;
    if (!game::nativeOk(0x5D9D3FC0230C96F5ull)) return false;
    alignas(16) float h[4] = {};
    if (!WATER::GET_WATER_HEIGHT_NO_WAVES(game::vec(at.x, at.y, std::max(at.z, 0.f) + 40.f), reinterpret_cast<Any>(h))) return false;
    float ground = at.z;
    game::groundZ(at, &ground);
    return std::isfinite(h[0]) && h[0] > ground + 0.3f;
}

// No water over the room of g_room.plan at x, y, nor near it: the game draws the sea a few meters past its own edge, down
// to the room too (a car on dry land by a house on the shore, the camera 3 m from the sea: the room looked full of water,
// in game 2026-12-28).
bool dry(Vector3 at) {
    if (!game::nativeOk(0x5D9D3FC0230C96F5ull)) return true;
    constexpr int kSteps = 4;
    const float x = (g_room.plan.hx + 8.f) / kSteps, y = (g_room.plan.hy + 8.f) / kSteps;
    alignas(16) float h[4] = {};
    for (int i = -kSteps; i <= kSteps; ++i)
        for (int j = -kSteps; j <= kSteps; ++j)
            if (WATER::GET_WATER_HEIGHT_NO_WAVES(game::vec(at.x + x * float(i), at.y + y * float(j), std::max(at.z, 0.f) + 40.f), reinterpret_cast<Any>(h))) return false;
    return true;
}

// Where the room goes: under you, else beside that, up to 48 m, else where it's always dry.
Vector3 placeFor(const Entity& mover, Vector3 at) {
    if (water(mover, at)) return game::vec(kDryX, kDryY, at.z);
    if (dry(at)) return at;
    for (float away = 8.f; away <= 48.f; away += 8.f)
        for (int i = 0; i < 8; ++i) {
            const Vector3 to = game::vec(at.x + away * std::cos(float(i) * 0.785398f), at.y + away * std::sin(float(i) * 0.785398f), at.z);
            if (dry(to)) return to;
        }
    return game::vec(kDryX, kDryY, at.z);
}

void throwAway(double after) {
    for (auto* all : {&g_room.pieces, &g_room.lamps}) {
        for (const Object& o : *all) g_rubbish.push_back(o);
        all->clear();
    }
    g_clearing = true;
    g_clearFrames = 0;
    g_clearAt = util::now() + after;
}

void lampPower() {
    for (const Object& o : g_room.lamps) {
        if (g_room.plan.kind != roomplan::Lamps::Panels) GRAPHICS::_SET_LIGHTS_COLOR_FOR_ENTITY(o, 255, 230, 205);  // bluish by itself
        GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(o, 60.f * float(g_light) / 100.f);
    }
}
void hang(const Object& o, room::P3 at) {
    ENTITY::SET_ENTITY_COLLISION(o, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
    game::teleport(o, world(at));
    ENTITY::SET_ENTITY_ROTATION(o, game::vec(g_room.plan.kind == roomplan::Lamps::Beams ? roomplan::kHalfPi : 0.f, 0.f, 0.f), 2, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
}

void set(const Object& o, const roomplan::Piece& piece) {  // held, put in its place, turned: as tried in game
    ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
    game::teleport(o, world(piece.at));
    ENTITY::SET_ENTITY_ROTATION(o, game::vec(piece.rx, 0.f, piece.rz), 2, TRUE);  // radians here, whatever the cameras use
    ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
}

// Worker fiber. All at once; what the game didn't make that way is asked for again, one by one.
bool build(const Entity& keep, Vector3 keepAt) {  // g_room
    const size_t n = g_room.plan.pieces.size();
    const size_t lamps = game::nativeOk(kLampPower) ? g_room.plan.lamps.size() : 0;
    g_done = 0, g_all = int(n + lamps);
    const auto stay = [&] {  // held where it stood meanwhile
        if (g_state != State::Going || !usable(keep) || !(game::mover() == keep)) return false;  // or Kerosene was unloaded from its menu
        if (game::dist(game::coords(keep), keepAt) > 0.005f) put(keep, keepAt);
        return true;
    };
    std::vector<std::pair<uint64_t, Vector3>> asks;
    for (const auto& piece : g_room.plan.pieces) asks.push_back({kPanel, world(piece.at)});
    const uint64_t kind = g_room.plan.kind == roomplan::Lamps::Panels ? kLamp : g_room.plan.kind == roomplan::Lamps::Bells ? kHallLamp : kBeamLamp;
    for (size_t i = 0; i < lamps; ++i) asks.push_back({kind, world(g_room.plan.lamps[i])});
    std::vector<Object>& made = g_made;
    std::string why;
    const bool atOnce = vspawn::objectsAtOnce(asks, &made, &why, stay), waiting = !atOnce && vspawn::lastTimedOut();  // then it still makes them: not asked twice
    if (!atOnce) util::log("room: not made at once: %s", why.c_str());
    bool ok = !waiting, lit = true;
    for (size_t i = 0; i < asks.size() && ok && g_state == State::Going; ++i) {
        const bool lamp = i >= n;
        if (lamp && !lit) break;
        if (!made[i].valid()) {
            if (!spawnObject(asks[i].first, asks[i].second, &made[i])) made[i] = Object{};
            if (!made[i].valid()) util::log("room: %s %zu of %zu wasn't made", lamp ? "lamp" : "panel", (lamp ? i - n : i) + 1, lamp ? lamps : n);
            if (!made[i].valid()) (lamp ? lit : ok) = false;  // without a lamp the lights are drawn
            ok &= stay();
        }
        g_done = int(i) + 1;
    }
    ok = ok && stay();
    for (size_t i = 0; i < made.size(); ++i) {
        if (!made[i].valid()) continue;
        if (ok && i < n) set(made[i], g_room.plan.pieces[i]), g_room.pieces.push_back(made[i]);
        else if (ok && lit) hang(made[i], g_room.plan.lamps[i - n]), g_room.lamps.push_back(made[i]);
        else g_rubbish.push_back(made[i]), game::deleteEntity(made[i]);
    }
    made.clear();
    if (ok) lampPower();
    return ok;
}

void park(const Entity& e) {  // back up on your spot, held: tick lets it go
    if (!game::exists(e)) return;
    still(e);
    putHome(e);
    g_parked.push_back({e, g_home.at});
}
void releaseParked(double now) {
    if (teleport::busy()) return;  // a landing holds you itself
    const Entity mover = game::mover();
    const Vector3 you = game::coords(mover);
    for (size_t i = 0; i < g_parked.size();) {
        Parked& p = g_parked[i];
        if (game::exists(p.e)) {
            const Vector3 at = game::coords(p.e);
            const bool yours = p.e == mover || p.e == Entity(game::me()), there = game::dist(at, p.at) < 5.f;
            if (!yours && there) {  // else the game has taken it elsewhere, or it's you: free at once
                if (game::dist(you, at) > 120.f) { p.near_ = 0., ++i; continue; }
                if (p.near_ <= 0.) p.near_ = now;
                float z;  // the game doesn't always say its collision is there: ground that has answered a while will do
                if (!ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p.e) && (now - p.near_ < 3. || !game::groundZ(at, &z)) && now - p.near_ < 15.) { ++i; continue; }
            }
            letGo(p.e);
        }
        g_parked.erase(g_parked.begin() + i);
    }
}

// A car of the street that has come to stand on your spot meanwhile: two in one place are thrown apart, with all the noise.
void clearSpot(const Vehicle& car) {
    const auto ground = [](const Entity& e, const Vector3& at, float yaw) {
        room::P3 lo, hi;
        boxOf(e, &lo, &hi);
        const room::P3 mid = (lo + hi) * 0.5f;
        return roomplan::Ground{{at.x + mid.x * std::cos(yaw) - mid.y * std::sin(yaw), at.y + mid.x * std::sin(yaw) + mid.y * std::cos(yaw), 0.f}, (hi - lo) * 0.5f, yaw};
    };
    const auto mine = ground(car, g_home.at, g_home.heading);
    for (Vehicle v : game::nearbyVehicles(240.f, 64)) {
        if (v == car || !game::streetEntity(v) || game::spawnedByKerosene(v)) continue;
        const Vector3 at = game::coords(v);
        if (std::fabs(at.z - g_home.at.z) > 4.f || !roomplan::overlap(mine, ground(v, at, game::heading(v)))) continue;
        util::log("room: a car stands on your spot: taken away");
        game::deleteEntity(v);
    }
}

// At your spot, stood on the ground there; beside your own vehicle when that has it (OWN).
Vector3 onGround(const Entity& mover, bool own) {
    room::P3 lo, hi, myLo{-0.3f, -0.3f, -1.f}, myHi{0.3f, 0.3f, 0.8f};
    boxOf(g_home.car, &lo, &hi);
    if (!game::isPed(mover)) boxOf(mover, &myLo, &myHi);
    const float beside = !own ? 0.f : hi.x + (game::isPed(mover) ? 1.1f : myHi.x + 1.5f), low = g_home.at.z + (own ? lo.z : g_home.foot ? -1.f : g_home.low);
    Vector3 to = g_home.at;
    to.x -= std::cos(g_home.heading) * beside, to.y -= std::sin(g_home.heading) * beside;
    float z = low;
    if (!game::groundZ(to, &z) || std::fabs(z - low) > 1.5f) z = low + 0.3f;
    to.z = z - myLo.z + 0.05f;
    return to;
}

// Back to where you came from. Worker fiber. False: you're still down there, let go.
bool bringBack() {
    const Entity mover = game::mover();
    if (!usable(mover)) return letGo(mover), false;
    const bool own = game::exists(g_home.car) && !(Entity(g_home.car) == mover);
    if (!below(game::coords(mover))) {  // another save came meanwhile, or something else took you out: that spot isn't yours any more
        letGo(mover);
        if (own && below(game::coords(g_home.car))) park(g_home.car);
        return true;
    }
    teleport::Request r;
    r.mode = teleport::Mode::Exact;
    r.to = g_home.at;
    r.heading = true;
    r.headingRad = g_home.heading;
    r.remember = false;
    r.quiet = true;
    r.label = "the room's way back";
    if (own && below(game::coords(g_home.car))) park(g_home.car);  // you left it in the room
    if (g_home.tilt && mover == Entity(g_home.car)) {
        r.asItStood = true, r.rot = g_home.rot;
        clearSpot(g_home.car);
    } else if (g_home.foot && game::isPed(mover)) {  // else it's a metre too high, and you land with a thud (measured in game)
        r.asItStood = true, r.rot = game::vec(0.f, 0.f, g_home.heading);
    } else if (own || g_home.low < 0.f || (g_home.foot && !game::isPed(mover))) {  // beside your own, or another vehicle in its place or yours: stood on the ground there, not dropped on it
        r.to = onGround(mover, own);
        r.asItStood = true, r.rot = game::vec(0.f, 0.f, g_home.heading);
    }
    still(mover);
    if (teleport::land(r).ok) return true;
    letGo(mover);
    return false;
}

constexpr int kEveryone = 1000;  // the lists give the nearest this many
// What Kerosene spawned in the room goes with it: without a floor it would fall for ever.
std::vector<Entity> guests(const Room& r) {
    const Entity mover = game::mover();
    std::vector<Entity> out;
    const auto add = [&](const Entity& e) {
        if (e == mover || e == Entity(g_home.car) || e == Entity(game::me()) || bodyguards::isBodyguard(e) || !game::spawnedByKerosene(e)) return;
        if (roomplan::where(r.plan, p3(game::coords(e)) - p3(r.floor)) == roomplan::Where::In) out.push_back(e);
    };
    for (const Vehicle& v : game::nearbyVehicles(r.plan.hx + r.plan.hy + 60.f, kEveryone)) add(v);
    for (const Ped& p : game::nearbyPeds(r.plan.hx + r.plan.hy + 60.f, kEveryone)) add(p);
    return out;
}

// You left some other way, or the plugin goes: the lists are only what's near you, so what was seen before is gone through.
void guestsToRubbish() {
    const Entity mover = game::mover();
    for (const Entity& e : g_guests)
        if (game::exists(e) && !(e == mover) && !(e == Entity(g_home.car)) && !(e == Entity(game::me())) && !bodyguards::isBodyguard(e) && game::spawnedByKerosene(e) && below(game::coords(e))) g_rubbish.push_back(e);
    g_guests.clear();
}

// The game makes a car you drove again where it last stood, after it was deleted (seen in game, on a street too): down
// here one of a room before would stand in the way. Population type 6, which nothing a script made has.
void sweepCopies() {
    int n = 0;
    for (Vehicle& v : game::nearbyVehicles(g_room.plan.hx + g_room.plan.hy + 60.f, kEveryone)) {
        const Vector3 at = game::coords(v);
        if (v == Vehicle(g_home.car) || !below(at) || roomplan::where(g_room.plan, local(at)) == roomplan::Where::Away) continue;
        if (ENTITY::GET_ENTITY_POPULATION_TYPE(v) == 6 && !game::spawnedByKerosene(v)) game::deleteEntity(v), ++n;
    }
    if (n) util::log("room: %d of the game's copies of deleted cars taken away", n);
}

// Your bodyguards keep up with you, into the room too: they come along when you go.
std::vector<Ped> guards(const Room& r) {
    std::vector<Ped> out;
    for (const Ped& p : game::nearbyPeds(r.plan.hx + r.plan.hy + 60.f, kEveryone))
        if (bodyguards::isBodyguard(p) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) &&
            roomplan::where(r.plan, p3(game::coords(p)) - p3(r.floor)) == roomplan::Where::In) out.push_back(p);
    return out;
}
void bring(const std::vector<Ped>& them, float side, float z) {  // beside you, in a row
    const Entity mover = game::mover();
    for (size_t i = 0; i < them.size(); ++i) {
        if (!game::exists(them[i])) continue;
        const Vector3 at = game::offset(mover, side, -1.2f * float(i), 0.f);
        game::teleport(them[i], game::vec(at.x, at.y, z));
        ENTITY::SET_ENTITY_VELOCITY(them[i], game::vec(0.f, 0.f, 0.f));
    }
}

// The room's plan for the vehicle MOVER is (or you on foot): its size.
room::P3 fit(Room* r, const Entity& mover) {
    room::P3 size{};
    if (!game::isPed(mover)) {
        r->car = game::vehicle();
        room::P3 lo, hi;
        boxOf(r->car, &lo, &hi);
        size = hi - lo;
        r->middle = (hi + lo) * 0.5f;
        r->up = 0.03f - lo.z;
    }
    r->plan = roomplan::make(size);
    for (const auto& p : r->plan.pieces) r->floors += p.floor ? 1 : 0;
    return size;
}

// Into g_room, held until the floor is felt under it, then let go. False: it doesn't hold, it's full of water, or Kerosene was
// unloaded from its menu meanwhile (you're up then, and stay there).
bool moveIn(const Entity& mover, room::P3 size) {
    if (g_state != State::Going) return false;
    const Vector3 spot = world({-g_room.middle.x, -g_room.middle.y, g_room.up});  // a hair over the floor: it doesn't drop
    const float x = std::max(size.x * 0.5f, 0.3f) + 0.4f, y = size.y * 0.4f;  // felt beside it: whoever sits on it is in the way
    still(mover);
    put(mover, spot);
    if (game::isPed(mover)) ENTITY::SET_ENTITY_HEADING(mover, 0.f);
    else ENTITY::SET_ENTITY_ROTATION(mover, game::vec(0.f, 0.f, 0.f), 2, TRUE);  // level, wherever it stood
    bool solid = false;
    std::string saw;
    for (const double t = util::now(); g_state == State::Going && !solid && util::now() - t < 3. && usable(mover);) {
        if (game::dist(game::coords(mover), spot) > 0.005f) put(mover, spot);
        saw.clear();
        solid = floorThere({x, y, 0.f}, mover, &saw) && floorThere({-x, -y, 0.f}, mover, &saw) && floorThere({x, -y, 0.f}, mover, &saw) && floorThere({-x, y, 0.f}, mover, &saw);
        if (!solid) WAIT(0);
    }
    if (g_state != State::Going) return false;
    if (!solid) {
        util::log("room: no floor felt at (%.0f, %.0f, %.0f); there was, from it:%s", g_room.floor.x, g_room.floor.y, g_room.floor.z, saw.c_str());
        return false;
    }
    letGo(mover);
    // Till it stands: 0.6 s at most, a fall is 1.5 m/s fast after the first 0.15.
    float z = game::coords(mover).z;
    double at = util::now();
    for (const double t = at; g_state == State::Going && util::now() - t < 0.6 && usable(mover);) {
        WAIT(0);
        const double now = util::now();
        if (now - at < 0.05) continue;
        const float nz = game::coords(mover).z, speed = std::fabs(nz - z) / float(now - at);
        z = nz, at = now;
        if (now - t > 0.15 && speed < 0.3f) break;
    }
    return g_state == State::Going && usable(mover) && !ENTITY::IS_ENTITY_IN_WATER(mover) && game::coords(mover).z > spot.z - 1.2f && roomplan::where(g_room.plan, local(game::coords(mover))) == roomplan::Where::In;
}

// The room as it stands, to another place.
void shift(Vector3 to) {
    g_room.floor = to;
    for (size_t i = 0; i < g_room.pieces.size(); ++i) set(g_room.pieces[i], g_room.plan.pieces[i]);
    for (size_t i = 0; i < g_room.lamps.size(); ++i) hang(g_room.lamps[i], g_room.plan.lamps[i]);
    WAIT(0);
}

void goJob() {
    const Entity mover = game::mover();
    const Vector3 at = usable(mover) ? game::coords(mover) : Vector3{};
    const auto stop = [&](const char* why) {
        util::log("room: %s", why);
        util::notify("The room couldn't be made here: %s", i18n::tr(why).c_str());
        throwAway(0.);
        letGo(mover);
        g_refused = true;
        g_state = State::Out;
    };
    if (!usable(mover)) return stop("you can't be moved now");
    const Cover cover;
    teleport::stopWatching();  // of the way back a moment ago: you stand, or you wouldn't be let in
    for (int i = 0; i < 60 && !g_rubbish.empty(); ++i) {  // and what is left of that room
        g_rubbish.erase(std::remove_if(g_rubbish.begin(), g_rubbish.end(), [](const Entity& e) { return !game::exists(e); }), g_rubbish.end());
        for (Entity e : g_rubbish) game::deleteEntity(e);
        if (!g_rubbish.empty()) WAIT(0);
    }
    g_clearing = false;
    g_home = Home{};
    g_home.at = at;
    g_home.heading = game::heading(mover);
    g_home.who = game::me();
    g_leave = false;
    g_guests.clear();
    g_room = Room{};
    const room::P3 size = fit(&g_room, mover);
    g_home.car = g_room.car;
    g_home.rot = ENTITY::GET_ENTITY_ROTATION(mover, 2);
    g_home.tilt = !game::isPed(mover);
    g_home.foot = !g_home.tilt;
    if (g_home.tilt) g_home.low = 0.03f - g_room.up;
    const Vector3 place = placeFor(mover, at);
    g_room.floor = game::vec(place.x, place.y, std::min(at.z, 0.f) - kDeep - (g_room.plan.high - roomplan::kUsual));
    still(mover);
    const double start = util::now();
    if (!build(mover, at)) return stop("the game didn't make its walls");
    const double built = util::now();
    cover.wait();
    // Something of the map can be in the way under you (seen in game): a bit deeper then, else where it has always held.
    const Vector3 first = g_room.floor;
    bool solid = false;
    for (int i = 0; i < 3 && !solid && g_state == State::Going && usable(mover); ++i) {
        if (i) still(mover), shift(i == 1 ? game::vec(first.x, first.y, first.z - 45.f) : game::vec(kDryX, kDryY, first.z));
        if (g_state != State::Going) break;
        if (!writeNote()) {  // never down there without it
            if (!i) return stop("the way back couldn't be noted on disk");
            g_room.floor = first;  // you're still under where you came from
            break;
        }
        solid = moveIn(mover, size);
    }
    if (g_state != State::Going) return;  // unloaded from the menu meanwhile: it's gone, you're up
    if (!solid) {
        util::log("room: the floor doesn't hold");
        g_refused = true;
        if (!bringBack()) {  // tick tries again
            g_leave = true;
            g_retryAt = util::now() + 1.;
            g_state = State::In;
            return;
        }
        throwAway(4.);
        g_state = State::Out;
        return util::notify("The room's floor didn't hold: you're back where you were");
    }
    util::log("room: %.0f x %.0f x %.0f m, %zu panels and %zu lamps in %.2f s (made in %.2f), at (%.0f, %.0f, %.0f)", g_room.plan.hx * 2, g_room.plan.hy * 2, g_room.plan.high,
              g_room.pieces.size(), g_room.lamps.size(), util::now() - start, built - start, g_room.floor.x, g_room.floor.y, g_room.floor.z);
    g_wanted = util::now() + 2.;  // the workshop needs a moment to see you're standing
    g_tried = g_room.car;
    g_top = g_room.floor.z + g_room.plan.high;
    g_state = State::In;
}

// Another vehicle in the room, spawned there: a room its size is made under this one, and this one goes. Its way back stays.
void refitJob() {
    const Entity mover = game::mover();
    const auto done = [&](const char* how) {
        if (g_state != State::Going) return;  // unloaded from the menu meanwhile
        util::log("room: for another vehicle: %s", how);
        g_wanted = util::now() + 2.;
        g_state = State::In;
    };
    if (!usable(mover) || game::isPed(mover)) return done("not now");
    const Cover cover;
    const Vector3 was = game::coords(mover);
    const float wasHeading = game::heading(mover);
    g_old = g_room;
    g_room = Room{};
    const room::P3 size = fit(&g_room, mover);
    Room& old = g_old;
    g_room.floor = old.floor;
    if (roomplan::same(old.plan, g_room.plan)) {  // only its lights
        old.plan.lights = g_room.plan.lights;
        old.car = g_room.car, old.middle = g_room.middle, old.up = g_room.up;
        g_room = old;
        g_old = Room{};
        return done("it fits");
    }
    const float top = g_top;
    g_room.floor.z = roomplan::nextFloor(old.floor.z, old.plan.high, g_room.plan.high, top);
    still(mover);
    const auto drop = [](Room& r) {
        for (auto* all : {&r.pieces, &r.lamps}) {
            for (size_t i = 0; i < all->size(); ++i) {
                Entity e = (*all)[i];
                game::deleteEntity(e);
                if (i % 8 == 7) WAIT(0);
            }
            all->clear();
        }
    };
    const auto keepOld = [&](const char* how) {
        if (g_state != State::Going) return;  // unloaded from the menu meanwhile: both are gone, you're up
        if (usable(mover)) {
            still(mover);
            put(mover, was);
            ENTITY::SET_ENTITY_HEADING(mover, wasHeading);
            letGo(mover);
        }
        drop(g_room);
        g_room = old;
        g_old = Room{};
        done(how);
    };
    if (!build(mover, was)) return keepOld("the game didn't make the walls: the old room stays");
    cover.wait();
    if (g_state != State::Going) return;
    if (!writeNote()) return keepOld("the way back couldn't be noted on disk: the old room stays");
    if (!moveIn(mover, size)) return keepOld("the floor doesn't hold: the old room stays");
    // The one you came in goes back up first, or it would lose its floor; so would what else stands in the old room.
    if (game::exists(g_home.car) && !(Entity(g_home.car) == mover)) {
        park(g_home.car);
    }
    bring(guards(old), g_room.plan.hx - 1.5f, g_room.floor.z + 1.1f);
    for (Entity& e : guests(old)) game::deleteEntity(e);
    drop(old);
    old = Room{};
    done("a new one");
}

void leaveJob() {
    const Cover cover;
    if (usable(game::mover())) still(game::mover()), cover.wait();
    const std::vector<Entity> with = guests(g_room);
    const std::vector<Ped> escort = guards(g_room);
    if (!bringBack()) {  // dead, or being switched: tick sees where you are next
        g_leave = true;
        g_retryAt = util::now() + 2.;
        g_state = State::In;
        return;
    }
    room::P3 lo, hi{0.3f, 0.f, 0.f};
    if (!escort.empty() && !game::isPed(game::mover())) boxOf(game::mover(), &lo, &hi);
    bring(escort, hi.x + 1.2f, game::coords(game::mover()).z + 0.5f);
    g_leave = false;
    if (g_forWorkshop) g_refused = true;  // its page may still be open: not down again and again
    g_rubbish.insert(g_rubbish.end(), with.begin(), with.end());
    throwAway(4.);  // clear also waits for the landing's own watch
    g_guests.clear();
    g_state = State::Out;
    util::log("room: back; %zu spawned in it go with it", with.size());
}

// A save made in the room was loaded, maybe: up only if there's nothing under you.
void looseJob() {
    const Entity mover = game::mover();
    bool held = !usable(mover);
    for (const double t = util::now(); !held && util::now() - t < 2.;) {
        if (!usable(mover)) break;
        const Vector3 at = game::coords(mover);
        g_room.floor.z = at.z;
        Vector3 hit;
        held = ray(at, game::vec(at.x, at.y, at.z - 8.f), mover, &hit);
        WAIT(0);
    }
    if (!held && usable(mover)) {
        util::log("room: nothing under you down there: back up");
        still(mover);
        return leaveJob();
    }
    g_home = Home{};
    g_state = State::Out;
}

// Under the map with no way back noted: the street over you.
void streetJob() {
    const Entity mover = game::mover();
    if (usable(mover)) {
        teleport::Request r;
        r.to = game::coords(mover);
        r.to.z = 0.f;
        r.street = true;
        r.remember = false;
        r.quiet = true;
        r.label = "the street over you";
        still(mover);
        if (!teleport::land(r).ok) letGo(mover);
    }
    g_retryAt = util::now() + 3.;
    g_state = State::Out;
}

bool post(State s, const char* label, void (*job)()) {
    const State was = g_state;
    g_state = s;
    if (jobs::post(label, job)) return true;
    g_state = was;
    return false;
}

const char* whyNot() {
    if (g_state != State::Out) return "You're there already";
    if (teleport::busy() || jobs::busy() || (g_clearing && below(game::coords(game::mover())))) return "One moment: something else is still being finished";
    const Entity mover = game::mover();
    if (!usable(mover)) return "Not now";
    if (flying()) return "Turn the freecam, Spooner Mode or Noclip off first";
    if (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || AUDIO::_0x5729033625EDA6F2()) return "Not during a cutscene or a loading screen";
    if (PLAYER::GET_PLAYER_WANTED_LEVEL(game::me()) > 0) return "Lose the police first";
    if (weatherfix::missionNow() > 0) return "Not during a mission";
    if (const Vehicle v = game::vehicle(); game::exists(v)) {
        if (!game::driverSeat()) return "Sit in the driver's seat first";
        for (int seat = 0; seat < 16; ++seat)
            if (game::exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat))) return "Not with other people in the vehicle";
    }
    if (ENTITY::GET_ENTITY_SPEED(mover) > 1.5f) return "Stop first";
    if (game::isPed(mover) ? ENTITY::IS_ENTITY_IN_AIR(mover) || ENTITY::IS_ENTITY_IN_WATER(mover) : ENTITY::IS_ENTITY_IN_AIR(mover)) return "Stand on the ground first";
    return nullptr;
}
bool go(bool workshop) {
    if (const char* why = whyNot()) {
        util::notify("%s", i18n::tr(why).c_str());
        return false;
    }
    g_forWorkshop = workshop;
    return post(State::Going, "Building the room", goJob);
}

// A crash, a reload or a save made in the room can leave you down there with no room. Looked at whenever the game has put you
// somewhere (the start, another save loaded), and always when you fall down there.
void watchBelow(double now) {
    static float s_z = 0.f, s_from = 0.f;
    static double s_at = 0.;
    const Entity mover = game::mover();
    if (!usable(game::me()) || !game::exists(mover) || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) {
        g_noteAt = s_at = 0.;
        g_noteRead = false;
        return;
    }
    if (g_state != State::Out || g_clearing || teleport::watching() || flying() || now < g_retryAt) {
        s_at = 0.;
        return;
    }
    const Vector3 at = game::coords(mover);
    bool falls = false;
    if (s_at <= 0.) {
        s_at = now, s_z = s_from = at.z;
    } else if (now - s_at > 0.4) {  // a fall that doesn't end: 40 m on end, no jump and no shaft
        if (s_z - at.z < 2.5f || s_z - at.z > 100.f) s_from = at.z;
        falls = at.z < -40.f && s_from - at.z > 40.f;
        s_at = now, s_z = at.z;
    }
    if (g_noteAt <= 0.) g_noteAt = now + 1.5;
    const bool arrived = !g_noteRead && now >= g_noteAt;
    if ((!arrived && !falls) || jobs::busy()) return;
    g_noteRead = true;
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    const bool on = ini.geti("room_on", 0) != 0;
    const Note* best = nullptr;
    const auto all = readNotes(ini);
    const auto far_ = [&](const Note& n) { return std::hypot(at.x - n.x, at.y - n.y); };
    if (!ENTITY::IS_ENTITY_IN_WATER(mover))
        for (const Note& n : all)
            if (roomplan::stillBelow(p3(at), {n.x, n.y, std::min(n.home.z, 0.f) - kDeep}) && (!best || far_(n) < far_(*best))) best = &n;
    if (best) {
        g_home = Home{};
        g_home.at = best->home;
        g_home.heading = best->heading;
        g_home.who = game::me();
        g_room = Room{};
        g_room.floor = game::vec(best->x, best->y, at.z);
        g_forWorkshop = false;
        util::log("room: under the map, near a place the room was at");
        if (!on && !falls) {  // a deep cellar near there would do as well: looked at first
            if (!post(State::Leaving, "Back from the room", looseJob)) g_noteRead = false;
            return;
        }
        still(mover);
        if (!post(State::Leaving, "Back from the room", leaveJob)) letGo(mover);
        return;
    }
    if (falls && !ENTITY::IS_ENTITY_IN_WATER(mover)) {
        util::log("room: falling under the map: to the street");
        still(mover);
        if (!post(State::Leaving, "Back from under the map", streetJob)) letGo(mover);
        return;
    }
    if (on) {
        util::log("room: an old way back isn't for here: forgotten");
        dropNote();
    }
}

void clear(double now) {
    if (!g_clearing || now < g_clearAt || g_state != State::Out || teleport::watching() || flying()) return;
    const Entity mover = game::mover();
    if (!game::exists(mover) || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return;
    if (below(game::coords(mover))) {  // the ground up there didn't hold you, or you were put back down: never without its floor
        g_clearAt = now + 2.;
        if (!usable(mover)) return;
        util::log("room: still down there: once more");
        still(mover);
        if (!post(State::Leaving, "Back from the room", leaveJob)) letGo(mover);
        return;
    }
    // The game says a deleted one is still there until the next frame (seen in game): asked again then.
    g_rubbish.erase(std::remove_if(g_rubbish.begin(), g_rubbish.end(), [](const Entity& e) { return !game::exists(e); }), g_rubbish.end());
    if (!g_rubbish.empty() && ++g_clearFrames < 300) {
        const size_t n = std::min<size_t>(8, g_rubbish.size());
        for (size_t i = 0; i < n; ++i) {
            Entity e = g_rubbish[i];
            game::deleteEntity(e);
        }
        std::rotate(g_rubbish.begin(), g_rubbish.begin() + n, g_rubbish.end());
        return;
    }
    if (!g_rubbish.empty()) util::log("room: %zu things in it couldn't be deleted", g_rubbish.size());
    g_rubbish.clear();
    g_clearFrames = 0;
    g_clearing = false;
    g_home = Home{};
    dropNote();
}

// The walls and lamps are read from disk while the menu is open, before you ask for them: the first room took twice as long.
bool g_ahead = false;
void ahead(bool on) {
    if (on == g_ahead) return;
    g_ahead = on;
    for (const uint64_t k : {kPanel, kLamp, kHallLamp, kBeamLamp})
        if (on) vh::invoke<void>(0x9DB903CF05D701C5ull, k, FALSE);  // REQUEST_MODEL
        else game::releaseModel(k);
}

// The game darkens the picture by itself, in the evening most of all: lights alone, ten times stronger, hardly showed. So its
// exposure is held while you're in the room (tried in game: 0 is as it was, 4 all white), and given back after. Drawn lights
// and a hall's lamps need more of it than the flat ones.
void brightness(bool in) {
    if (!vhx::ready(vhx::Feature::PictureValues)) return;
    const uint32_t exposure = util::joaat("postfx_exposure");
    if (in && g_light > 0) {
        const float base = g_room.lamps.empty() ? 2.8f : g_room.plan.kind == roomplan::Lamps::Panels ? 2.3f : 4.3f - 0.45f * std::max(0.f, 8.6f - g_room.plan.high);
        g_bright = vhx::calls().timecycleVarSet(exposure, std::clamp(base + 0.5f * std::log2(float(g_light) / 100.f), 0.f, base + 1.f)) != FALSE;
    } else if (g_bright) {
        vhx::calls().timecycleVarClear(exposure);
        g_bright = false;
    }
}

// The plugin goes: up at once, the room away. The note stays for the next start, in case the ground wasn't there.
void unloadNow() {
    brightness(false);
    ahead(false);
    const Entity mover = game::mover();
    if ((g_state != State::Out || g_clearing) && game::exists(mover)) {
        const bool down = below(game::coords(mover));
        if (game::exists(g_home.car) && !(Entity(g_home.car) == mover) && below(game::coords(g_home.car))) park(g_home.car);
        if (down) {
            const bool over = game::exists(g_home.car) && !(Entity(g_home.car) == mover);  // your car has the spot
            if (over) put(mover, game::vec(g_home.at.x, g_home.at.y, g_home.at.z + 2.5f)), ENTITY::SET_ENTITY_HEADING(mover, g_home.heading);
            else if (!(mover == Entity(g_home.car)) && (g_home.low < 0.f || (g_home.foot && !game::isPed(mover)))) {  // another vehicle, or on foot where yours stood: its own height over the ground
                put(mover, onGround(mover, false));
                if (game::isPed(mover)) ENTITY::SET_ENTITY_HEADING(mover, g_home.heading);
                else ENTITY::SET_ENTITY_ROTATION(mover, game::vec(0.f, 0.f, g_home.heading), 2, TRUE);
            } else putHome(mover);
        }
        if (g_state != State::Out) letGo(mover);
        guestsToRubbish();
    }
    for (const Parked& p : g_parked) letGo(p.e);
    g_parked.clear();
    for (Room* r : {&g_room, &g_old}) {
        for (auto* all : {&r->pieces, &r->lamps}) {
            for (const Object& o : *all) g_rubbish.push_back(o);
            all->clear();
        }
    }
    for (Entity& e : g_rubbish) game::deleteEntity(e);
    g_rubbish.clear();
    for (Object& o : g_made) {  // as long as it was: a job can still be filling it
        if (o.valid()) game::deleteEntity(o);
        o = Object{};
    }
}

void drawLights() {
    const bool car = game::exists(g_room.car), all = g_room.lamps.empty();
    const auto put = [car, all](const roomplan::Light& l) {
        const int level = l.cabin ? g_cabin : g_light;
        if (level <= 0 || (l.cabin ? !car : !all)) return;
        const Vector3 at = l.cabin ? game::offset(g_room.car, l.at.x + g_room.middle.x, l.at.y + g_room.middle.y, l.at.z - g_room.up) : world(l.at);  // the cabin's goes with it
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(at, 255, 242, 222, l.range, l.power * float(level) / 100.f);
    };
    for (const auto& l : g_room.plan.lights) put(l);
}

void build(ui::Menu& m) {
    loadOptions();
    m.info("Test Room", "A closed room under the map: no traffic, no people, good light. As big as your vehicle needs. Not during a mission.", [] {
        switch (g_state) {
        case State::Going: return util::fmt("%s %d%%", i18n::tr("Building").c_str(), g_all ? g_done * 100 / g_all : 0);
        case State::In: return i18n::tr("You're there");
        case State::Leaving: return i18n::tr("Going back");
        default: return i18n::tr("Closed");
        }
    });
    m.action("Go In", "You, or the vehicle you drive, go to the room. Its size follows the vehicle.", [] { go(false); });
    m.action("Go Back", "Back to the exact spot you came from. The vehicles and people Kerosene spawned in the room go away.", [] {
        if (g_state != State::In) return util::notify("You aren't in the room");
        post(State::Leaving, "Back from the room", leaveJob);
    });
    rows(m);
}
}  // namespace

void rows(ui::Menu& m) {
    loadOptions();
    m.toggle("Workshops in the Room", &g_use, "The 3D Workshops open in the closed room under the map and bring you back after. Off: they open where you are.", saveOptions).noSave();
    m.integer("Room Light", &g_light, 0, 400, 10, "%d%%", "The light round the vehicle or you, in the room.", saveOptions).noSave();
    m.integer("Light in the Cabin", &g_cabin, 0, 400, 10, "%d%%", "An extra light inside the vehicle, to see the seats and the dashboard, in the room. It may blink now and then.", saveOptions).noSave();
}

int menu() {
    if (g_menu >= 0) return g_menu;
    g_menu = ui::create("Test Room", "vehicle_shop");
    ui::get(g_menu).remember = false;
    ui::get(g_menu).rebuild = [](ui::Menu& m) { build(m); };
    return g_menu;
}

bool here() { return g_state == State::In; }
bool down() { return g_state == State::In || (g_state == State::Going && below(game::coords(game::mover()))); }
bool busy() { return g_state == State::Going || g_state == State::Leaving; }
int percent() { return g_all ? g_done * 100 / g_all : 0; }

bool ready() {
    loadOptions();
    const double now = util::now();
    if (busy()) return false;
    g_wanted = std::max(g_wanted, now);
    if (g_state == State::In || !g_use || g_refused) return true;
    if (!g_noteRead || teleport::busy() || jobs::busy()) return false;
    if (go(true)) return false;
    g_refused = true;  // said why: the workshop opens where you are
    return true;
}

bool holds(Vector3 at, float* floor) {
    if (g_state != State::In || roomplan::where(g_room.plan, local(at)) != roomplan::Where::In) return false;
    *floor = g_room.floor.z;
    return true;
}
bool standsIn(Vector3 at, float heading, float halfLen, float halfWid) { return roomplan::standsIn(g_room.plan, local(at), heading, halfLen, halfWid); }

float cameraWay(Vector3 from, Vector3 to) {
    return g_state == State::In ? roomplan::inside(g_room.plan, local(from), local(to)) : 1.f;
}

// Dark in 0.12 s, back in 0.25. Never for longer than five: whatever holds the job up, you see where you are.
void cover(double now) {
    const float dt = std::clamp(float(now - g_coverAt), 0.f, 0.05f);
    g_coverAt = now;
    const bool dark = now < g_coverUntil && now - g_coverSince < 5.;
    g_dark = std::clamp(g_dark + (dark ? dt / 0.12f : -dt / 0.25f), 0.f, 1.f);
    if (g_dark > 0.f) drawRect(0.f, 0.f, 1.f, 1.f, uint32_t(g_dark * 255.f + 0.5f));
}

void off() {
    unloadNow();
    g_state = State::Out;
    g_clearing = g_leave = false;
    g_clearFrames = 0;
}

void tick(double now, bool pageOpen) {
    static const bool s_unload = util::onPluginUnload(&unloadNow);
    (void)s_unload;
    loadOptions();
    ahead(ui::isOpen() || g_state != State::Out);
    if (pageOpen) g_wanted = std::max(g_wanted, now);  // it stays as long as a workshop's page is open
    const bool lit = g_state == State::In || (g_state == State::Going && g_bright);  // Going: another room for another vehicle
    brightness(lit && below(CAM::GET_FINAL_RENDERED_CAM_COORD()));                  // not when the view is up in the world (Noclip, Freecam)
    if (busy()) return pads::block(VH_BLOCK_KEYBOARD);  // no getting out of the vehicle halfway
    if (!pageOpen) g_refused = false;
    releaseParked(now);
    watchBelow(now);
    clear(now);
    if (g_state != State::In) return;
    drawLights();
    const Entity mover = game::mover();
    if (now >= g_powerAt) {
        g_powerAt = now + 0.5, lampPower(), sweepCopies();  // the slider; and a lamp the game has only just loaded
        if (game::exists(mover) && roomplan::where(g_room.plan, local(game::coords(mover))) == roomplan::Where::In) g_guests = guests(g_room);
    }
    if (!game::exists(mover) || teleport::watching() || flying() || jobs::busy()) return;  // on the way somewhere: judged when it's over
    if (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return;
    const Vector3 at = game::coords(mover);
    const auto where = roomplan::where(g_room.plan, local(at));
    if (where == roomplan::Where::Away && !below(at)) {  // another save, a teleport, a hospital, the other lead: that spot isn't yours any more
        util::log("room: you're somewhere else: left as it is");
        const Ped who = g_home.who;
        if (game::exists(g_home.car) && !(Entity(g_home.car) == mover) && below(game::coords(g_home.car))) park(g_home.car);
        if (game::exists(who) && !(who == game::me()) && below(game::coords(who))) park(who);
        guestsToRubbish();
        g_leave = false;
        g_state = State::Out;
        throwAway(0.);
        return;
    }
    if (ENTITY::IS_ENTITY_DEAD(game::me()) || now < g_retryAt) return;
    bool broken = where != roomplan::Where::In;
    if (++g_frame % 30 == 0)
        for (size_t i = 0; i < g_room.floors && i < g_room.pieces.size(); ++i) broken |= !game::exists(g_room.pieces[i]);
    if (broken) util::log("room: its floor is gone, or you fell out: going back");
    if (broken || g_leave || (g_forWorkshop && now - g_wanted > 0.45)) {
        still(mover);
        if (!post(State::Leaving, "Back from the room", leaveJob)) letGo(mover);
        return;
    }
    const Vehicle v = game::vehicle();
    if (!game::exists(v) || v == g_tried || !game::driverSeat() || ENTITY::GET_ENTITY_SPEED(v) > 0.5f) {
        g_newSince = 0.;
    } else if (g_newSince <= 0.) {
        g_newSince = now;
    } else if (now - g_newSince > 0.8) {
        g_newSince = 0.;
        if (post(State::Going, "Building the room", refitJob)) g_tried = v;
    }
}

}  // namespace testroom
