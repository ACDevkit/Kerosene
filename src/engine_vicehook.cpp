// Kerosene - the engine on ViceHook: the only place engine:: calls become ViceHook natives.
//
// A new hook gets its own engine_<hook>.cpp with these same functions; features don't change.
// Numbers that belong to one game build come from src/builds/, never from here.
#include "kerosene.h"
#include "builds/builds.h"

#include <algorithm>
#include <cstring>

// A fault guard for natives no one has checked in game yet (#90's interior, climb and shape-test calls): a fault leaves
// that answer out instead of taking the game down. SEH in the game build; the simulator has no faults to catch.
#if defined(_WIN32) && defined(_MSC_VER)
#define KEROSENE_TRY __try
#define KEROSENE_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define KEROSENE_TRY if (true)
#define KEROSENE_EXCEPT else
#endif

namespace engine {
namespace {
using H = Handle;
Entity E(H h) { return toEntity(h); }
H Hd(const Entity& e) { return toHandle(e); }

const builds::BuildData& table() {
    static bool known = false;
    static const builds::BuildData& d = [] () -> const builds::BuildData& {
        const builds::BuildData& t = builds::find(getGameVersion(), &known);
        if (!known)
            util::log("engine: game build %u has no table in src/builds/; using %u (%s). Check the numbers before trusting them.",
                      getGameVersion(), t.build, t.name);
        return t;
    }();
    return d;
}
}  // namespace

// ---- build -----------------------------------------------------------------------------------
namespace build {
uint32_t id() { return getGameVersion(); }
const char* name() { return table().name; }
bool known() { return table().build == getGameVersion(); }
}  // namespace build

// ---- world -----------------------------------------------------------------------------------
namespace world {
H player() { return Hd(game::me()); }
H playerVehicle() { return Hd(game::vehicle()); }
int wantedLevel() {
    const uint64_t id = table().vicehook.getPlayerWantedLevel;
    if (!id || !game::nativeOk(id)) return 0;
    // 0.15.6: your ped first. 1.0.2.1's code looks up a ped (two cells) and answers 0 when there is none, and the player's
    // index is always 0 there, so asking with the index alone always said "not wanted".
    return std::max(vh::invoke<int>(id, game::me()), vh::invoke<int>(id, game::player()));
}
bool playerShooting() { return PED::IS_PED_SHOOTING(game::me()) != FALSE; }
H aimedEntity() { return Hd(game::aimedEntity()); }
H aimedPed() { return Hd(game::aimedPed(nullptr, false)); }
H recentAimedPed(double maxAge) { return Hd(game::recentAimedPed(maxAge)); }
void aimDiagnostics(int* free, int* lock, int* cone, int* how) {
    const game::AimInfo& a = game::lastAim();
    if (free) *free = a.free ? 1 : 0;
    if (lock) *lock = a.lock ? 1 : 0;
    if (cone) *cone = a.cone ? 1 : 0;
    if (how) *how = a.how;
}
std::vector<H> nearbyPeds(float radius, int max) {
    std::vector<H> out;
    for (const Ped& p : game::nearbyPeds(radius, max)) out.push_back(Hd(p));
    return out;
}
std::vector<H> nearbyVehicles(float radius, int max) {
    std::vector<H> out;
    const Vector3 c = game::coords(game::me());
    std::vector<std::pair<float, H>> byDist;
    for (const Vehicle& v : game::nearbyVehicles(radius, max)) byDist.push_back({game::dist(game::coords(v), c), Hd(v)});
    std::sort(byDist.begin(), byDist.end(), [](const std::pair<float, H>& a, const std::pair<float, H>& b) { return a.first < b.first; });
    for (const auto& d : byDist) out.push_back(d.second);
    return out;
}
std::vector<H> pedsNear(H ped, int max) {
    std::vector<H> out;
    for (const Ped& p : game::pedsNear(E(ped), max)) out.push_back(Hd(p));
    return out;
}
std::vector<H> vehiclesNear(H ped, int max) {
    std::vector<H> out;
    for (const Vehicle& v : game::vehiclesNear(E(ped), max)) out.push_back(Hd(v));
    return out;
}
bool groundZ(Vec3 at, float* z) { return game::groundZ(toVector3(at), z); }
// Interior natives: none has been confirmed in this game's SDK. Each call is existence-checked and SEH-guarded;
// a fault leaves that probe unanswered instead of taking the game down.
namespace {
constexpr uint64_t kInterior = 0xA89B909E4BE89767ull, kValidInterior = 0xA6086093FE83E4CEull,
                   kRoomKey = 0x14AD5039F891B91Full, kInteriorScene = 0xAF04EFE13F20E9E6ull;
}  // namespace
bool inside(Inside* out) {
    Inside r;
    const Entity e = toEntity(player());
    if (game::nativeOk(kInterior)) {
        KEROSENE_TRY {
            r.id = INTERIOR::GET_INTERIOR_FROM_ENTITY(e);
            r.nativeAnswered = true;
        } KEROSENE_EXCEPT {
            r.fallback = true;
        }
    } else {
        r.fallback = true;
    }
    if (r.id > 0 && game::nativeOk(kValidInterior)) {
        KEROSENE_TRY {
            r.valid = INTERIOR::IS_VALID_INTERIOR(r.id) != FALSE ? 1 : 0;
            r.nativeAnswered = true;
        } KEROSENE_EXCEPT {
            r.fallback = true;
        }
    }
    if (game::nativeOk(kRoomKey)) {
        KEROSENE_TRY {
            r.room = uint64_t(INTERIOR::GET_ROOM_KEY_FROM_ENTITY(e));
            r.nativeAnswered = true;
        } KEROSENE_EXCEPT {
            r.fallback = true;
        }
    } else {
        r.fallback = true;
    }
    if (game::nativeOk(kInteriorScene)) {
        KEROSENE_TRY {
            r.scene = INTERIOR::IS_INTERIOR_SCENE(e) != FALSE ? 1 : 0;
            r.nativeAnswered = true;
        } KEROSENE_EXCEPT {
            r.fallback = true;
        }
    } else {
        r.fallback = true;
    }

    const Vector3 p = game::coords(e);
    float gz = 0.f;
    if (groundZ(toVec3(p), &gz)) {
        r.roofKnown = true;
        r.roofZ = gz;
        r.roof = gz > p.z + 2.5f;
    }

    if (!r.fallback) {
        const int yes = (r.id > 0 && r.valid ? 1 : 0) + (r.room != 0 ? 1 : 0) + (r.scene != 0 ? 1 : 0);
        r.positive = yes >= 2;
    } else {
        r.positive = r.roof;
    }
    if (out) *out = r;
    return r.positive;
}
namespace {
constexpr uint64_t kShapeStart = 0x5CE1AA79C886F927ull, kShapeResult = 0xAEF704E212175383ull;
bool g_losFaulted = false;     // any fault in losProbe turns climb probes off for the rest of the session
double g_losProbeAt = -1.0e9;  // last probe, shared by every caller: at most one per 250 ms
}  // namespace
bool losProbe(Vec3 from, Vec3 to, ShapeResult* out, H ignore) {
    ShapeResult r;
    if (g_losFaulted || !game::nativeOk(kShapeStart)) return false;
    // Global throttle: guards probe from one queue, so a whole squad cannot fire shape tests together.
    const double now = util::now();
    if (now - g_losProbeAt < 0.25) return false;
    g_losProbeAt = now;
    const H ign = ignore.valid() ? ignore : player();
    int h = -1;
    KEROSENE_TRY {
        h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(toVector3(from), toVector3(to), -1, E(ign), 7);
    } KEROSENE_EXCEPT {
        g_losFaulted = true;
        util::log("bg path: los probe faulted (start); climb probes off for this session, straight go-to only");
        return false;
    }
    // A failed start has no handle to query: never call GET_SHAPE_TEST_RESULT with it.
    if (h <= 0 || !game::nativeOk(kShapeResult)) return false;
    // The result native writes four 16-byte cells. They must be 16-byte aligned: handing it ShapeResult's arrays
    // directly was 8-byte aligned and faulted in the field.
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, entity[2] = {};
    KEROSENE_TRY {
        r.status = int(SHAPETEST::GET_SHAPE_TEST_RESULT(h, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end),
                                                       reinterpret_cast<Any>(normal), reinterpret_cast<Any>(entity), FALSE));
        r.answered = true;
    } KEROSENE_EXCEPT {
        g_losFaulted = true;
        util::log("bg path: los probe faulted (result); climb probes off for this session, straight go-to only");
        return false;
    }
    std::memcpy(r.hitRaw, hit, sizeof(hit));
    std::memcpy(r.endRaw, end, sizeof(end));
    std::memcpy(r.normalRaw, normal, sizeof(normal));
    std::memcpy(r.entityRaw, entity, sizeof(entity));
    r.hit = r.status == 2 && (r.hitRaw[0] & 0xFF) != 0;
    if (r.hit) {
        std::memcpy(&r.point, r.endRaw, sizeof(Vec3));
        r.distance = dist(from, r.point);
    }
    if (out) *out = r;
    return r.answered;
}
bool waypoint(Vec3* out) {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return false;  // the pair Teleport to Waypoint uses (tested in game)
    *out = toVec3(MAP::_GET_WAYPOINT_COORDS());
    return true;
}

// Only slot zero belongs to the player's map pin. Reacquire it on each read: the game can replace
// the route as well as trim points from its start. Never follow the fallback table on an unknown build.
std::vector<Vec3> waypointRoute(Vec3 pin) {
    const auto& gps = table().gps;
    if (!build::known() || !gps.manager) return {};
    const uintptr_t image = reinterpret_cast<uintptr_t>(getGameBase());
    if (!image) return {};
    auto read = [](uintptr_t base, uintptr_t offset, void* out, size_t bytes) {
        if (base < 0x10000 || base > UINTPTR_MAX - offset) return false;
        size_t got = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(base + offset), out, bytes, &got) && got == bytes;
    };
    auto snapshot = [&](std::vector<Vector3>& points) {
        uintptr_t manager, slot;
        int count;
        uint8_t state[2], calculating, dirty;
        Vector3 dest;
        if (!read(image, gps.manager, &manager, sizeof manager) || !read(manager, gps.slots, &slot, sizeof slot) ||
            !read(slot, gps.state, state, sizeof state) || !state[0] || !state[1] ||
            !read(slot, gps.calculating, &calculating, 1) || calculating || !read(slot, gps.dirty, &dirty, 1) || dirty ||
            !read(slot, gps.destination, &dest, sizeof dest) || !(dist2d(toVec3(dest), pin) < 25.f) ||
            !read(slot, gps.count, &count, sizeof count) || count < 2 || count > gps.maxPoints) return false;
        points.resize(count);
        return read(slot, gps.points, points.data(), points.size() * sizeof(Vector3));
    };
    // Even a reroute with the same point count can change a turn in the middle.
    std::vector<Vector3> a, b;
    if (!snapshot(a) || !snapshot(b) || a.size() != b.size() || std::memcmp(a.data(), b.data(), a.size() * sizeof(Vector3))) return {};
    std::vector<Vec3> route;
    route.reserve(a.size());
    for (const auto& p : a) {
        if (!(std::abs(p.x) < 64000.f && std::abs(p.y) < 64000.f && std::abs(p.z) < 64000.f)) return {};
        route.push_back(toVec3(p));
    }
    // The way it's stored isn't relied on: the end by the waypoint is the end, and you're by the other one.
    const Vec3 at = toVec3(game::coords(game::me()));
    if (dist2d(route.back(), pin) > 60.f && dist2d(route.front(), pin) < dist2d(route.back(), pin) && dist2d(route.back(), at) < dist2d(route.front(), at))
        std::reverse(route.begin(), route.end());
    return route;
}
void clock(int* h, int* m) {
    *h = CLOCK::GET_CLOCK_HOURS();
    *m = CLOCK::GET_CLOCK_MINUTES();
}
bool playerAiming() { return PLAYER::IS_PLAYER_FREE_AIMING(game::player()) != FALSE; }
float lookInput() {
    if (!game::nativeOk(0xACD84A9C13C36472ull)) return 0.f;
    float most = 0.f;
    for (const char* c : {"INPUT_LOOK_LR", "INPUT_LOOK_UD"})
        most = std::max(most, std::fabs(PAD::GET_CONTROL_NORMAL(0, util::joaat(c))));
    return std::min(most, 1.f);
}
H storyCharacter() { return Hd(game::basePed()); }
H lead(bool jason) {
    if (!game::nativeOk(0xCFF4391AEED220A9ull) || !game::nativeOk(0x9351E011CE38F58Eull)) return {};
    const Entity who = PERSCHAR::VI_GET_PERSISTENT_CHARACTER(util::joaat(jason ? "player_jason" : "player_lucia"));
    return who.valid() ? Hd(PERSCHAR::_GET_PERSCHAR_PED_INDEX(who)) : H{};
}
Probe probe(Vec3 from, Vec3 to, H ignore, Vec3* hitAt, H* hitEntity) {
    // The pair weapons.cpp's gun modes use (tested in game): everything (-1), the ignored entity, options 7.
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(toVector3(from), toVector3(to), -1, E(ignore), 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);  // GET_SHAPE_TEST_RESULT
    if (st != 2) return Probe::Unknown;
    if (!(hit[0] & 0xFF)) return Probe::Clear;
    Vector3 at;
    std::memcpy(&at, end, sizeof(at));
    if (hitAt) *hitAt = toVec3(at);
    if (hitEntity) *hitEntity = H{ent[0], ent[1]};
    return Probe::Hit;
}
}  // namespace world

// ---- screen ----------------------------------------------------------------------------------
namespace screen {
bool project(Vec3 w, float* x, float* y) { return game::worldToScreen(toVector3(w), x, y); }
Vec3 cameraPosition() { return toVec3(CAM::GET_FINAL_RENDERED_CAM_COORD()); }
Vec3 gameplayCameraPosition() { return toVec3(CAM::GET_GAMEPLAY_CAM_COORD()); }
Vec3 gameplayCameraForward() { return toVec3(game::rotToDir(CAM::GET_GAMEPLAY_CAM_ROT(2))); }  // as weapons.cpp's aimHit
float cameraYaw() {
    const Vector3 r = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    return game::rotIsDegrees() ? r.z * 0.01745329252f : r.z;  // the units game.cpp learns in game
}
bool turnGameplayCamera(Vec3 f, float speed) {
    // The native list has no name for it. Read in game 1.0.2.1: it leaves a world heading and pitch (radians) for the
    // gameplay camera, which turns towards them the short way round, `speed` x the frame's time, and then forgets them.
    // Without the last argument they're made relative to you first, and the speed doesn't count.
    constexpr uint64_t kTurn = 0xE18B647351886512ull;
    if (!game::nativeOk(kTurn)) return false;
    vh::invoke<void>(kTurn, std::atan2(-f.x, f.y), std::asin(std::clamp(f.z, -1.f, 1.f)), speed, BOOL(TRUE));
    return true;
}
}  // namespace screen

// ---- entity ----------------------------------------------------------------------------------
namespace entity {
bool exists(H e) { return game::exists(E(e)); }
bool isPed(H e) { return game::isPed(E(e)); }
bool isDead(H e) { return ENTITY::IS_ENTITY_DEAD(E(e)) != FALSE; }
Vec3 position(H e) { return toVec3(game::coords(E(e))); }
float heading(H e) { return game::heading(E(e)); }
void setHeading(H e, float h) { ENTITY::SET_ENTITY_HEADING(E(e), h); }
Vec3 offset(H e, float r, float f, float u) { return toVec3(game::offset(E(e), r, f, u)); }
float speed(H e) { return ENTITY::GET_ENTITY_SPEED(E(e)); }
Vec3 velocity(H e) {
    constexpr uint64_t kVelocity = 0x95BE623A0D24F67Eull;  // GET_ENTITY_SPEED_VECTOR; the list has its entity as a Vector3
    return game::nativeOk(kVelocity) ? toVec3(vh::invoke<Vector3>(kVelocity, E(e), BOOL(FALSE))) : Vec3{};
}
bool inAir(H e) { return ENTITY::IS_ENTITY_IN_AIR(E(e)) != FALSE; }
bool bone(H e, const char* name, Vec3* at) {
    if (!game::nativeOk(0x3893EDB145357016ull) || !game::nativeOk(0xCB97E35A7D305AF1ull)) return false;
    const int i = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(E(e), int(util::joaat(name)));
    if (i < 0) return false;
    const Vec3 p = toVec3(ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(E(e), i));
    if (p.x == 0.f && p.y == 0.f && p.z == 0.f) return false;  // no skeleton loaded
    *at = p;
    return true;
}
int health(H e) { return ENTITY::GET_ENTITY_HEALTH(E(e)); }
int maxHealth(H e) { return ENTITY::GET_ENTITY_MAX_HEALTH(E(e), FALSE); }
void setHealth(H e, int v) {
    ENTITY::SET_ENTITY_MAX_HEALTH(E(e), v);
    ENTITY::SET_ENTITY_HEALTH(E(e), v, Entity{}, FALSE, FALSE);
}
bool setCanClimb(H e, bool on) {
    if (!game::nativeOk(0xF706C3B3DB512D59ull)) return false;
    KEROSENE_TRY {
        ENTITY::SET_CAN_CLIMB_ON_ENTITY(E(e), on ? TRUE : FALSE);
        return true;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool setCanAutoVault(H e, bool on) {
    if (!game::nativeOk(0x057706287F9B98BBull)) return false;
    KEROSENE_TRY {
        ENTITY::SET_CAN_AUTO_VAULT_ON_ENTITY(E(e), on ? TRUE : FALSE);
        return true;
    } KEROSENE_EXCEPT {
        return false;
    }
}
void setHealthBy(H e, int v, H source) { ENTITY::SET_ENTITY_HEALTH(E(e), v, E(source), FALSE, FALSE); }
void push(H e, Vec3 f) {
    ENTITY::APPLY_FORCE_TO_ENTITY(E(e), 1, toVector3(f), game::vec(0, 0, 0), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
}
void setInvincible(H e, bool on) {
    ENTITY::SET_ENTITY_INVINCIBLE(E(e), on ? TRUE : FALSE);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(E(e), on ? FALSE : TRUE);
}
void keep(H e) { ENTITY::SET_ENTITY_AS_MISSION_ENTITY(E(e), TRUE, TRUE); }
void teleport(H e, Vec3 at) { game::teleport(E(e), toVector3(at)); }
bool remove(H& e) {
    Entity x = E(e);
    const bool gone = game::deleteEntity(x);
    e = Hd(x);
    return gone;
}
uint64_t model(H e) { return game::modelOf(E(e)); }
bool damagedByAnyPed(H e) {
    return game::nativeOk(0xD2AD278166CB163Bull) && ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED(E(e)) != FALSE;
}
bool damagedBy(H v, H a) { return ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(E(v), E(a), TRUE, FALSE) != FALSE; }
bool hurtBy(H v, H a) {  // without the attacker's vehicle (the third argument, as in GTA V)
    return game::nativeOk(0xEEBC537984918413ull) && ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(E(v), E(a), FALSE, FALSE) != FALSE;
}
bool attachedTo(H e, H to) {
    return game::nativeOk(0x6B68FAC1EAB5C3ADull) && ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(E(e), E(to)) != FALSE;
}
// The population types game::streetEntity reads: 1 to 5 the streets, 7 a mission's cast, 8 the scenes the game sets up.
bool missionCast(H e) { return game::nativeOk(0x492847A4521D779Dull) && ENTITY::GET_ENTITY_POPULATION_TYPE(E(e)) == 7; }
void clearDamage(H e) { ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(E(e)); }
void shieldFrom(H e, uint32_t side) { ENTITY::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(E(e), FALSE, side); }
}  // namespace entity

// ---- ped -------------------------------------------------------------------------------------
namespace ped {
bool isPlayer(H p) { return PED::IS_PED_A_PLAYER(E(p)) != FALSE; }
bool isHuman(H p) { return !game::nativeOk(0x566D8862467FF9E2ull) || PED::IS_PED_HUMAN(E(p)) != FALSE; }
bool isRagdoll(H p) { return PED::IS_PED_RAGDOLL(E(p)) != FALSE; }
bool isFalling(H p) { return PED::IS_PED_FALLING(E(p)) != FALSE; }
bool isClimbing(H p) {
    if (!game::nativeOk(0xB74019DCAC1734B0ull)) return false;
    KEROSENE_TRY {
        return PED::IS_PED_CLIMBING(E(p)) != FALSE;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool isVaulting(H p) {
    if (!game::nativeOk(0x0A8CF4A1EE838F2Eull)) return false;
    KEROSENE_TRY {
        return PED::IS_PED_VAULTING(E(p)) != FALSE;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool inWater(H p) {
    if (!game::nativeOk(0x53BB98DC221A3EDAull)) return false;
    KEROSENE_TRY {
        return ENTITY::IS_ENTITY_IN_WATER(E(p)) != FALSE;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool isSwimming(H p) {
    if (!game::nativeOk(0xED6A4B3D621CD89Cull)) return false;
    KEROSENE_TRY {
        return PED::IS_PED_SWIMMING(E(p)) != FALSE;
    } KEROSENE_EXCEPT {
        return false;
    }
}
float heightAboveGround(H p) {
    if (!game::nativeOk(0x5F709C16F2C4A451ull)) return -1.f;
    KEROSENE_TRY {
        return ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(E(p), FALSE);
    } KEROSENE_EXCEPT {
        return -1.f;
    }
}
bool isShooting(H p) { return PED::IS_PED_SHOOTING(E(p)) != FALSE; }
bool shotRecently(H p, float s) { return game::nativeOk(0x94781DCF48244D67ull) && PED::_HAS_PED_SHOT_RECENTLY(E(p), s) != FALSE; }
bool isFleeing(H p) { return game::nativeOk(0xC7E07B7D44331FF4ull) && PED::IS_PED_FLEEING(E(p)) != FALSE; }
bool inCombatWith(H p, H t) { return game::nativeOk(0x9959D871B7A60E03ull) && PED::IS_PED_IN_COMBAT(E(p), E(t)) != FALSE; }
// Task 0 is hands up, as in GTA V: UPDATE_TASK_HANDS_UP_DURATION looks for that number in this build's code. Each of the
// three answers no for a ped that's gone.
bool gaveUp(H p) {
    return (game::nativeOk(0x3855BEAA4F89FCCEull) && TASK::GET_IS_TASK_ACTIVE(E(p), 0) != FALSE) ||
           (game::nativeOk(0x436EF97A8B1AA64Cull) && TASK::IS_PED_CUFFED(E(p)) != FALSE) ||
           (game::nativeOk(0x153112DE9E89808Cull) && PED::WAS_PED_KNOCKED_OUT(E(p)) != FALSE);
}
// Never IS_PED_DEAD_OR_DYING / IS_PED_FATALLY_INJURED / IS_PED_IN_WRITHE here: called on every nearby ped
// each tick they hung the game. Health and ragdoll answer the same question safely.
bool isDown(H p) {
    if (!entity::exists(p) || entity::isDead(p)) return true;
    const builds::BuildData& t = table();
    const int hp = entity::health(p);
    if (hp <= t.downHealth) return true;
    return hp <= t.downRagdollHealth && isRagdoll(p);
}
H vehicleUsing(H p) { return Hd(PED::GET_VEHICLE_PED_IS_USING(E(p), FALSE)); }
// Killed peds are often left at 6-10 health and not flagged dead (see isDown); no ragdoll rule here, so a ped
// knocked over but alive isn't counted.
bool isKilled(H p) {
    const int down = table().downHealth;
    // Health only for peds that have plenty to lose: a small animal's full health can be under the line.
    if (entity::health(p) <= down && entity::maxHealth(p) > down * 3) return true;
    return entity::isDead(p);
}
bool inAnyVehicle(H p) { return PED::IS_PED_IN_ANY_VEHICLE(E(p), FALSE, FALSE, FALSE) != FALSE; }

void ignoreEvents(H p) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(E(p), TRUE);
    PED::SET_PED_KEEP_TASK(E(p), TRUE);
}
void setAim(H p, int accuracy, int shootRate) {
    PED::SET_PED_ACCURACY(E(p), accuracy);
    PED::SET_PED_SHOOT_RATE(E(p), shootRate);
}
void setRagdoll(H p, bool allowed) {
    PED::SET_PED_CAN_RAGDOLL(E(p), allowed ? TRUE : FALSE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(E(p), allowed ? TRUE : FALSE);
}
void resistKnockdown(H p) {
    PED::SET_RAGDOLL_BLOCKING_FLAGS(E(p), 1 | 16);  // bullet impacts, bumps
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(E(p), 1);
}
void giveWeaponSet(H p, int index) { game::giveWeaponSet(E(p), index); }
const char* const* weaponSetNames() { return game::kWeaponSetNames; }
int weaponSetCount() { return game::kWeaponSetCount; }

void clearTasks(H p, bool immediately) {
    if (immediately) TASK::CLEAR_PED_TASKS_IMMEDIATELY(E(p), FALSE, FALSE);
    else TASK::CLEAR_PED_TASKS(E(p), FALSE, FALSE);
}
void fight(H p, H target) { TASK::TASK_COMBAT_PED(E(p), E(target), 0, 0, 0, 0); }
void follow(H p, H leader, Vec3 off, float pace) {
    TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(E(p), E(leader), toVector3(off), pace, -1, 0.75f, TRUE, FALSE, FALSE, FALSE, FALSE);
}
void standStill(H p) { TASK::TASK_STAND_STILL(E(p), -1); }
namespace {
constexpr uint64_t kGoToCoord = 0x8705C177A43BB734ull, kFaceCoord = 0xF53C7A8EE2256CF5ull;
}  // namespace
bool goToCoord(H p, Vec3 at, float speed, H veh, bool stopRange, uint32_t hash, float stopDistance) {
    if (!game::nativeOk(kGoToCoord)) return false;
    KEROSENE_TRY {
        TASK::TASK_GO_TO_COORD_ANY_MEANS(E(p), toVector3(at), speed, E(veh), stopRange ? TRUE : FALSE,
                                         static_cast<Hash>(hash), stopDistance);
        return true;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool faceCoord(H p, Vec3 at, int ms) {
    if (!game::nativeOk(kFaceCoord)) return false;
    KEROSENE_TRY {
        TASK::TASK_TURN_PED_TO_FACE_COORD(E(p), toVector3(at), ms);
        return true;
    } KEROSENE_EXCEPT {
        return false;
    }
}
bool taskClimb(H p, bool force) {
    if (!game::nativeOk(0xBCAEED0E7626033Dull)) return false;
    KEROSENE_TRY {
        TASK::TASK_CLIMB(E(p), force ? TRUE : FALSE);
        return true;
    } KEROSENE_EXCEPT {
        return false;
    }
}
void leaveVehicle(H p) { TASK::TASK_LEAVE_ANY_VEHICLE(E(p), 0, 0); }
bool putInVehicle(H p, H v, int seat) {
    PED::SET_PED_INTO_VEHICLE(E(p), E(v), seat);
    return VEHICLE::GET_PED_IN_VEHICLE_SEAT(E(v), seat) == E(p);
}
void registerTarget(H p, H t) { PED::REGISTER_TARGET(E(p), E(t), TRUE); }
H currentTarget(H p) { return Hd(PED::GET_CURRENT_TARGET_FOR_PED(E(p))); }
void forgetTarget(H p, H t) { PED::_REMOVE_TARGET(E(p), E(t)); }  // guide name; RDR2's _REMOVE_TARGET(ped, targetPed)
bool facing(H p, H o, float deg) { return PED::IS_PED_FACING_PED(E(p), E(o), deg) != FALSE; }
void clearDefensiveArea(H p) { PED::REMOVE_PED_DEFENSIVE_AREA(E(p), FALSE); }

uint32_t side(H p) { return game::nativeOk(0x9D26A0FB82422FB7ull) ? PED::GET_PED_RELATIONSHIP_GROUP_HASH(E(p)) : 0; }
void setSide(H p, uint32_t s) { PED::SET_PED_RELATIONSHIP_GROUP_HASH(E(p), s); }
void setHomeSide(H p, uint32_t s) { PED::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(E(p), s); }
// The ped's law flags (RDR2's CLawBehavior: IsLaw, IsCop, CanReportSpottedPlayers, IsGuard, IsPolice, ... as bits),
// all cleared. Police and security models carry them from their model: with them the game's law system runs the
// ped (it answers crimes, arrests, goes after a wanted player) over our tasks.
void stripLaw(H p) { LAW::_SET_PED_LAW_BEHAVIOUR(E(p), 0); }
uint32_t homeSide(H p) { return game::nativeOk(0xE84E1C71BD022F0Full) ? PED::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(E(p)) : 0; }
bool canSee(H p, H t) { return PED::CAN_PED_IN_COMBAT_SEE_TARGET(E(p), E(t)) != FALSE; }
int relationTo(H p, H o) { return game::nativeOk(0xF1508EDE145A52C5ull) ? int(PED::GET_RELATIONSHIP_BETWEEN_PEDS(E(p), E(o))) : -1; }
H groupOf(H leader) { return game::nativeOk(0x4B18598A0E9D1ECCull) ? Hd(PED::GET_PED_GROUP_INDEX(E(leader))) : H{}; }
bool inGroup(H p, H g) { return game::nativeOk(0xCB98EE6E644FE1C7ull) && PED::IS_PED_GROUP_MEMBER(E(p), E(g), FALSE) != FALSE; }
void joinGroup(H p, H g) { PED::SET_PED_AS_GROUP_MEMBER(E(p), E(g)); }
void leaveGroup(H p) { PED::REMOVE_PED_FROM_GROUP(E(p)); }
void setGroupTeleport(H p, H g, bool allowed) { PED::SET_PED_CAN_TELEPORT_TO_GROUP_LEADER(E(p), E(g), allowed ? TRUE : FALSE); }
}  // namespace ped

// ---- vehicle ---------------------------------------------------------------------------------
// ---- weapon ----------------------------------------------------------------------------------
namespace weapon {
uint32_t held(H p) {
    alignas(16) uint64_t out[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, E(p), out, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    return uint32_t(out[0]);
}
bool isGun(uint32_t w) {
    if (!w || w == 0x5595784Fu) return false;  // nothing, or unarmed
    static std::vector<std::pair<uint32_t, bool>> known;  // a weapon's group never changes: asked once per weapon
    for (const auto& k : known)
        if (k.first == w) return k.second;
    const uint32_t g = WEAPON::GET_WEAPONTYPE_GROUP(w);
    bool gun = true;
    for (const char* no : {"GROUP_UNARMED", "GROUP_MELEE", "GROUP_THROWN", "GROUP_PETROLCAN", "GROUP_FIREEXTINGUISHER", "GROUP_PARACHUTE"})
        if (g == util::joaat(no)) gun = false;
    if (known.size() < 256) known.push_back({w, gun});
    return gun;
}
bool isMelee(uint32_t w) {
    if (!w || w == 0x5595784Fu) return false;
    static std::vector<std::pair<uint32_t, bool>> known;
    for (const auto& k : known)
        if (k.first == w) return k.second;
    const bool melee = WEAPON::GET_WEAPONTYPE_GROUP(w) == util::joaat("GROUP_MELEE");
    if (known.size() < 256) known.push_back({w, melee});
    return melee;
}
bool isLongGun(uint32_t w) { return weapons::longGun(w); }
bool carries(H p, uint32_t w) { return w && WEAPON::IS_PED_CARRYING_WEAPON(E(p), w) != FALSE; }
std::vector<uint32_t> carried(H p) { return weapons::carriedList(E(p)); }
bool equip(H p, uint32_t w) { return weapons::equip(E(p), w); }
bool give(H p, uint32_t w) { return weapons::giveTo(E(p), w); }
bool clearGuns(H p) { return weapons::clearGuns(E(p)); }
void fireBullet(Vec3 from, Vec3 to, int damage, uint32_t w, H owner) {
    // As selebate's #29 tested it in game: a perfectly accurate, audible bullet of that weapon.
    MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(toVector3(from), toVector3(to), damage, TRUE, w, E(owner), TRUE, 300.f, FALSE);
}
}  // namespace weapon

namespace vehicle {
bool seatFree(H v, int seat) { return VEHICLE::IS_VEHICLE_SEAT_FREE(E(v), seat) != FALSE; }
H pedInSeat(H v, int seat) { return game::nativeOk(0x8F49AC9944BF22DDull) ? Hd(VEHICLE::GET_PED_IN_VEHICLE_SEAT(E(v), seat)) : H{}; }
}  // namespace vehicle

// ---- map blips -------------------------------------------------------------------------------
// GTA VI's blip natives are RDR2-style (a style hash first). Arguments as the game's own scripts pass them,
// from openrage's NativeDB for 1.0.2.1 (research/map/BLIPS.md); tested with the lab's blip commands.
namespace blips {
namespace {
constexpr uint64_t kAddForCoords = 0x09692FFDAAB262ACull, kSetAttached = 0x62918CED7CBC0752ull,
                   kSetSprite = 0xF812ADA38B08B2CDull, kRemove = 0xB8555AB50D3C3625ull, kExists = 0xBF7F4C4E327D05E8ull;
constexpr uint32_t kAttachHash = 0x48C76438u;  // the hash the game's scripts pass to _BLIP_SET_ATTACHED_ENTITY
}  // namespace
bool available() {
    for (uint64_t id : {kAddForCoords, kSetAttached, kSetSprite, kRemove, kExists})
        if (!game::nativeOk(id)) return false;
    return true;
}
int addAt(Vec3 at, uint32_t style) { return MAP::BLIP_ADD_FOR_COORDS(style, toVector3(at)); }
bool attach(int& blip, H e) {
    if (!blip || !entity::exists(e)) return false;
    const int got = _UNNAMED::_0x62918CED7CBC0752(blip, E(e), int(kAttachHash), 0, TRUE);
    if (got != 0 && got != -1) blip = got;
    return HUD::DOES_BLIP_EXIST(blip) != FALSE;
}
void setIcon(int blip, uint32_t icon) {
    if (blip && icon) HUD::SET_BLIP_SPRITE(blip, icon, FALSE);
}
bool setScale(int blip, float scale) { return blip && HUD::SET_BLIP_SCALE(blip, scale) != FALSE; }
bool addModifier(int blip, uint32_t modifier) { return blip && modifier && MAP::BLIP_ADD_MODIFIER(blip, modifier) != FALSE; }
// SET_BLIP_PRIORITY (0x028F05B3DB4CB0FA, 169 script calls): the handler only queues {blip, priority} for the map.
void setPriority(int blip, int priority) {
    if (blip) TASK::_0x028F05B3DB4CB0FA(blip, priority);
}
bool moveTo(int blip, Vec3 at) { return blip && HUD::SET_BLIP_COORDS(blip, toVector3(at)) != FALSE; }
bool exists(int blip) { return blip && HUD::DOES_BLIP_EXIST(blip) != FALSE; }
Vec3 position(int blip) { return blip ? toVec3(HUD::GET_BLIP_COORDS(blip)) : Vec3{}; }
void remove(int& blip) {
    if (!blip) return;
    // By pointer, as GTA V and RDR2 take it (a bare id read as an address would crash); a 16-byte cell.
    alignas(16) uint64_t cell[2] = {uint64_t(uint32_t(blip)), 0};
    HUD::REMOVE_BLIP(Any(reinterpret_cast<uintptr_t>(cell)));
    blip = 0;
}
}  // namespace blips

// ---- assets ----------------------------------------------------------------------------------
namespace assets {
bool loadModel(uint64_t key, int timeoutMs) { return game::loadModel(key, timeoutMs); }
void releaseModel(uint64_t key) { game::releaseModel(key); }
bool createPed(uint64_t key, Vec3 at, float heading, H* out) {
    Ped p;
    const bool ok = game::createPed(key, toVector3(at), heading, &p);
    *out = Hd(p);
    return ok;
}
}  // namespace assets

// ---- combat ----------------------------------------------------------------------------------
namespace combat {
void apply(H h, const Style& s) {
    const builds::BuildData& t = table();
    const Entity p = E(h);
    if (int v = t.ability[int(s.ability)]; v >= 0) PED::SET_PED_COMBAT_ABILITY(p, v);
    if (int v = t.movement[int(s.movement)]; v >= 0) PED::SET_PED_COMBAT_MOVEMENT(p, v);
    if (int v = t.range[int(s.range)]; v >= 0) PED::SET_PED_COMBAT_RANGE(p, v);
    if (int v = t.targetLoss[int(s.targetLoss)]; v >= 0) PED::SET_PED_TARGET_LOSS_RESPONSE(p, v);
    for (Flag f : s.on)
        if (int id = t.flag[int(f)]; id >= 0) PED::SET_PED_COMBAT_ATTRIBUTES(p, id, TRUE);
    for (Flag f : s.off)
        if (int id = t.flag[int(f)]; id >= 0) PED::SET_PED_COMBAT_ATTRIBUTES(p, id, FALSE);
    for (const auto& fv : s.floats)
        if (int id = t.fl[int(fv.first)]; id >= 0) PED::SET_COMBAT_FLOAT(p, id, fv.second);
}
int flag(H p, Flag f) {
    const int id = table().flag[int(f)];
    if (id < 0) return -1;
    return PED::_GET_PED_COMBAT_ATTRIBUTE(E(p), id) ? 1 : 0;
}
float value(H p, Float f) {
    const int id = table().fl[int(f)];
    if (id < 0) return NAN;
    return PED::GET_COMBAT_FLOAT(E(p), id);
}
int movement(H p) { return PED::GET_PED_COMBAT_MOVEMENT(E(p)); }
}  // namespace combat

}  // namespace engine
