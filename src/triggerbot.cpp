// Kerosene - Triggerbot (0.15.1, Weapons > Aim Assist): while you aim a gun, a shot goes off by itself as soon as the
// crosshair is on somebody. On the engine (core.h + engine.h, no hook code).
//
// The idea is Menyoo's (menyoo-dx12 4.3.1, MIT: src/hook.rs, "Real-Shot Triggerbot"). Menyoo presses the mouse button for
// you when anybody is within 2.2 degrees of the crosshair. Here the crosshair's own line has to hit them, you choose who
// is shot at, and the shot is a bullet of your gun, as Aim Assist's Bullet mode fires it: a kill counts as yours, it works
// from a vehicle too, and no key is pressed for you. It doesn't use up your ammo.
//
// Who is hostile: hostile.cpp, as for the ESP and Aim Assist.
#include "core.h"
#include "engine.h"

#include <algorithm>
#include <cmath>

namespace triggerbot {
namespace {
using engine::Handle;
using engine::Vec3;
namespace eng = engine;

enum Who { kHostile, kAttacking, kAnyone };
constexpr float kRange = 300.f, kChestUp = 0.22f;  // m; above a ped's origin, as Aim Assist's chest

bool g_on = false;
int g_who = kHostile, g_delay = 150, g_damage = 60;
double g_next = 0;

bool allowed(const Handle& p) {
    if (!p.valid() || !eng::entity::exists(p) || !eng::entity::isPed(p) || eng::ped::isKilled(p) || hostile::yours(p)) return false;
    if (g_who == kAnyone) return true;
    return g_who == kHostile ? hostile::is(p) : hostile::level(p) == hostile::Level::Attacking;
}

Vec3 chest(const Handle& p) { return eng::entity::offset(p, 0.f, 0.f, kChestUp); }

// Who the crosshair is on, and where the shot goes: the person its line hits, the first one allowed in a vehicle it hits,
// or whoever the game says you're aiming at (it holds on to somebody close to the crosshair).
Handle onCrosshair(const Handle& me, Vec3 cam, Vec3* spot) {
    const Vec3 d = eng::screen::gameplayCameraForward();
    const Vec3 end{cam.x + d.x * kRange, cam.y + d.y * kRange, cam.z + d.z * kRange};
    const Handle car = eng::world::playerVehicle();
    Handle hit;
    if (eng::world::probe(cam, end, car.valid() ? car : me, spot, &hit) == eng::world::Probe::Hit) {
        if (allowed(hit)) return hit;
        if (hit.valid() && eng::entity::exists(hit) && !eng::entity::isPed(hit))  // no vehicle: nobody in its seats
            for (int seat = -1; seat <= 3; ++seat) {
                const Handle p = eng::vehicle::pedInSeat(hit, seat);
                if (!allowed(p)) continue;
                *spot = chest(p);
                return p;
            }
    }
    const Handle aimed = eng::world::aimedPed();
    if (!allowed(aimed)) return Handle{};
    *spot = chest(aimed);
    return aimed;
}
}  // namespace

void tick(double now) {
    if (!g_on || now < g_next || ui::isOpen() || !eng::world::playerAiming()) return;
    const Handle me = eng::world::player();
    if (!eng::entity::exists(me) || eng::ped::isKilled(me)) return;
    const uint32_t weapon = eng::weapon::held(me);
    if (!eng::weapon::isGun(weapon)) return;
    const Vec3 cam = eng::screen::gameplayCameraPosition();
    Vec3 to;
    const Handle who = onCrosshair(me, cam, &to);
    if (!who.valid()) return;
    const float len = eng::dist(cam, to);
    if (!(len > 0.5f) || !std::isfinite(len)) return;
    g_next = now + double(g_delay) / 1000.0;
    // From just before the spot to just past it, as Aim Assist's bullets: it crosses the body.
    const Vec3 dir{(to.x - cam.x) / len, (to.y - cam.y) / len, (to.z - cam.z) / len};
    eng::weapon::fireBullet({to.x - dir.x * 0.60f, to.y - dir.y * 0.60f, to.z - dir.z * 0.60f},
                            {to.x + dir.x * 1.20f, to.y + dir.y * 1.20f, to.z + dir.z * 1.20f}, g_damage, weapon, me);
}

void off() { g_on = false; }

void rows(ui::Menu& m) {
    m.toggle("Triggerbot", &g_on, "While you aim a gun, a shot goes off by itself as soon as the crosshair is on somebody "
             "Shoots At allows. Not while the menu is open.")
        .exp()
        .markNew("0.15.1")
        .list("Shoots At", &g_who, {"Hostile", "Attacking You", "Anyone"},
              "Who Triggerbot shoots at. Hostile: whoever the ESP marks as hostile. Anyone: animals too. Never you, Jason and "
              "Lucia, your guards or your passengers.")
        .exp()
        .markNew("0.15.1")
        .integer("Triggerbot Delay", &g_delay, 50, 1000, 10, "%d ms", "The time between two of its shots.")
        .exp()
        .markNew("0.15.1")
        .integer("Trigger Damage", &g_damage, 10, 300, 10, "%d", "The damage of each of its shots.")
        .exp()
        .markNew("0.15.1");
}
}  // namespace triggerbot
