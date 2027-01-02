// Kerosene - Moves (0.15.1), on Player > Movement: Fast Swim, Action Mode Walk, Force Ragdoll, Unstick Me.
//
// The first three are ideas from menyoo-dx12 (MIT); the code is Kerosene's own and uses natives only. Two more of its
// ideas, Stop Animation (Instant) and Use Nearest Scenario, are in animations.cpp. UI fiber.
#include "kerosene.h"

namespace moves {
namespace {
bool g_fastSwim = false, g_actionMode = false;

// ---- Fast Swim ----
// While you swim with sprint and a direction held, your speed is raised to Swim Speed every frame, the way you're going
// already. Under water the camera takes you up or down, at half of it at most; on the surface the game's own up and down
// stays. What's faster already is left alone. There's nothing to give back: let go and it's the game's speed again.
constexpr float kSwimStart = 7.f;  // m/s
float g_swimSpeed = kSwimStart;

bool swimSupported() {  // IS_PED_SWIMMING_UNDER_WATER, IS_CONTROL_PRESSED, GET_CONTROL_UNBOUND_NORMAL
    static const bool ok = game::nativeOk(0xAC66D0CB3FDB7965ull) && game::nativeOk(0x6A8DA5B50C5DE432ull) &&
                           game::nativeOk(0x13ADF63AA47B2F63ull);
    return ok;
}
bool pushed(const char* stick) { return std::fabs(PAD::GET_CONTROL_UNBOUND_NORMAL(0, util::joaat(stick))) >= 0.25f; }

void swimTick() {
    const Ped me = game::me();
    if (!g_fastSwim || !swimSupported() || !game::exists(me) || !PED::IS_PED_SWIMMING(me)) return;
    if (noclip::active() || freecam::active() || spooner::active()) return;
    if (!PAD::IS_CONTROL_PRESSED(0, util::joaat("INPUT_SPRINT"))) return;
    if (!pushed("INPUT_MOVE_UD") && !pushed("INPUT_MOVE_LR")) return;
    const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, me, FALSE);  // GET_ENTITY_SPEED_VECTOR
    const float along = std::hypot(v.x, v.y);
    if (!std::isfinite(along) || along < 0.5f) return;  // not moving yet: no way to go
    float want = g_swimSpeed, up = v.z;
    if (PED::IS_PED_SWIMMING_UNDER_WATER(me)) {
        const float look = game::rotToDir(CAM::GET_GAMEPLAY_CAM_ROT(2)).z, dive = g_swimSpeed * 0.5f * look;
        want *= std::sqrt(std::max(0.f, 1.f - look * look));
        up = look > 0.f ? std::max(v.z, dive) : std::min(v.z, dive);
    }
    if (along >= want && up == v.z) return;  // faster already
    const float k = std::max(1.f, want / along);
    ENTITY::SET_ENTITY_VELOCITY(me, game::vec(v.x * k, v.y * k, up));
}

// ---- Action Mode Walk ----
// The game's own combat stance. The game ends it by itself, so it's looked at twice a second. On already (a fight): the
// game's, left alone. Switched off, someone else now or before a reload: ours is turned off and the game decides again.
Ped g_acting;  // who was put in it
double g_nextAction = 0;

bool actionSupported() {  // IS_PED_USING_ACTION_MODE, SET_PED_USING_ACTION_MODE
    static const bool ok = game::nativeOk(0x2F7A08BAFF18CB97ull) && game::nativeOk(0x1F04AC9828A5330Aull);
    return ok;
}
void actionBack() {
    if (g_acting.valid() && game::exists(g_acting)) PED::SET_PED_USING_ACTION_MODE(g_acting, FALSE, -1);
    g_acting = Ped{};
    g_nextAction = 0;
}
void actionTick(double now) {
    const Ped me = game::me();
    if (g_acting.valid() && g_acting != me) actionBack();
    if (!g_actionMode || now < g_nextAction || !actionSupported()) return;
    g_nextAction = now + 0.5;
    if (!game::exists(me) || ENTITY::IS_ENTITY_DEAD(me) || PED::IS_PED_USING_ACTION_MODE(me)) return;
    PED::SET_PED_USING_ACTION_MODE(me, TRUE, -1);  // -1: until it's turned off
    g_acting = me;
}

// ---- Force Ragdoll ----
// This build has no native that starts a ragdoll. Super Punch knocks a mission's ped over with small pushes, one every
// quarter second until the game says it's down (sandbox.cpp). The same here, back and up, for 1.2 s at most.
Ped g_falling;
double g_fallAt = 0, g_pushAt = 0;

void fall() {
    const Ped me = game::me();
    if (!game::exists(me) || ENTITY::IS_ENTITY_DEAD(me)) return;
    if (player::state().noRagdoll) return util::notify("No Ragdoll is on: it keeps you on your feet");
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return util::notify("Get out of the vehicle first");
    g_falling = me;
    g_fallAt = util::now();
    g_pushAt = 0;
}
void fallTick(double now) {
    if (!g_falling.valid()) return;
    const Ped p = g_falling;
    const bool gone = p != game::me() || !game::exists(p), late = now - g_fallAt > 1.2;
    if (gone || late || PED::IS_PED_RAGDOLL(p)) {
        if (!gone && late) util::notify("The game kept you on your feet");
        g_falling = Ped{};
        return;
    }
    if (now - g_pushAt < 0.25) return;
    g_pushAt = now;
    const Vector3 at = game::coords(p), back = game::offset(p, 0.f, -4.f, 0.f);
    ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, game::vec(back.x - at.x, back.y - at.y, 6.f), game::vec(0, 0, 0), 0, FALSE, TRUE, TRUE,
                                  FALSE, TRUE);
}

// ---- Unstick Me ----
// The teleport to a spot's ground (teleport.cpp), with your own place as the spot: from under the map up to its ground, and
// a building's roof gives way to the street beside it.
void unstick() {
    const Ped me = game::me();
    if (!game::exists(me)) return;
    teleport::Request r;
    r.to = game::coords(me);
    r.street = true;
    r.label = i18n::tr("the ground here");
    teleport::go(r);
}

void mark(ui::Menu& m, bool supported) {
    m.markNew("0.15.1");
    if (supported) m.exp(); else m.na();
}
}  // namespace

void speedRows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&actionBack);
    (void)s_unloadHandler;
    m.toggle("Fast Swim", &g_fastSwim, "Hold sprint while you swim to go at the speed set below. Under water you go up or down "
             "the way the camera looks.");
    mark(m, swimSupported());
    m.real("Swim Speed", &g_swimSpeed, 4.f, 14.f, 0.5f, "%.1f m/s", "The speed Fast Swim takes you to, up or down at most half "
           "of it. It never slows you down.");
    mark(m, swimSupported());
    m.toggle("Action Mode Walk", &g_actionMode, "You move in the game's combat stance all the time. Off: the game decides again.",
             [] { if (!g_actionMode) actionBack(); });
    mark(m, actionSupported());
}
void bodyRows(ui::Menu& m) {
    m.action("Force Ragdoll", "Knocks you off your feet with a small push. Not while No Ragdoll is on.", [] { fall(); });
    mark(m, true);
    m.action("Unstick Me", "Stuck in a wall or under the map? Puts you on the ground there, or on the street beside the building "
             "(Undo Last Teleport takes you back).", [] { unstick(); });
    mark(m, true);
}

void tick(double now) {
    swimTick();
    actionTick(now);
    fallTick(now);
}

void reset() {
    g_fastSwim = g_actionMode = false;
    g_swimSpeed = kSwimStart;  // as Run Speed
    g_falling = Ped{};
    actionBack();
}
}  // namespace moves
