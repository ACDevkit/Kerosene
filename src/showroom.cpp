// Kerosene - 3D Workshops: Vehicle > 3D Vehicle Workshop and Weapons > 3D Weapon
// Workshop.
//
// The pages are the Mod Shop's and Customize Weapons' own; this adds the camera round the vehicle or the gun, and shows the
// selected part on it before Enter (vshop::look..., wmods::look...). It's on while the menu shows one of the workshop's pages
// or a page opened from them, and everything goes back when it isn't: the part only shown, the game's camera, the vehicle
// or character held still, the keys.
//
// The camera is the script camera the Freecam and Spooner Mode use. Without one (it doesn't render) the parts still show.
#include "kerosene.h"
#include "camera_motion.h"
#include "carstats.h"
#include "showroom_math.h"
#include "vehdoors.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace showroom {
namespace {
enum class Kind { None, Car, Gun };
constexpr float kCarFov = 45.f, kGunFov = 35.f;
const wchar_t* kStateFile = L"state.ini";

int g_carPage = -1, g_gunPage = -1, g_savedPage = -1, g_doorsPage = -1;
bool g_live = true, g_follow = true, g_light = true;

struct Session {
    Kind kind = Kind::None;
    Ped me;
    Vehicle car;
    uint32_t gun = 0;
    int cam = -1;
    bool verified = false, noCam = false, aimed = false;
    double verifyAt = 0.;
    room::Orbit orbit;
    room::Rest rest;
    std::string looksAt;      // the part the camera is at
    room::P3 lo, hi;          // the model's box
    uint64_t model = 0;
    room::P3 target;          // where it looks, smoothed
    bool haveTarget = false;
    float front = 0.f;        // the way the vehicle's nose points; for a gun, the view from its side
    bool left = false;        // the gun is seen from its left
    bool wasFrozen = false;   // the vehicle was held still already (the Spooner)
    int rides = 0;            // parts the vehicle stands on that were changed (vshop::rideChanges)
    double looseUntil = 0.;   // let go for a moment, so it stands on the new ones
    double otherSince = 0.;   // another gun is in your hands
    Vector3 lastTurn;
    bool haveTurn = false;
    float wall = 1.f;         // how much of the way to the camera is free
    int frame = 0;
};
Session g_s;
vdoors::Doors g_doors;
carstats::Compare g_stats;
bool g_showStats = true;
std::string g_why;  // why there's no camera, for the page
double g_quietUntil = 0.;

room::P3 p3(const Vector3& v) { return {v.x, v.y, v.z}; }
Vector3 v3(room::P3 p) { return game::vec(p.x, p.y, p.z); }
float toGame(float rad) { return game::rotIsDegrees() ? rad * 57.2957795f : rad; }
float toRad(float v) { return game::rotIsDegrees() ? v * 0.01745329252f : v; }

void saveState(int on) {
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    ini.seti("workshop_active", on);
    ini.save(util::dataDir() + kStateFile, "# Kerosene runtime state (used to recover after a hot reload)\n");
}

// The model's box; an implausible answer (or none) leaves a usual one.
void readBox(uint64_t model) {
    if (g_s.model == model && model) return;
    g_s.model = model;
    const bool car = g_s.kind == Kind::Car;
    g_s.lo = car ? room::P3{-1.f, -2.4f, -0.6f} : room::P3{-0.25f, -0.03f, -0.1f};
    g_s.hi = car ? room::P3{1.f, 2.4f, 0.9f} : room::P3{0.25f, 0.03f, 0.1f};
    constexpr uint64_t kDims = 0x2FAB58182347222Aull;  // GET_MODEL_DIMENSIONS, as vehicles.cpp reads it
    if (!model || !game::nativeOk(kDims)) return;
    alignas(16) float mn[8] = {}, mx[8] = {};
    vh::invoke<void>(kDims, model, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const room::P3 lo{mn[0], mn[1], mn[2]}, hi{mx[0], mx[1], mx[2]}, size = hi - lo;
    const float most = std::max({size.x, size.y, size.z}), least = std::min({size.x, size.y, size.z});
    if (!std::isfinite(most) || !std::isfinite(least) || least < 0.005f || most < (car ? 0.8f : 0.05f) || most > (car ? 60.f : 3.f)) return;
    g_s.lo = lo, g_s.hi = hi;
    util::log("workshop: the model is %.2f x %.2f x %.2f m", size.x, size.y, size.z);
}
room::P3 at(const Entity& e, room::P3 local) { return p3(game::offset(e, local.x, local.y, local.z)); }

uint32_t inHand(const Ped& me) {
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON
    return uint32_t(w);
}

// ---- doors and ride height ------------------------------------------------------------------------------------------
bool hasDoor(int i) {
    return vh::invoke<int>(0x3893EDB145357016ull, Entity(g_s.car), util::joaat(vdoors::kDoors[i].bone)) >= 0;  // GET_ENTITY_BONE_INDEX_BY_NAME
}
const vdoors::Game kDoorGame = {
    hasDoor,
    [](int i) { return VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(g_s.car, i) > 0.1f; },  // one that a wall stops halfway is open too
    [](int i, bool open) {
        if (open) VEHICLE::SET_VEHICLE_DOOR_OPEN(g_s.car, i, i < 4, FALSE);  // loose: with you in the seat the door stays shut otherwise
        else VEHICLE::SET_VEHICLE_DOOR_SHUT(g_s.car, i, FALSE);
    },
    [](bool down) {
        if (down) VEHICLE::ROLL_DOWN_WINDOWS(g_s.car);
        else for (int i = 0; i < 8; ++i) VEHICLE::ROLL_UP_WINDOW(g_s.car, i);
    }};

// The vehicle is held still, and held still it doesn't come down or up on a new suspension, tire or wheel: let go for a
// moment after one goes on or off, then held again.
void standOnParts(double now) {
    if (const int n = vshop::rideChanges(); n != g_s.rides) {
        g_s.rides = n;
        if (g_s.looseUntil <= 0.) ENTITY::FREEZE_ENTITY_POSITION(g_s.car, FALSE);
        PHYSICS::ACTIVATE_PHYSICS(g_s.car);
        g_s.looseUntil = now + 0.8;
    }
    if (g_s.looseUntil <= 0. || now < g_s.looseUntil) return;
    g_s.looseUntil = 0.;
    ENTITY::FREEZE_ENTITY_POSITION(g_s.car, TRUE);
}

// What should be on now, and why not when it could be.
Kind wanted(uint32_t* gun) {
    g_why.clear();
    if (!ui::isOpen() || ui::menuCount() == 0) return Kind::None;
    const bool car = ui::onPath(g_carPage), weapon = !car && ui::onPath(g_gunPage);
    if (!car && !weapon) return Kind::None;
    const Ped me = game::me();
    if (!game::exists(me) || ENTITY::IS_ENTITY_DEAD(me)) return Kind::None;
    if (freecam::active() || spooner::active() || noclip::active()) {
        g_why = "Turn the freecam, Spooner Mode or Noclip off first";
        return Kind::None;
    }
    if (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || AUDIO::_0x5729033625EDA6F2()) {  // IS_CUTSCENE_PLAYING
        g_why = "Not during a cutscene or a loading screen";
        return Kind::None;
    }
    const Vehicle v = game::vehicle();
    if (car) {
        if (!game::exists(v)) {
            g_why = "Get in a vehicle";
            return Kind::None;
        }
        if (g_s.kind == Kind::Car && g_s.car == v) return Kind::Car;
        if (ENTITY::GET_ENTITY_SPEED(v) > 1.5f || (ENTITY::IS_ENTITY_IN_AIR(v) && !testroom::here())) {
            g_why = "Stop the vehicle first";
            return Kind::None;
        }
        return Kind::Car;
    }
    if (game::exists(v)) {
        g_why = "Get out of the vehicle first";
        return Kind::None;
    }
    *gun = g_s.kind == Kind::Gun ? g_s.gun : inHand(me);  // a gun being drawn again isn't in your hands for a moment
    if (!wmods::customizable(*gun)) {
        g_why = "Take a gun in your hands";
        return Kind::None;
    }
    return Kind::Gun;
}

bool othersCamera() { return freecam::active() || spooner::active(); }  // started this frame: the view is theirs
void camOff() {
    if (g_s.cam >= 0) {
        CAM::SET_CAM_ACTIVE(g_s.cam, FALSE);
        CAM::DESTROY_CAM(g_s.cam, FALSE);
        if (!othersCamera()) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    }
    g_s.cam = -1;
}

void leave() {
    if (g_s.kind == Kind::None) return;
    if (g_s.kind == Kind::Car) vshop::lookEnd();
    else wmods::lookEnd();
    camOff();
    if (g_s.kind == Kind::Car) g_doors.end(game::exists(g_s.car));
    if (g_s.kind == Kind::Car && game::exists(g_s.car)) ENTITY::FREEZE_ENTITY_POSITION(g_s.car, g_s.wasFrozen ? TRUE : FALSE);
    if (g_s.kind == Kind::Gun && game::exists(g_s.me) && !player::state().freeze && !othersCamera()) ENTITY::FREEZE_ENTITY_POSITION(g_s.me, FALSE);
    float mx = 0.f, my = 0.f;
    spooner::mouseTurn(false, false, 0.f, 60.f, &mx, &my);  // the cursor is let go
    spooner::mouseWheel(false);
    util::log("workshop: closed (mouse: %s)", spooner::mouseSource());
    g_s = Session{};
    g_quietUntil = util::now() + 0.4;
    saveState(0);
}
void unloadNow() { leave(); }  // natives work here; the gun's own part, if one was only shown, goes back after the reload

void enter(Kind kind, uint32_t gun, double now) {
    static const bool s_unload = util::onPluginUnload(&unloadNow);
    (void)s_unload;
    g_s = Session{};
    g_s.kind = kind;
    g_s.me = game::me();
    g_s.gun = gun;
    if (kind == Kind::Car) {
        g_s.car = game::vehicle();
        if (ENTITY::_IS_ENTITY_FROZEN(g_s.car)) {  // believed only if it says no once let go: a wrong yes would leave you stuck
            ENTITY::FREEZE_ENTITY_POSITION(g_s.car, FALSE);
            g_s.wasFrozen = !ENTITY::_IS_ENTITY_FROZEN(g_s.car);
        }
        ENTITY::FREEZE_ENTITY_POSITION(g_s.car, TRUE);
        vshop::lookBegin(g_s.car);
        g_s.rides = vshop::rideChanges();
        g_doors.begin(kDoorGame);
        g_stats = carstats::Compare{};
    } else {
        ENTITY::FREEZE_ENTITY_POSITION(g_s.me, TRUE);
        if (wmods::pageWeapon() != gun) {  // the menu was closed on a page of the gun you had then
            for (int i = 0; i < 12 && ui::currentMenu() != g_gunPage; ++i) ui::pop();
        }
    }
    if (ui::currentMenu() == g_carPage || ui::currentMenu() == g_gunPage || ui::currentMenu() == g_doorsPage) ui::refresh();  // it can still say what was missing
    saveState(g_s.wasFrozen ? 2 : 1);
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    const uint32_t saved = uint32_t(strtoul(ini.get("freecam_cam_hash", "0").c_str(), nullptr, 0));
    if (game::nativeOk(0x15B993B9A8320786ull)) g_s.cam = CAM::CREATE_CAMERA(saved ? saved : util::joaat("DEFAULT_SCRIPTED_CAMERA"), FALSE);
    g_s.noCam = g_s.cam < 0;
    g_s.verifyAt = now + 0.6;
    if (g_s.noCam) util::notify("The workshop's camera didn't start: the parts still show on it");
    spooner::mouseWheel(true);  // turns made before don't count
    util::log("workshop: %s, camera %d", kind == Kind::Car ? "vehicle" : "gun", g_s.cam);
}

// The gun's own entity, its length's two ends, the muzzle first. False: it can't be found (it's being drawn again).
bool gunEnds(room::P3* muzzle, room::P3* butt, room::P3* middle) {
    const Entity e = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(g_s.me, 0);
    if (!game::exists(e)) return false;
    readBox(game::modelOf(e));
    const room::P3 c = (g_s.lo + g_s.hi) * 0.5f, size = g_s.hi - g_s.lo;
    room::P3 a = c, b = c;
    // A gun's origin is at its grip: the end farther from it is the muzzle.
    if (size.x >= size.y && size.x >= size.z) a.x = g_s.lo.x, b.x = g_s.hi.x;
    else if (size.y >= size.z) a.y = g_s.lo.y, b.y = g_s.hi.y;
    else a.z = g_s.lo.z, b.z = g_s.hi.z;
    const bool swap = size.x >= size.y && size.x >= size.z ? -a.x > b.x : size.y >= size.z ? -a.y > b.y : -a.z > b.z;
    *muzzle = at(e, swap ? a : b);
    *butt = at(e, swap ? b : a);
    *middle = at(e, c);
    return room::length(*middle - p3(game::coords(g_s.me))) < 3.f;
}

// The view of the selected row, when it changed.
void follow(float whole) {
    const int menu = ui::currentMenu(), index = ui::selected();
    std::string key = "all";
    room::View view;
    if (g_s.kind == Kind::Car) {
        vshop::Row r;
        if (vshop::rowAt(menu, index, &r) && r.slot) {
            const std::string name = vshop::slotEnglish(r.slot);
            key = util::fmt("%08X", r.slot);
            view = room::carView(name, vshop::wheelSlot(r.slot));
        }
    } else {
        const std::string part = wmods::rowAt(menu, index);
        if (!part.empty()) key = part;
        view = room::gunView(part);
        if (g_s.left) view.from = -view.from;
    }
    const float front = g_s.kind == Kind::Car ? g_s.front : g_s.front - room::kPi;
    if (g_s.aimed && (key == g_s.looksAt || !g_follow)) return;
    if (!g_s.aimed || g_follow) g_s.orbit.aim(view, front, whole, !g_s.aimed);
    g_s.aimed = true;
    g_s.looksAt = key;
}

float stick(SHORT v) {  // as the freecam's: past the dead zone, finer near the middle
    const float f = std::clamp(float(v) / 32767.f, -1.f, 1.f), a = std::fabs(f);
    if (a < 0.15f) return 0.f;
    const float k = (a - 0.15f) / 0.85f;
    return std::copysign(k * (0.35f + 0.65f * k * k), f);
}
void turnAndZoom(float dt, float whole, float fov) {
    const bool ownStick = pads::cameraPadKept();
    const Vector3 gr = CAM::GET_GAMEPLAY_CAM_ROT(2);
    float gy = 0.f, gp = 0.f, mx = 0.f, my = 0.f;  // how far the game's camera turned: the mouse, where its own counts don't get here
    if (g_s.haveTurn) gy = room::wrap(toRad(gr.z) - toRad(g_s.lastTurn.z)), gp = toRad(gr.x) - toRad(g_s.lastTurn.x);
    g_s.lastTurn = gr;
    g_s.haveTurn = true;
    float yaw = 0.f, pitch = 0.f;
    // 60: a small view doesn't slow it, it turns round the thing instead of looking about
    if (!spooner::mouseTurn(true, ownStick, std::fabs(gy) + std::fabs(gp), 60.f, &mx, &my)) yaw += gy, pitch += gp;
    yaw -= mx;
    pitch -= my;
    float zoom = float(spooner::mouseWheel(true));
    util::Pad pad;
    if (util::padState(&pad)) {
        if (ownStick) {
            yaw -= stick(pad.rx) * 2.6f * camfeel::stick() * dt;
            pitch += stick(pad.ry) * 1.7f * camfeel::stick() * dt;
        }
        zoom += (float(pad.rightTrigger) - float(pad.leftTrigger)) / 255.f * 9.f * dt;
    }
    (void)fov;
    g_s.orbit.turn(yaw, pitch);
    if (zoom != 0.f) g_s.orbit.zoom(zoom, whole * 0.3f, whole * 2.2f);
}

// How much of the way from the target to the camera is free of walls (0.25 to 1): the map only, not the vehicle or people.
float freeWay(room::P3 from, room::P3 to, const Entity& ignore) {
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(v3(from), v3(to), 1, ignore, 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);  // GET_SHAPE_TEST_RESULT
    if (st != 2 || !(hit[0] & 0xFF)) return 1.f;
    Vector3 p;
    memcpy(&p, end, sizeof(p));
    const float all = room::length(to - from);
    return all < 0.01f ? 1.f : std::clamp((room::length(p3(p) - from) - 0.15f) / all, 0.25f, 1.f);
}

void camera(double now, float dt) {
    room::P3 target;
    float whole = 5.f, fov = kCarFov, floor = -1e9f;
    if (g_s.kind == Kind::Car) {
        readBox(game::modelOf(g_s.car));
        const room::P3 c = (g_s.lo + g_s.hi) * 0.5f, half = (g_s.hi - g_s.lo) * 0.5f;
        g_s.front = game::heading(g_s.car);
        if (game::rotIsDegrees()) g_s.front *= 0.01745329252f;
        whole = std::max(half.y, half.x) * 2.3f + 1.2f;
        follow(whole);
        const room::P3 a = g_s.orbit.at;
        target = at(g_s.car, {c.x + a.x * half.x, c.y + a.y * half.y, c.z + a.z * half.z});
        floor = at(g_s.car, {0.f, 0.f, g_s.lo.z}).z + 0.25f;
    } else {
        fov = kGunFov;
        room::P3 muzzle, butt, middle;
        const room::P3 me = p3(game::coords(g_s.me));
        if (gunEnds(&muzzle, &butt, &middle)) {
            if (!g_s.haveTarget) {
                g_s.front = room::sideYaw(muzzle - butt, middle, me, toRad(game::heading(g_s.me)) + room::kPi);
                g_s.left = room::onLeft(muzzle - butt, g_s.front);
            }
            const float len = std::max(0.15f, room::length(muzzle - butt));
            whole = len * 1.5f + 0.4f;
            follow(whole);
            target = middle + (muzzle - butt) * (0.5f * g_s.orbit.at.y);
        } else if (g_s.haveTarget) {
            target = g_s.target;  // being drawn again: hold still
            whole = g_s.orbit.gDist;
        } else {
            return;
        }
        floor = me.z - 0.8f;
    }
    turnAndZoom(dt, g_s.kind == Kind::Gun && !g_s.aimed ? 1.f : whole, fov);
    g_s.orbit.step(dt);
    // The gun moves with the hands: followed softly. The vehicle is held still.
    const float k = g_s.haveTarget && g_s.kind == Kind::Gun ? room::ease(dt, 0.18f) : 1.f;
    g_s.target = g_s.haveTarget ? g_s.target + (target - g_s.target) * k : target;
    g_s.haveTarget = true;

    const float mid = room::freeMiddle(ui::menuX(), ui::menuWidth());
    const auto place = [&](float dist) {
        return room::place(g_s.target, g_s.orbit.yaw, g_s.orbit.pitch, dist, room::sideShift(mid, fov * 0.01745329252f, ui::winAspect(), dist));
    };
    room::P3 pos = place(g_s.orbit.dist);
    if (g_s.frame++ % 3 == 0) {
        const float free = freeWay(g_s.target, pos, g_s.kind == Kind::Car ? Entity(g_s.car) : Entity(g_s.me));
        g_s.wall = free < g_s.wall ? free : g_s.wall + (free - g_s.wall) * 0.2f;
    }
    const float dist = g_s.orbit.dist * g_s.wall;
    pos = place(dist);
    pos.z = std::max(pos.z, floor);
    pos = g_s.target + (pos - g_s.target) * testroom::cameraWay(v3(g_s.target), v3(pos));  // inside the room's walls
    CAM::SET_CAM_COORD(g_s.cam, v3(pos), FALSE);
    CAM::SET_CAM_ROT(g_s.cam, game::vec(toGame(g_s.orbit.pitch), 0.f, toGame(g_s.orbit.yaw)), 2, FALSE);
    CAM::SET_CAM_FOV(g_s.cam, fov);
    if (g_s.frame == 1) {  // in its place before it's shown
        CAM::SET_CAM_NEAR_CLIP(g_s.cam, 0.05f);
        CAM::SET_CAM_ACTIVE(g_s.cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        g_s.verifyAt = now + 0.6;
    }
    if (g_light && !testroom::here()) GRAPHICS::DRAW_LIGHT_WITH_RANGE(v3(pos + room::P3{0.f, 0.f, 0.4f}), 255, 250, 240, dist * 2.5f, g_s.kind == Kind::Car ? 150.f : 20.f);
    if (!g_s.verified && g_s.frame > 1 && now >= g_s.verifyAt) {
        const float off = room::length(p3(CAM::GET_FINAL_RENDERED_CAM_COORD()) - pos);
        g_s.verified = CAM::IS_CAM_RENDERING(g_s.cam) || off < 1.5f;
        util::log("workshop: the camera %s (%.2f m off)", g_s.verified ? "renders" : "doesn't render", off);
        if (!g_s.verified) {
            camOff();
            g_s.noCam = true;
            util::notify("The workshop's camera didn't start: the parts still show on it");
        }
    }
}

void commonRows(ui::Menu& m, bool car) {
    m.info("Workshop", "Mouse or right stick: turn round it. Wheel or triggers: nearer and farther. Up / Down: the part. Enter: keep it.", [] {
        if (testroom::busy()) return util::fmt("%s %d%%", i18n::tr("Building the room").c_str(), testroom::percent());
        if (g_s.kind == Kind::None) return i18n::tr(g_why.empty() ? "Starting..." : g_why);
        return g_s.noCam ? i18n::tr("On, without the camera") : i18n::tr("On");
    });
    m.toggle("Show Parts at Once", &g_live, "The selected part is on it before you press Enter, and goes back if you don't.", [] {
        if (!g_live) vshop::lookDrop();
    }).noSave();
    m.toggle("Camera Goes to the Part", &g_follow, "The camera moves to what you're changing: wheels from the side, a spoiler from behind.").noSave();
    m.toggle("Workshop Light", &g_light, "A soft light from the camera, for the night. The room has its own lamps.").noSave();
    if (car) m.toggle("Show Stats", &g_showStats, "The vehicle's top speed, brakes, grip and weight beside its performance and wheel parts, and what the selected part changes.").noSave();
    testroom::rows(m);
    m.action("Whole View", "The camera back to all of it.", [] { g_s.aimed = false; });
    m.action("As It Was", car ? "The vehicle's parts as they were when the workshop first opened on it."
                              : "The gun's parts and finishes as they were when the workshop first opened on it.", [car] {
        if (g_s.kind == Kind::None) return util::notify("%s", g_why.empty() ? "Starting..." : g_why.c_str());
        if (car) vshop::lookOriginal();
        else wmods::lookOriginal();
    });
}
void buildDoors(ui::Menu& m) {
    if (!g_doors.on()) {
        m.info("Doors", "They open while the workshop is on.", [] { return i18n::tr(g_why.empty() ? "Starting..." : g_why); });
        return;
    }
    const auto state = [](bool open) { return i18n::tr(open ? "Open" : "Shut"); };
    if (g_doors.count()) {
        m.action("Open Everything", "Every door, the hood, the trunk and the windows.", [] {
             g_doors.all(true, util::now());
             g_doors.windows(true);
         })
            .val([] { return util::fmt("%d / %d", g_doors.openCount(), g_doors.count()); });
        m.action("Shut Everything", "Closing the workshop does it too.", [] {
            g_doors.all(false, util::now());
            g_doors.windows(false);
        });
        for (int i = 0; i < vdoors::kCount; ++i)
            if (g_doors.has(i))
                m.action(vdoors::kDoors[i].name, "Enter opens it and shuts it. You can change parts while it's open.",
                         [i] { g_doors.set(i, !g_doors.open(i), util::now()); })
                    .val([i, state] { return state(g_doors.open(i)); });
    } else {
        m.info("No doors", "This vehicle has no door, hood or trunk that opens.");
    }
    m.action("Windows", "All the side windows down, and up again.", [] { g_doors.windows(!g_doors.windowsDown()); })
        .val([] { return i18n::tr(g_doors.windowsDown() ? "Down" : "Up"); });
}
void buildCar(ui::Menu& m) {
    commonRows(m, true);
    if (!vshop::lookSupported())
        m.info("Parts show after Enter", "This ViceHook has no part calls (0.9.0 has them), so a part can't be shown before it's chosen.");
    if (!game::exists(game::vehicle())) {
        m.info("Get in a vehicle", "The workshop changes the vehicle you're in.");
        return;
    }
    m.link("Doors, Hood & Trunk", g_doorsPage, "Open the doors, hood, trunk and windows to see inside while you change parts. They shut when the workshop closes.")
        .val([] { return g_doors.openCount() ? util::fmt(i18n::tr("%d open").c_str(), g_doors.openCount()) : std::string(); });
    vshop::groupRows(m);
    m.link("Saved Vehicles", g_savedPage, "Save the vehicle as it is now, or bring one back.");
}
void buildGunPage(ui::Menu& m) {
    commonRows(m, false);
    const uint32_t gun = g_s.kind == Kind::Gun ? g_s.gun : inHand(game::me());
    if (!wmods::customizable(gun)) {
        m.info("Take a gun in your hands", "The workshop changes the gun you hold. Close the menu, draw it and come back.");
        return;
    }
    wmods::gunRows(m, gun);
    m.title = weapons::label(gun);
}
}  // namespace

bool active() { return g_s.kind != Kind::None; }

int carMenu(int savedVehicles) {
    g_savedPage = savedVehicles;
    g_carPage = ui::create("3D Vehicle Workshop", "vehicle_shop");
    ui::get(g_carPage).remember = false;
    ui::get(g_carPage).copies = true;  // the Mod Shop's rows again
    ui::get(g_carPage).rebuild = buildCar;
    g_doorsPage = ui::create("Doors, Hood & Trunk", "vehicle_shop");
    ui::get(g_doorsPage).remember = false;
    ui::get(g_doorsPage).rebuild = buildDoors;
    return g_carPage;
}
int gunMenu() {
    g_gunPage = ui::create("3D Weapon Workshop", "weapon_customize");
    ui::get(g_gunPage).remember = false;
    ui::get(g_gunPage).copies = true;
    ui::get(g_gunPage).rebuild = buildGunPage;
    return g_gunPage;
}

void recoverAfterReload() {
    wmods::lookRecover();
    util::Ini ini;
    const int was = ini.load(util::dataDir() + kStateFile) ? ini.geti("workshop_active", 0) : 0;
    if (!was) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    const Ped me = game::me();
    const Vehicle v = game::vehicle();
    if (me.valid()) ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
    if (game::exists(v) && was != 2) ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
    saveState(0);
    util::log("workshop: the camera given back after an unload");
}

void tick(double now, float dt) {
    vshop::lookTick(now);
    wmods::lookTick();
    uint32_t gun = 0;
    const Kind want = testroom::busy() ? Kind::None : wanted(&gun);
    testroom::tick(now, ui::isOpen() && ui::menuCount() > 0 && (ui::onPath(g_carPage) || ui::onPath(g_gunPage)));
    if (g_s.kind != Kind::None && (want != g_s.kind || !(g_s.me == game::me()) || (want == Kind::Car && !(g_s.car == game::vehicle())))) leave();
    if (g_s.kind == Kind::Gun) {  // another gun taken in hand (Give Weapons from Favorites): the workshop goes to that one
        const uint32_t held = inHand(g_s.me);
        if (held == g_s.gun || !wmods::customizable(held) || jobs::busy()) g_s.otherSince = 0.;
        else if (g_s.otherSince <= 0.) g_s.otherSince = now;
        else if (now - g_s.otherSince > 1.5) leave();
    }
    if (g_s.kind == Kind::None) {
        static std::string s_said;  // the log says once what it waits for
        if (g_why != s_said && !(s_said = g_why).empty()) util::log("workshop: not on: %s", g_why.c_str());
        if (want == Kind::None || now < g_quietUntil || !testroom::ready()) return;  // built first, when it opens there
        enter(want, gun, now);
    }
    // Nothing reaches the game: no driving, no walking on the spot, no shot from a click. The menu still gets its keys.
    pads::block(VH_BLOCK_KEYBOARD);
    pads::keepCameraPad(true);
    PLAYER::DISABLE_PLAYER_FIRING(static_cast<Any>(game::player()), TRUE);
    if (g_s.kind == Kind::Gun) wmods::lookBegin(g_s.gun);

    const int menu = ui::currentMenu(), index = ui::selected();
    if (g_s.kind == Kind::Car) {
        const long long key = ((long long)(menu) << 32) | (unsigned(index) & 0xFFFFFFFFu);
        const bool rested = g_s.rest.on(key, now, 0.25);
        vshop::Row r;
        if (!g_live || !vshop::rowAt(menu, index, &r)) vshop::lookDrop();
        else if (rested) vshop::lookShow(r);
        standOnParts(now);
        g_doors.tick(now);
        if (g_showStats && vshop::statsPage(menu)) g_stats.read(vshop::stats(g_s.car), vshop::lookShown(), now);
    } else {
        const long long key = wmods::rowChoice(menu, index);
        const bool whole = wmods::rowAt(menu, index) == "Weapon";
        const bool rested = g_s.rest.on(key, now, whole ? 0.6 : 0.3);
        wmods::lookRow(menu, index, g_live && rested && key >= 0);
    }
    if (g_s.cam >= 0) camera(now, dt);
}

void off() { leave(); }

// The stats beside the performance and wheel pages, on the side the menu leaves free: the bar is what the vehicle has now, the
// green or red end what the part that's only shown would change.
void drawStats() {
    const ui::PanelLook& L = ui::panelLook();
    int rows = 0;
    for (int i = 0; i < carstats::kCount; ++i) rows += g_stats.now.has[i];
    if (!rows) return;
    constexpr float w = 0.215f, rowH = 0.047f, pad = 0.011f;
    const bool menuLeft = ui::menuX() + ui::menuWidth() / 2.f < 0.5f;
    const float x = menuLeft ? 1.f - 0.03f - w : 0.03f, top = 0.07f;
    ui::rect(x, top, w, L.titleH, L.titleBar);
    ui::rect(x, top + L.titleH, w, rowH * float(rows) + 0.012f, L.panel);
    const std::string name = models::vehicleName(game::modelOf(g_s.car));
    ui::text(ui::fitText(name.empty() ? i18n::tr("Vehicle Stats") : name, w - 2.f * pad, L.textTitle), x + pad, top + L.titleH / 2.f, L.textTitle, L.text, 0);
    float y = top + L.titleH + 0.006f;
    for (int i = 0; i < carstats::kCount; ++i) {
        if (!g_stats.now.has[i]) continue;
        const float now = g_stats.now.v[i], own = g_stats.own.has[i] ? g_stats.own.v[i] : now;
        const int change = carstats::change(i, g_stats.own, g_stats.now);
        const uint32_t tint = change > 0 ? 0x58D68DFFu : 0xE8636BFFu;
        ui::text(i18n::tr(carstats::kInfo[i].name), x + pad, y + 0.015f, L.textDesc, L.textDim, 0);
        const std::string value = vshop::statText(i, change ? own : now, now);
        ui::text(value, x + w - pad, y + 0.015f, L.textDesc, change ? tint : L.text, 2);
        const float full = w - 2.f * pad, a = carstats::bar(i, std::min(own, now)) * full, b = carstats::bar(i, std::max(own, now)) * full;
        ui::rect(x + pad, y + 0.031f, full, 0.007f, L.track);
        ui::rect(x + pad, y + 0.031f, a, 0.007f, ui::accent());
        if (change) ui::rect(x + pad + a, y + 0.031f, std::max(b - a, ui::PX(2.f)), 0.007f, tint);
        y += rowH;
    }
}

void drawHud() {
    if (g_s.kind == Kind::Car && g_showStats && !ui::hidden() && vshop::statsPage(ui::currentMenu())) drawStats();
    if (g_s.kind != Kind::Gun || !wmods::lookBusy() || ui::hidden()) return;
    const float x = room::freeMiddle(ui::menuX(), ui::menuWidth());
    ui::text(i18n::tr("Fitting..."), x, 0.93f, 0.0125f, 0xE9E4F5FF, 1);
}

}  // namespace showroom
