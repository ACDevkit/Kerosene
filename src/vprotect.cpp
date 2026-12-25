// Kerosene - more rows for Vehicle > Protection & Repair (0.15.1): Auto-Flip, Missile Jammer, Boat Never Sinks, Drop Anchor.
//
// The last three are on the vehicle you're in and stay on it while you're out of it, as Indestructible does: an anchored
// boat waits for you. Its own comes back when you get into another vehicle, switch the row off, Turn Everything Off, reset
// or unload Kerosene, and before a plugin reload.
//
// Missile Jammer: SET_VEHICLE_ALLOW_HOMING_MISSLE_LOCKON (a vehicle can be locked on to unless something says otherwise).
//
// Boat Never Sinks: SET_BOAT_SINKS_WHEN_WRECKED. A boat starts with nothing set, and when it's wrecked the game picks
// "floats", unless it has set "sinks" itself, which it does in a few cases. So "floats" is set again twice a second, and
// there's nothing to give back.
//
// Drop Anchor: SET_BOAT_ANCHOR. The game raises an anchor as soon as a player drives the boat, unless
// SET_BOAT_REMAINS_ANCHORED_WHILE_PLAYER_IS_DRIVER is set. It only goes down in water, and here once the boat is slow:
// it stops the boat at once.
//
// None of these natives does anything on a vehicle of the wrong kind: the game checks. UI fiber (vehicles::tick).
#include "kerosene.h"

namespace vprotect {
namespace {
constexpr uint64_t kLockOn = 0x957CF746EDBF17A6ull;       // SET_VEHICLE_ALLOW_HOMING_MISSLE_LOCKON (vehicle, BOOL)
constexpr uint64_t kSinks = 0x5FEE15E29D592CE8ull;        // SET_BOAT_SINKS_WHEN_WRECKED (vehicle, BOOL)
constexpr uint64_t kAnchor = 0xFA46D9A65154FBB0ull;       // SET_BOAT_ANCHOR (vehicle, BOOL)
constexpr uint64_t kAnchorStays = 0xFA65C858D7988E0Cull;  // SET_BOAT_REMAINS_ANCHORED_WHILE_PLAYER_IS_DRIVER (vehicle, BOOL, BOOL)
constexpr uint64_t kAnchorDown = 0x9189233313C710ACull;   // not named in the SDK: (vehicle) -> BOOL, its anchor is down

constexpr float kTipped = 0.35f;     // GET_ENTITY_UPRIGHT_VALUE below this: over by about 70 degrees or more, as Grip has it
constexpr float kStill = 2.f;        // m/s
constexpr float kAnchorSpeed = 3.f;  // m/s

bool g_flip = false, g_jammer = false, g_floats = false, g_anchor = false;
Vehicle g_mine;                             // the vehicle you're in, or were in last
bool g_jammed = false, g_anchored = false;  // what's on it
double g_tippedAt = 0, g_next = 0;

bool carried() { return noclip::active() || teleport::busy(); }  // Kerosene moves the vehicle itself

void jammerOff() {
    if (g_jammed && game::exists(g_mine)) vh::invoke<void>(kLockOn, g_mine, TRUE);
    g_jammed = false;
}
void anchorUp() {
    if (g_anchored && game::exists(g_mine)) {
        vh::invoke<void>(kAnchor, g_mine, FALSE);
        vh::invoke<void>(kAnchorStays, g_mine, FALSE, FALSE);
    }
    g_anchored = false;
}
void giveBack() {
    jammerOff();
    anchorUp();
}

void dropAnchor(const Vehicle& v) {
    if (vh::invoke<BOOL>(kAnchorDown, v) || !ENTITY::IS_ENTITY_IN_WATER(v) || ENTITY::GET_ENTITY_SPEED(v) > kAnchorSpeed) return;
    vh::invoke<void>(kAnchorStays, v, TRUE, TRUE);  // the last one is TRUE where the game itself makes an anchor stay
    vh::invoke<void>(kAnchor, v, TRUE);
    g_anchored = true;
}

// Flip Upright by itself, once the vehicle you drive has lain still on its roof or side for 1.5 s. Lifted a metre first: on
// a slope one end would start in the ground.
void autoFlip(const Vehicle& v, double now) {
    if (!game::driverSeat() || carried() || ENTITY::IS_ENTITY_DEAD(v) || ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) >= kTipped ||
        ENTITY::GET_ENTITY_SPEED(v) > kStill) {
        g_tippedAt = 0;
        return;
    }
    if (g_tippedAt == 0) g_tippedAt = now;
    if (now - g_tippedAt < 1.5) return;
    g_tippedAt = 0;
    const Vector3 p = game::coords(v), r = ENTITY::GET_ENTITY_ROTATION(v, 2);
    game::teleport(v, game::vec(p.x, p.y, p.z + 1.f));
    ENTITY::SET_ENTITY_ROTATION(v, game::vec(0.f, 0.f, r.z), 2, TRUE);
}

// A switch whose native a later game build may not have.
void need(bool& on, const char* row, std::initializer_list<uint64_t> natives) {
    for (uint64_t n : natives) {
        if (!on || game::nativeOk(n)) continue;
        on = false;
        util::notify("%s: not available in this game build", i18n::tr(row).c_str());
    }
}
}  // namespace

void addItems(int menu) {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    ui::get(menu)
        .toggle("Auto-Flip", &g_flip, "Puts the vehicle you drive back on its wheels when it has come to rest on its roof or side.")
        .exp()
        .markNew("0.15.1")
        .toggle("Missile Jammer", &g_jammer, "Homing missiles can't lock on to your vehicle. Off, or once you get into another, "
                "they can again.", [] { need(g_jammer, "Missile Jammer", {kLockOn}); })
        .exp()
        .markNew("0.15.1")
        .toggle("Boat Never Sinks", &g_floats, "Your boat stays afloat when it's wrecked. Off: the game decides again.",
                [] { need(g_floats, "Boat Never Sinks", {kSinks}); })
        .exp()
        .markNew("0.15.1")
        .toggle("Drop Anchor", &g_anchor, "Holds your boat where it is as soon as it's slow, also while you're out of it. Off, or "
                "once you get into another vehicle, the anchor is up again.",
                [] { need(g_anchor, "Drop Anchor", {kAnchor, kAnchorStays, kAnchorDown}); })
        .noSave()  // a boat that won't move in the next session would only puzzle you
        .exp()
        .markNew("0.15.1");
}

void tick(double now) {
    if (!g_anchor || carried()) anchorUp();  // each frame: up before the boat is moved
    if (now < g_next) return;
    g_next = now + 0.5;
    if (!g_jammer) jammerOff();
    const Vehicle v = game::vehicle();
    if (v.valid() && v != g_mine) {
        giveBack();
        g_mine = v;
        g_tippedAt = 0;
    }
    if (!game::exists(g_mine)) {
        g_jammed = g_anchored = false;
        return;
    }
    if (g_jammer) vh::invoke<void>(kLockOn, g_mine, FALSE), g_jammed = true;
    if (g_floats) vh::invoke<void>(kSinks, g_mine, FALSE);
    if (g_anchor && !carried()) dropAnchor(g_mine);
    if (g_flip && v.valid()) autoFlip(v, now);
}

void reset() {
    g_flip = g_jammer = g_floats = g_anchor = false;
    giveBack();
}
}  // namespace vprotect
