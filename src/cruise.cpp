// Kerosene - Cruise Control and Speed Limiter (0.15.6, Vehicle > Cruise & Speed Limiter), for the road vehicle you drive
// (vehicles::drivetrainSupported, as the Handling Tuner and Brake Power: an aircraft held slow would fall).
//
// Speed Limiter: SET_ENTITY_MAX_SPEED, the most the game's physics lets an entity move, falling too. A value below 0 is the
// model's own limit again, so there's nothing to read first and keep: the car gets that when the limiter is switched off,
// when you leave the driver's seat or change cars, and before a plugin reload.
//
// Cruise Control: each frame the speed ahead is brought back to the one it holds, by kPull and kPullFast at most, so hills
// and corners feel like a car's; the speed sideways and up stays the game's. While you accelerate it does nothing, then it
// holds the new speed. Braking, the handbrake, a crash, leaving the seat, Auto Drive, Noclip and a teleport switch it off.
// (Setting the whole speed every frame, SET_VEHICLE_FORWARD_SPEED, would leave both pedals without any effect.)
// UI fiber.
#include "kerosene.h"

namespace vehicles { bool drivetrainSupported(uint64_t model); }  // a road vehicle: no boat, aircraft or trailer

namespace vcruise {
namespace {
constexpr uint64_t kSetMaxSpeed = 0x92685101D5F8B3BFull;  // SET_ENTITY_MAX_SPEED (entity, m/s)
constexpr uint64_t kSpeedVector = 0x95BE623A0D24F67Eull;  // GET_ENTITY_SPEED_VECTOR (entity, BOOL relative)
constexpr float kSlowest = 3.f;   // m/s: slower than this there's nothing to hold
constexpr float kPull = 5.f;         // m/s per second: the most Cruise Control adds or takes; a car's brakes take about 8
constexpr float kPullFast = 0.003f;  // and this x speed x speed more: past its own top speed a car lost 5.3 at 40 m/s in game
constexpr float kStronger = 3.f;     // m/s off the speed it holds: a crash, a boost: not its to undo

bool g_cruise = false, g_limiter = false;
int g_limitKmh = 80;
float g_hold = 0.f;  // m/s Cruise Control holds; 0: none yet (you accelerate, or the car stands)
int g_ms = -1;       // the game timer at its last frame; -1: none yet
Vehicle g_limited;   // the car that has the limit
double g_next = 0;

float limit() { return float(g_limitKmh) / 3.6f; }
bool driving() { return game::driverSeat() && vehicles::drivetrainSupported(game::modelOf(game::vehicle())); }

void limitBack() {
    if (game::exists(g_limited)) vh::invoke<void>(kSetMaxSpeed, g_limited, -1.f);
    g_limited = Vehicle();
}

// A pedal, as Brake Power and Auto Drive read it; the arrow keys are the menu's while it's open.
bool pressed(int key, int arrow, BYTE util::Pad::*trigger) {
    util::Pad pad{};
    if (util::padFollow(&pad) && pad.*trigger > 64) return true;
    return !ui::textInputActive() && (ui::keyDown(key) || (!ui::isOpen() && ui::keyDown(arrow)));
}

// The brake; also as the game's own control, for one on a key Kerosene doesn't know: at high speed Cruise Control pulls as
// hard as the brakes do.
bool braking() {
    static const uint32_t kBrake = util::joaat("INPUT_VEH_BRAKE");
    return pressed('S', VK_DOWN, &util::Pad::leftTrigger) || (!ui::isOpen() && PAD::IS_CONTROL_PRESSED(0, kBrake));
}

// The handbrake, as Drivetrain & Sound reads it: Space, a pad's A, or the game's own control. A is the menu's while it's open.
bool handbrake() {
    static const uint32_t kHandbrake = util::joaat("INPUT_VEH_HANDBRAKE");
    if (ui::keyDown(VK_SPACE) && !ui::textInputActive()) return true;
    if (ui::isOpen()) return false;
    util::Pad pad{};
    return (util::padFollow(&pad) && (pad.buttons & 0x1000)) || PAD::GET_CONTROL_NORMAL(0, kHandbrake) > 0.5f;
}

void cruiseOff() {
    g_cruise = false;
    util::notify("Cruise Control off");
}

void cruise() {
    const int ms = MISC::GET_GAME_TIMER();
    const int step = g_ms < 0 ? 0 : ms - g_ms;
    g_ms = ms;
    if (!driving() || PED::IS_PED_DEAD_OR_DYING(game::me(), TRUE) || vautodrive::active() || noclip::active() || teleport::busy() ||
        braking() || handbrake())
        return cruiseOff();
    if (step <= 0 || step > 250) return;  // paused (the timer stood), or the first frame after a pause or a load
    const Vehicle v = game::vehicle();
    if (ENTITY::IS_ENTITY_IN_AIR(v) || ENTITY::IS_ENTITY_IN_WATER(v) || ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) < 0.35f) return;  // as Grip
    const Vector3 vel = vh::invoke<Vector3>(kSpeedVector, v, FALSE), fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
    const float ahead = vel.x * fwd.x + vel.y * fwd.y + vel.z * fwd.z;
    // Faster than Speed Limiter lets you isn't a new speed of yours: the car is on its way down to the limit.
    const float most = g_limiter ? limit() : 1000.f, yours = std::min(ahead, most);
    g_hold = std::min(g_hold, most);
    const bool gas = pressed('W', VK_UP, &util::Pad::rightTrigger);
    if (gas || g_hold <= 0.f || yours > g_hold + kStronger) {  // the speed is yours to set: held from when you let go
        g_hold = !gas && ahead >= kSlowest ? yours : 0.f;
        if (g_hold > 0.f) util::toast("Cruise Control: %s", speedometer::withUnit(g_hold).c_str());
        return;
    }
    if (ahead < std::max(g_hold - kStronger, g_hold * 0.5f)) return cruiseOff();
    const float pull = (kPull + kPullFast * ahead * ahead) * float(step) / 1000.f;
    const float add = std::max(-pull, std::min(pull, g_hold - ahead));
    ENTITY::SET_ENTITY_VELOCITY(v, game::vec(vel.x + fwd.x * add, vel.y + fwd.y * add, vel.z + fwd.z * add));
}
}  // namespace

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&limitBack);
    (void)s_unloadHandler;
    const int id = ui::create("Cruise & Speed Limiter", "vehicle_cruise");
    ui::get(id)
        .toggle("Cruise Control", &g_cruise, "Your car keeps the speed it has. Accelerating sets a faster one; braking, a crash "
                "or getting out switches it off. Not on boats or aircraft.", [] {
            g_hold = 0.f;
            g_ms = -1;
            if (!g_cruise || game::driverSeat()) return;
            g_cruise = false;
            util::notify("Get in the driver's seat first");
        })
        .noSave()
        .exp()
        .markNew("0.15.6")
        .toggle("Speed Limiter", &g_limiter, "The car you drive can't go faster than Speed Limit. Off, or once you get out, it has "
                "its own top speed again. Not on boats or aircraft.", [] {
            if (!g_limiter || game::nativeOk(kSetMaxSpeed)) return;
            g_limiter = false;
            util::notify("%s: not available in this game build", i18n::tr("Speed Limiter").c_str());
        })
        .exp()
        .markNew("0.15.6")
        .integer("Speed Limit", &g_limitKmh, 20, 300, 5, "%d km/h", "The most Speed Limiter lets your car do, shown in the "
                 "Speedometer's unit.")
        .val([] { return speedometer::withUnit(limit()); })
        .markNew("0.15.6");
    return id;
}

void tick(double now) {
    if (g_cruise) cruise();
    if ((!g_limiter && !g_limited.valid()) || now < g_next) return;
    g_next = now + 0.25;  // the limit again four times a second, in case the game gave the car its own
    const Vehicle v = g_limiter && driving() ? game::vehicle() : Vehicle();
    if (g_limited.valid() && g_limited != v) limitBack();
    if (!v.valid()) return;
    vh::invoke<void>(kSetMaxSpeed, v, limit());
    g_limited = v;
}

void reset() {
    g_cruise = g_limiter = false;
    limitBack();
}
}  // namespace vcruise
