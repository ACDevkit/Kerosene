// Kerosene - No Speed Limit (0.15.1, Vehicle > Performance): past its own top speed the vehicle you drive goes on gaining
// while you hold the accelerator all the way down.
//
// Top Speed Boost makes a car's gears taller, +100% at most, and no one number in this build lifts the top of every kind
// of vehicle: a car's is its gearing, a plane's its propeller against the air, and a helicopter has no gears. So this
// begins where the vehicle's own speed ends and adds a little each second from there (speedpush.h decides, tested without
// the game), as far as Extra Top Speed says. Gentle on purpose. The first version began in corners, added 36 km/h each
// second and set the whole speed along the way the car faces, so cars turned as if on rails and got out of hand. Now:
// - it begins at the top speed the game works out for a car (Top Speed Boost is in that number). Boats, aircraft and
//   bicycles have no such number: there it begins where the vehicle stops gaining on a straight and level way;
// - 3 m/s each second unless you pick more, and +50% at most on land and water unless you pick more;
// - only speed along the way it faces is added, so a slide stays the driver's. Letting go, braking, steering hard or
//   sliding ends the push, and the vehicle slows down as it always does;
// - nothing on trains, in Noclip, during a teleport, or when you aren't the driver.
//
// The game's physics hold a vehicle at 150 m/s (540 km/h), a plane at 250. From 100 m/s on SET_ENTITY_MAX_SPEED moves that
// away, and -1 gives the model's own back: when this is off, when you leave the vehicle, and before a plugin reload.
// UI fiber (tick from the main loop, menu actions).
#include "kerosene.h"
#include "plane_boost.h"
#include "speedpush.h"

namespace nolimit {
namespace {
namespace id {
constexpr uint64_t IS_THIS_MODEL_A_PLANE           = 0x535078529427C5E3ull;
constexpr uint64_t IS_THIS_MODEL_A_HELI            = 0x6241EB3F464A92E9ull;
constexpr uint64_t IS_THIS_MODEL_A_TRAIN           = 0x3E120E8B03F73707ull;
constexpr uint64_t IS_THIS_MODEL_A_BICYCLE         = 0xD7CA5AE9D45F5198ull;  // no name in the native list: it's model type 8
constexpr uint64_t SET_ENTITY_MAX_SPEED            = 0x92685101D5F8B3BFull;
constexpr uint64_t GET_ENTITY_SPEED_VECTOR         = 0x95BE623A0D24F67Eull;
constexpr uint64_t GET_VEHICLE_ESTIMATED_MAX_SPEED = 0x6EAD60F401AD0CBBull;
}  // namespace id

constexpr float kExtra[] = {0.25f, 0.5f, 0.75f, 1.f, 1.5f, 2.f, 3.f, 0.f};  // 0: no limit
const char* const kExtraNames[] = {"+25%", "+50%", "+75%", "+100%", "+150%", "+200%", "+300%", "No limit"};
constexpr int kExtraCount = int(std::size(kExtra));
constexpr float kStop = 1000.f;      // m/s: no further, whatever is picked
constexpr float kLiftFrom = 100.f;   // m/s: the game's own limit goes from here on
constexpr int kLiftEvery = 250;      // ms: and again, in case a script sets it back
constexpr int kOwnEvery = 1000;      // ms: Top Speed Boost changes a car's own top

enum class Kind { Road, Boat, Plane, Heli, Bicycle, Train };
struct Drive {  // the vehicle you drive
    Vehicle v;
    Kind kind = Kind::Road;
    speedpush::Push push;
    float own = 0.f;    // its own top speed by the game's number, m/s; 0: it has none
    float steer = 0.f;  // 0 straight ... 1 all the way, smoothed
    int ownMs = -1, liftMs = -1;
};

bool g_on = false;
int g_extra = 1, g_extraAir = kExtraCount - 1;
float g_gain = 3.f;  // m/s each second
int g_ms = -1;
Drive g_drive;
Vehicle g_lifted;  // the vehicle whose limit is out of the way

bool supported() {
    for (uint64_t n : {id::IS_THIS_MODEL_A_PLANE, id::IS_THIS_MODEL_A_HELI, id::IS_THIS_MODEL_A_TRAIN,
                       id::IS_THIS_MODEL_A_BICYCLE, id::SET_ENTITY_MAX_SPEED, id::GET_ENTITY_SPEED_VECTOR,
                       id::GET_VEHICLE_ESTIMATED_MAX_SPEED})
        if (!game::nativeOk(n)) return false;
    return true;
}

Kind kindOf(const Vehicle& v) {
    const uint64_t key = game::modelOf(v);
    auto is = [key](uint64_t native) { return (vh::invoke<uint64_t>(native, key) & 0xFF) != 0; };
    if (is(id::IS_THIS_MODEL_A_PLANE)) return Kind::Plane;
    if (is(id::IS_THIS_MODEL_A_HELI)) return Kind::Heli;
    if (is(id::IS_THIS_MODEL_A_TRAIN)) return Kind::Train;
    if (is(id::IS_THIS_MODEL_A_BICYCLE)) return Kind::Bicycle;
    return game::modelIsBoat(key) ? Kind::Boat : Kind::Road;
}

float ownTop(const Vehicle& v, Kind kind) {
    if (kind != Kind::Road) return 0.f;  // boats and planes all have 100 there, helicopters and bicycles nothing useful
    const float top = vh::invoke<float>(id::GET_VEHICLE_ESTIMATED_MAX_SPEED, v);
    return std::isfinite(top) && top >= 15.f && top <= 300.f ? top : 0.f;
}

// Also the unload handler: natives allowed, nothing waits.
void giveBack() {
    if (!g_lifted.valid()) return;
    if (game::exists(g_lifted)) vh::invoke<void>(id::SET_ENTITY_MAX_SPEED, g_lifted, -1.f);
    g_lifted = Vehicle();
    util::log("no speed limit: the vehicle has its own limit back");
}

bool due(int* last, int ms, int every) {
    if (*last >= 0 && ms >= *last && ms - *last < every) return false;
    *last = ms;
    return true;
}
}  // namespace

void tick() {
    const Vehicle v = g_on ? game::vehicle() : Vehicle();
    if (g_lifted.valid() && g_lifted != v) giveBack();  // switched off by anything, or you left it
    if (!v.valid()) {
        if (g_drive.v.valid()) g_drive = Drive();
        g_ms = -1;
        return;
    }
    const int ms = MISC::GET_GAME_TIMER();
    const int step = g_ms < 0 ? 0 : ms - g_ms;
    g_ms = ms;
    if (step == 0) return;  // paused (the timer stands): it goes on afterwards
    Drive& d = g_drive;
    if (d.v != v) {
        d = Drive();
        d.v = v;
        d.kind = kindOf(v);
    }
    if (due(&d.ownMs, ms, kOwnEvery)) d.own = ownTop(v, d.kind);
    const bool plane = d.kind == Kind::Plane, heli = d.kind == Kind::Heli, boat = d.kind == Kind::Boat;
    // A step over 0.25 s is a load: it begins again after it.
    const bool may = step > 0 && step <= 250 && d.kind != Kind::Train && !noclip::active() && !teleport::busy() &&
                     VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == game::me();
    const float dt = std::min(0.1f, float(std::max(0, step)) / 1000.f);

    util::Pad pad{};
    const bool padOk = util::padFollow(&pad), typing = ui::textInputActive();
    // A helicopter goes where it leans: the left stick, or Numpad 8 when that isn't moving through the menu.
    const bool gas = heli ? (padOk && pad.ly > 22000) || (!typing && !ui::isOpen() && ui::keyDown(VK_NUMPAD8))
                          : (padOk && pad.rightTrigger > 225) || (!typing && ui::keyDown('W'));
    bool brake = !heli && ((padOk && pad.leftTrigger > 64) || (!typing && ui::keyDown('S')));
    if (plane) {  // the same brake that takes Engine Power and Top Speed Boost off (vehicles.cpp, 0.15.0)
        static const Hash s_down = util::joaat("INPUT_VEH_PLANE_THROTTLE_DOWN");
        brake = brake || (padOk && pad.leftTrigger / 255.f > planeboost::kPressed) || PAD::GET_CONTROL_UNBOUND_NORMAL(0, s_down) > planeboost::kPressed;
    }
    const bool keys = !typing && (ui::keyDown('A') || ui::keyDown('D'));
    const float turn = keys ? 1.f : padOk ? std::min(1.f, std::fabs(float(pad.lx)) / 32767.f) : 0.f;
    d.steer += (turn - d.steer) * std::min(1.f, dt / 0.12f);  // a tap on A or D is a small correction

    const Vector3 vel = vh::invoke<Vector3>(id::GET_ENTITY_SPEED_VECTOR, v, FALSE);  // world space
    const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
    const float all = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
    const float ahead = vel.x * fwd.x + vel.y * fwd.y + vel.z * fwd.z;
    // Not in a slide or a spin (14 degrees off, a plane pulling hard 26), nor a helicopter that mostly climbs or falls.
    const bool straight = heli ? std::hypot(vel.x, vel.y) > 0.7f * all : ahead > (plane ? 0.9f : 0.97f) * all;
    speedpush::In in;
    in.now = double(ms) / 1000.0;
    in.dt = dt;
    in.speed = heli ? all : ahead;
    in.gas = may && gas && !brake && straight;
    in.air = plane || heli;
    in.grip = in.air || boat || !ENTITY::IS_ENTITY_IN_AIR(v);  // a boat skips over the waves
    in.steer = in.air ? 0.f : d.steer;                         // aircraft turn by banking: their speed stays
    in.fair = heli ? std::fabs(vel.z) < 0.2f * all             // a boat runs with its bow up
                   : std::fabs(fwd.z) < (plane ? 0.17f : boat ? 0.25f : 0.06f) && d.steer < 0.25f;
    in.own = d.own;
    in.least = plane ? 35.f : heli ? 25.f : boat || d.kind == Kind::Bicycle ? 8.f : 40.f;
    in.gain = std::clamp(g_gain, 1.f, 50.f);
    in.extra = kExtra[std::clamp(in.air ? g_extraAir : g_extra, 0, kExtraCount - 1)];
    in.stop = kStop;
    const float to = speedpush::step(&d.push, in);
    if (may && std::max(to, in.speed) >= kLiftFrom && due(&d.liftMs, ms, kLiftEvery)) {
        vh::invoke<void>(id::SET_ENTITY_MAX_SPEED, v, kStop);
        if (!g_lifted.valid()) util::log("no speed limit: %.0f m/s, the vehicle's own limit is out of the way", in.speed);
        g_lifted = v;
    }
    if (to <= 0.f) return;
    const float add = to - in.speed, times = to / all;  // sideways speed stays as it is
    ENTITY::SET_ENTITY_VELOCITY(v, heli ? game::vec(vel.x * times, vel.y * times, vel.z * times)
                                        : game::vec(vel.x + fwd.x * add, vel.y + fwd.y * add, vel.z + fwd.z * add));
}

void reset() {
    g_on = false;
    giveBack();
}

void rows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);  // a reload: no vehicle left without its limit
    (void)s_unloadHandler;
    const std::vector<std::string> extra(std::begin(kExtraNames), std::end(kExtraNames));
    m.toggle("No Speed Limit", &g_on, "Every vehicle you drive goes on past its own top speed, gently, while you hold the "
             "accelerator all the way down (RT or W; in a helicopter the left stick forward), as far as the rows below say. "
             "Letting go, braking or steering hard slows it down as usual.",
             [] {
                 if (!g_on || supported()) return;
                 g_on = false;
                 util::notify("No Speed Limit needs natives this game build doesn't have");
             })
        .markNew("0.15.1")
        .list("Extra Top Speed", &g_extra, extra, "No Speed Limit on land and water: how far past its own top speed a vehicle "
              "may go. +50% makes a car that does 200 km/h do 300. No limit: up to a safety stop at 3600 km/h.")
        .markNew("0.15.1")
        .list("Extra Air Speed", &g_extraAir, extra, "No Speed Limit in planes and helicopters. No limit: they go on "
              "gaining while you hold the throttle all the way down. Let go and the air slows them down, so you can land.")
        .markNew("0.15.1")
        .real("Speed Gain", &g_gain, 1.f, 50.f, 1.f, "%.0f m/s", "No Speed Limit: the speed gained each second past the "
              "vehicle's own top. 3 m/s is 11 km/h.")
        .markNew("0.15.1");
}
}  // namespace nolimit
