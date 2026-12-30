// Kerosene - Stop Time Except You (World > Time & Weather): everything around you stands still, you don't.
//
// The game has one speed for everybody: SET_TIME_SCALE sets one of seven factors, the smallest of them is the frame's, and
// nothing reads a speed of its own (read in 1.0.2.1: game+0x3E957B0). Making you faster in a slowed world doesn't work either,
// as the game drops a ped's move rate above 1.15. So the game runs on, and everybody else is stopped:
//   - peds on foot and vehicles are pinned (FREEZE_ENTITY_POSITION, as Freeze Traffic & Peds). A vehicle gets its speed back;
//   - a pinned ped would still walk on the spot. Its pose is held (timestop/hook.cpp), in vehicles too;
//   - who is fighting you fires blanks, and as rarely as the game lets it, and nobody new notices you;
//   - things in the air, and the clock.
// Everybody means all the game has loaded (timestop/pools.h), or who is within Stop Time Area, and it looks each frame:
// FREEZE_ENTITY_POSITION does nothing for an entity without a body of its own yet (game+0x3C32630 returns), and one far away can
// get it later. So who moves again is pinned again.
// Things in the air are looked for only within kThingReach of you, whatever the area: the game has thousands of objects.
// What can't be stopped: water, smoke and fire, sounds, and a body that is already falling. Their minds run on as well, so a
// fuse burns down and a fight goes on where it was. Ends by itself when you die or a cutscene starts. UI fiber.
#include "kerosene.h"
#include "entities.h"
#include "timestop/hook.h"
#include "timestop/pools.h"
#include "timestop_rules.h"
#include "vhx.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace stoptime {
namespace {
const float kAreas[] = {10.f, 25.f, 50.f, 75.f, 100.f, 150.f, 200.f, 300.f, 500.f, 0.f};  // 0: everyone there is
const char* const kAreaNames[] = {"10 m", "25 m", "50 m", "75 m", "100 m", "150 m", "200 m", "300 m", "500 m", "Everywhere"};
constexpr int kEverywhere = int(sizeof(kAreas) / sizeof(kAreas[0])) - 1;
static_assert(sizeof(kAreaNames) / sizeof(kAreaNames[0]) == sizeof(kAreas) / sizeof(kAreas[0]));
constexpr float kThingReach = 80.f /* the menu row says so too */, kPoseReach = 300.f;
constexpr double kScan = 0.1;      // the things, the clock, and who notices you
constexpr int kThingsAScan = 48;   // the loaded objects are many: some of them each time
constexpr int kPeopleATick = 24;   // what they do is asked again in turn: a script call takes the game microseconds
constexpr float kArm = 4.f;        // who is this near can be grabbed or pulled out of a car
constexpr float kCreep = 0.2f;     // moved this far since it was pinned: it isn't, so again
constexpr double kPushFor = 0.3;   // a speed set once is sometimes lost (sandbox.cpp's startBoost)

struct Held {
    Entity e;
    int kind = VH_WORLD_PEDS;
    bool pinned = false, quiet = false, stiff = false, known = false, listed = false;
    double pinnedAt = 0;             // when it was last pinned again
    int again = 0;                   // how often it had to be pinned again
    pools::Place at{};               // where it stands
    Vector3 speed{};
    const void* skeleton = nullptr;  // its pose is held
};
struct Push {
    Entity e;
    Vector3 speed;
    double until;
};
// What this copy of Kerosene leaves to the next one, in memory that stays (util::keptMemory): the vehicles it couldn't push long enough,
// and, when the other copy has the game already, what only that one can set right.
struct Left {
    uint32_t size, count;
    double at;    // util::now(), the same clock for every copy
    uint32_t yours;  // the clock and who notices you are still as Stop Time had them: put them as your own options say
    struct One {
        Entity e;
        Vector3 speed;
        pools::Place at;
    } all[512];
};
Left* left() {
    static Left* const n = static_cast<Left*>(util::keptMemory(L"stoptime", sizeof(Left)));
    return n;
}
bool g_want = false, g_on = false;
int g_area = kEverywhere;  // Stop Time Area
double g_next = 0;
size_t g_thing = 0, g_person = 0;
int g_again = 0;  // pinned again, all together
int g_scans = 0;
double g_scanMs = 0, g_worstMs = 0;  // what looking costs, for the log
struct KeyHash {
    size_t operator()(const pools::Handle& h) const { return size_t((h.a ^ (h.b * 0x9E3779B97F4A7C15ull)) * 0xFF51AFD7ED558CCDull >> 20); }
};
struct KeySame {
    bool operator()(const pools::Handle& x, const pools::Handle& y) const { return x.a == y.a && x.b == y.b; }
};
std::unordered_map<pools::Handle, Held, KeyHash, KeySame> g_held;
std::vector<Push> g_pushes;

// ---- a ped's skeleton ----
// The game's own two lookups, as ViceHook's bone calls use them (its src/patterns.cpp, MIT, Ethan Aldrich): an entity from its
// script reference, and that entity's skeleton. The pose function is found by code past its start: ViceHook puts its
// own hook on the start when a bone is turned. Either one can be on top: ViceHook looks for the function when it starts, before ours goes in.
constexpr const char* kEntityOf = "56 48 83 EC 20 E8 ? ? ? ? 48 85 C0 74 1E 48 89 C6 48 8B 00 BA 59 16 82 94 48 89 F1 FF 50 08 84 C0 74 09 48 89 F0";
constexpr const char* kSkeletonOf =
    "56 48 83 EC 20 48 89 CE E8 43 00 00 00 48 85 C0 74 1E 48 8B 88 70 01 00 00 48 8B 90 A0 01 00 00 E8 ? ? ? ? 48 85 C0 74 06 48 83 C4 20 "
    "5E C3 48 8B 8E F0 00 00 00";
constexpr const char* kPosePass = "8B 41 14 4C 89 44 24 68 48 89 94 24 80 00 00 00 48 89 44 24 60 48 85 C0 0F 84 ? ? ? ? 8B 81 D8 01 00 00";
constexpr size_t kPassStart = 0x49, kRowsRead = 0x20F;
// movsxd rax, [rbx+0x1D8]; mov rsi, [rbx]; lea r15, [rax+rax*2]; shl r15, 5; add r15, rsi; cmp word [r15+r12*2+0x30], -1
constexpr uint8_t kRowsCode[] = {0x48, 0x63, 0x83, 0xD8, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x33, 0x4C, 0x8D, 0x3C, 0x40, 0x49,
                                 0xC1, 0xE7, 0x05, 0x49, 0x01, 0xF7, 0x66, 0x43, 0x83, 0x7C, 0x67, 0x30, 0xFF};
using EntityOf = void*(__fastcall*)(const Entity*);
using SkeletonOf = void*(__fastcall*)(void*);
EntityOf g_entityOf = nullptr;
SkeletonOf g_skeletonOf = nullptr;
enum class Poses { Unknown, On, Off } g_poses = Poses::Unknown;

uint8_t* only(const char* pattern) {
    int found = 0;
    void* const at = vhx::calls().patternFind ? vhx::calls().patternFind(pattern, &found) : nullptr;
    return found == 1 ? static_cast<uint8_t*>(at) : nullptr;
}

bool preparePoses() {
    if (g_poses != Poses::Unknown) return g_poses == Poses::On;
    g_poses = Poses::Off;
    uint8_t* const entity = only(kEntityOf);
    uint8_t* const skeleton = only(kSkeletonOf);
    uint8_t* const pass = only(kPosePass);
    if (!entity || !skeleton || !pass || std::memcmp(pass - kPassStart + kRowsRead, kRowsCode, sizeof(kRowsCode))) {
        util::log("stop time: poses can't be held in this game build (entity %d, skeleton %d, pose %d): people keep moving on the spot",
                  int(entity != nullptr), int(skeleton != nullptr), int(pass != nullptr));
        return false;
    }
    if (!posehold::install(pass - kPassStart, util::keptMemory(L"stoptime.gate", sizeof(void*)))) {
        util::log("stop time: the pose hook didn't go in: people keep moving on the spot");
        return false;
    }
    g_entityOf = reinterpret_cast<EntityOf>(entity);
    g_skeletonOf = reinterpret_cast<SkeletonOf>(skeleton);
    g_poses = Poses::On;
    util::log("stop time: poses can be held");
    return true;
}

#if defined(_WIN32) && defined(_MSC_VER)
__declspec(noinline) const void* skeletonOf(const Entity* e) {
    __try {
        void* const entity = g_entityOf(e);
        return entity ? g_skeletonOf(entity) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
#else
const void* skeletonOf(const Entity*) { return nullptr; }
#endif

// Its skeleton is asked for again each time: another outfit or detail level can bring another one.
void holdPose(Held& h) {
    if (g_poses != Poses::On) return;
    const void* const now = skeletonOf(&h.e);
    if (now == h.skeleton) return;
    posehold::letGo(h.skeleton);
    h.skeleton = now && posehold::hold(now) ? now : nullptr;
}
void dropPose(Held& h) {
    posehold::letGo(h.skeleton);
    h.skeleton = nullptr;
}

// ---- the game's peds and vehicles ----
constexpr const char* kPedPool = "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F";
constexpr const char* kVehiclePool = "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B";
constexpr const char* kHandleOf = "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E";
const uint64_t *g_pedPool = nullptr, *g_vehiclePool = nullptr, *g_handlePool = nullptr;  // where the game keeps each pool's address
pools::HandleOf g_handleOf = nullptr;
pools::Watch g_watch[2];
enum class Pools { Unknown, On, Off } g_pools = Pools::Unknown;
int g_poolFaults[2] = {};  // in a row

template <class T = uint8_t> T* target(uint8_t* disp) {  // what a rip-relative number at the end of an instruction points at
    int32_t d = 0;
    std::memcpy(&d, disp, 4);
    return reinterpret_cast<T*>(disp + 4 + d);
}
bool is(const uint8_t* at, std::initializer_list<uint8_t> bytes) { return std::equal(bytes.begin(), bytes.end(), at); }

// The pool handles are made in, along the game's own way there: the handle function's call at +0x73, the jump at +0x6B of that, and
// the pool that function takes a slot of (it compares its free list with the end, 0xFFFFFE, and stops the game there).
const uint64_t* handlePool(uint8_t* handleOf) {
    if (!is(handleOf + 0x73, {0xE8})) return nullptr;
    uint8_t* const make = target(handleOf + 0x74);
    if (!is(make + 0x6B, {0xE9})) return nullptr;
    uint8_t* const add = target(make + 0x6C);
    if (!is(add + 0x32, {0x48, 0x8B, 0x0D}) || !is(add + 0x47, {0x3D, 0xFE, 0xFF, 0xFF, 0x00, 0x0F, 0x84})) return nullptr;
    return target<const uint64_t>(add + 0x35);
}

bool preparePools() {
    if (g_pools != Pools::Unknown) return g_pools == Pools::On;
    g_pools = Pools::Off;
    uint8_t* const peds = only(kPedPool);
    uint8_t* const vehicles = only(kVehiclePool);
    uint8_t* const handleOf = only(kHandleOf);
    if (peds && vehicles && handleOf && (g_handlePool = handlePool(handleOf)) != nullptr) {
        g_pedPool = target<const uint64_t>(peds + 12);
        g_vehiclePool = target<const uint64_t>(vehicles + 3);
        g_handleOf = reinterpret_cast<pools::HandleOf>(handleOf);
        g_watch[VH_WORLD_PEDS].kind = 3;
        g_pools = Pools::On;
        return true;
    }
    util::log("stop time: this game build's pools aren't known (peds %d, vehicles %d, handles %d %d): only who ViceHook lists is held",
              int(peds != nullptr), int(vehicles != nullptr), int(handleOf != nullptr), int(g_handlePool != nullptr));
    return false;
}

bool header(const uint64_t* where, pools::Header* h) {
    if (!*where) return false;
    std::memcpy(h, reinterpret_cast<const void*>(*where), sizeof(*h));
    return true;
}
// False: it can't be read, which isn't the same as nobody there.
bool lookIn(int kind, const pools::Place& you, std::vector<pools::One>* out, int* budget) {
    pools::Header h{}, handles{};
    if (!header(kind == VH_WORLD_PEDS ? g_pedPool : g_vehiclePool, &h) || !pools::sane(h) || !header(g_handlePool, &handles)) return false;
    *budget = std::min(64, pools::spare(handles));  // some each frame: a stop on a busy street isn't one long one
    g_watch[kind].look(h, g_handleOf, budget, you, kAreas[g_area], out);
    return true;
}
#if defined(_WIN32) && defined(_MSC_VER)
__declspec(noinline) bool guarded(int kind, const pools::Place& you, std::vector<pools::One>* out, int* budget) {
    __try {
        return lookIn(kind, you, out, budget);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#else
bool guarded(int kind, const pools::Place& you, std::vector<pools::One>* out, int* budget) { return lookIn(kind, you, out, budget); }
#endif

// All peds or vehicles there are now, where they are now. When the pools can't be read it's ViceHook's list, which has fewer.
const std::vector<pools::One>& everyone(int kind, const pools::Place& you) {
    static std::vector<pools::One> s_all[2];
    std::vector<pools::One>& all = s_all[kind];
    all.clear();
    if (g_pools == Pools::On) {
        int budget = 0;
        if (guarded(kind, you, &all, &budget)) return g_poolFaults[kind] = 0, all;
        all.clear();
        if (++g_poolFaults[kind] >= 5) {
            g_pools = Pools::Off;
            util::log("stop time: the game's pools can't be read: only who ViceHook lists is held");
        }
    }
    if (const auto* seen = entities::all(kind))
        for (const entities::Seen& s : *seen) all.push_back({{s.e.a, s.e.b}, {s.at.x, s.at.y, s.at.z}});
    return all;
}

// ---- one ped, vehicle or thing ----
Entity entityOf(const pools::Handle& h) {
    Entity e;
    e.a = h.a, e.b = h.b;
    return e;
}
Vector3 speedOf(const Entity& e) { return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE); }  // GET_ENTITY_SPEED_VECTOR, world space
float length(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

void pin(Held& h) {
    if (h.pinned || ENTITY::_IS_ENTITY_FROZEN(h.e)) return;  // the game's own, Freeze Traffic's or the Freeze Gun's stay theirs
    h.speed = h.kind == VH_WORLD_PEDS ? Vector3{} : speedOf(h.e);
    ENTITY::FREEZE_ENTITY_POSITION(h.e, TRUE);
    h.pinned = true;
}
// It moved although it's pinned: it had nothing to pin before, or the game let it go. Its first speed is the one it gets back.
void pinAgain(Held& h, float metres, double now) {
    if (now - h.pinnedAt < pinAgainAfter(metres)) return;  // by where it is now: you can be beside it at once
    h.pinnedAt = now;
    ++h.again, ++g_again;
    if (h.kind != VH_WORLD_PEDS && !(length(h.speed) > 0.3f)) h.speed = speedOf(h.e);
    ENTITY::FREEZE_ENTITY_POSITION(h.e, TRUE);
    if (h.kind != VH_WORLD_PEDS) ENTITY::SET_ENTITY_VELOCITY(h.e, Vector3{});
}
void unpin(Held& h, bool push, double now) {
    if (!h.pinned) return;
    h.pinned = false;
    // Freeze Traffic & Peds, the Freeze Gun, NPC Inspector's Freeze or Spooner Mode has it too: it stays.
    if (world::frozen(h.e) || sandbox::frozen(h.e) || npc::frozen(h.e) || spooner::frozen(h.e)) return;
    ENTITY::FREEZE_ENTITY_POSITION(h.e, FALSE);
    if (!push || !(length(h.speed) > 0.3f)) return;
    ENTITY::SET_ENTITY_DYNAMIC(h.e, TRUE);
    PHYSICS::ACTIVATE_PHYSICS(h.e);
    ENTITY::SET_ENTITY_VELOCITY(h.e, h.speed);
    g_pushes.push_back({h.e, h.speed, now + kPushFor});
}
// 100 is a ped's own shoot rate and 1 the least the game takes (0 changes nothing: game+0x3CDCEF0).
void quiet(Held& h, bool on) {
    if (h.quiet == on) return;
    h.quiet = on;
    PED::SET_PED_SHOOT_RATE(h.e, on ? 1 : 100);
    WEAPON::SET_PED_CHANCE_OF_FIRING_BLANKS(h.e, on ? 1.f : 0.f, on ? 1.f : 0.f);
}
// Somebody you hurt meanwhile stays up and falls when time goes on. Bodyguards have their own setting for it.
void stiff(Held& h, bool on) {
    if (h.stiff == on) return;
    h.stiff = on;
    PED::SET_PED_CAN_RAGDOLL(h.e, on ? FALSE : TRUE);
}
void letGo(Held& h, bool push, double now) {
    if (!h.pinned && !h.quiet && !h.stiff && !h.skeleton) return;
    dropPose(h);
    if (!game::exists(h.e)) return;
    if (h.kind == VH_WORLD_PEDS) stiff(h, false), quiet(h, false);
    unpin(h, push, now);
}

Held* find(const Entity& e) {
    const auto it = g_held.find({e.a, e.b});
    return it == g_held.end() ? nullptr : &it->second;
}
Held& take(const Entity& e, int kind) {
    Held& h = g_held[{e.a, e.b}];
    h.e = e, h.kind = kind;
    return h;
}

// ---- everybody ----
struct You {
    Ped me, base;
    Vehicle ride;            // the vehicle you're in or getting into
    Entity trailer;          // what it pulls
    bool drives = false, boarding = false;
    Vector3 at;
};
You you() {
    You y;
    y.me = game::me();
    y.base = game::basePed();
    y.at = game::coords(y.me);
    y.ride = game::vehicle();
    if (y.ride.valid() && game::exists(y.ride)) {
        y.boarding = !PED::IS_PED_IN_ANY_VEHICLE(y.me, FALSE, FALSE, FALSE);
        y.drives = !y.boarding && Entity(VEHICLE::GET_PED_IN_VEHICLE_SEAT(y.ride, -1)) == y.me;
        if (y.drives && !VEHICLE::GET_VEHICLE_TRAILER_VEHICLE(y.ride, reinterpret_cast<Any>(&y.trailer))) y.trailer = {};
    } else {
        y.ride = {};
    }
    return y;
}

void person(const You& y, Held& h, double now) {
    const Ped p = h.e;
    Someone s;
    s.you = p == y.me || p == y.base || PED::IS_PED_A_PLAYER(p);
    if (!s.you) {
        s.withYou = pools::apart(h.at, {y.at.x, y.at.y, y.at.z}) < 2 * kArm &&
                    (ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(p, y.me) || ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(y.me, p));
        s.inVehicle = PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) != FALSE;
        s.yourRide = s.inVehicle && y.boarding && Entity(PED::GET_VEHICLE_PED_IS_USING(p, FALSE)) == y.ride;
    }
    const Part part = stoptime::person(s);
    if (part == Part::Free) return letGo(h, false, now);
    if (part == Part::Whole) pin(h);
    else unpin(h, false, now);
    if (PED::IS_PED_RAGDOLL(p) || pools::apart(h.at, {y.at.x, y.at.y, y.at.z}) > kPoseReach) {
        dropPose(h);  // a body moves by itself: its pose isn't the animation's. And too far to see it walk on the spot
    } else {
        holdPose(h);
        if (!bodyguards::isBodyguard(p)) stiff(h, true);
    }
    if (PED::IS_PED_IN_COMBAT(p, y.me)) quiet(h, true);
}

void vehicle(const You& y, Held& h, bool moved, double now) {
    // What hangs on your vehicle goes with it.
    const bool drives = y.drives && (h.e == y.ride || (y.trailer.valid() && h.e == y.trailer) || ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(h.e, y.ride));
    if (drives) return unpin(h, false, now);  // you took it: it's yours, and it starts from standing
    if (h.pinned) return;
    const Ped driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(h.e, -1);
    if (vehicleStops(drives, moved || (driver.valid() && game::exists(driver)), length(speedOf(h.e)))) pin(h);
}

void hang(const entities::Seen& s) {
    Held& h = take(s.e, VH_WORLD_OBJECTS);
    const Vector3 at = game::coords(s.e);
    h.at = {at.x, at.y, at.z};
    h.known = true;
    pin(h);
}
void things(const You& y) {
    const auto* all = entities::all(VH_WORLD_OBJECTS);
    if (!all || all->empty()) return;
    for (int i = 0; i < kThingsAScan && i < int(all->size()); ++i) {
        const entities::Seen& s = (*all)[g_thing++ % all->size()];
        const float metres = game::dist(s.at, y.at);
        if (metres > kThingReach || !inside(kAreas[g_area], metres, false) || !game::exists(s.e) || find(s.e)) continue;
        if (thingStops(ENTITY::IS_ENTITY_ATTACHED(s.e) != FALSE, length(speedOf(s.e)), game::dist(game::coords(s.e), y.at)))
            hang(s);
    }
}

// Each frame. Who is new is stopped at once, who moved is stopped again, and the rest cost nothing but a look in the game's memory.
void scan(double now) {
    const You y = you();
    static std::vector<Held*> s_people;
    s_people.clear();
    for (auto& [key, h] : g_held) h.listed = false;
    const pools::Place mine{y.at.x, y.at.y, y.at.z};
    for (const int kind : {VH_WORLD_PEDS, VH_WORLD_VEHICLES}) {
        const std::vector<pools::One>& all = everyone(kind, mine);
        for (const pools::One& one : all) {
            Held& h = take(entityOf(one.handle), kind);
            h.listed = true;
            const float metres = pools::apart(one.at, mine);
            if (!inside(kAreas[g_area], metres, h.known)) {  // it left the area, or the area left it: it goes on
                if (h.known) letGo(h, true, now), h.known = false;
                continue;
            }
            const bool fresh = !h.known;
            if (fresh && !game::exists(h.e)) continue;  // not one yet for scripts: it's new again next time
            h.known = true;
            const bool moved = !fresh && pools::apart(one.at, h.at) > kCreep;
            // A vehicle's place stays the one it was last looked at, or one that starts slowly would never have moved.
            if (fresh || moved || (kind == VH_WORLD_PEDS && !h.pinned)) h.at = one.at;
            if (kind == VH_WORLD_PEDS) {
                if (fresh || metres < kArm) person(y, h, now);  // within your reach: each frame
                else s_people.push_back(&h);
                if (moved && h.pinned) pinAgain(h, metres, now);
            } else if (fresh || h.e == y.ride || (y.trailer.valid() && h.e == y.trailer)) {
                vehicle(y, h, moved, now);
            } else if (moved) {
                const bool was = h.pinned;
                vehicle(y, h, true, now);  // it was parked, or somebody else's to hold, and drives now. Or it hangs on yours
                if (was && h.pinned) pinAgain(h, metres, now);
            }
        }
    }
    for (int i = 0; i < kPeopleATick && i < int(s_people.size()); ++i) person(y, *s_people[g_person++ % s_people.size()], now);
    // Who isn't in the lists: a thing, somebody they missed this time (ViceHook's has fewer), or gone. Who is still there stays held
    // until the area ends, as everybody does.
    for (auto it = g_held.begin(); it != g_held.end();) {
        Held& h = it->second;
        if (h.listed) { ++it; continue; }
        const bool there = h.known && game::exists(h.e);
        if (there) {
            const Vector3 at = game::coords(h.e);
            if (inside(kAreas[g_area], pools::apart({at.x, at.y, at.z}, mine), true)) { ++it; continue; }
        }
        letGo(h, there, now);
        it = g_held.erase(it);
    }
}

void pushOn(double now) {
    for (size_t i = 0; i < g_pushes.size();) {
        const Held* const h = find(g_pushes[i].e);  // stopped again since
        if (now > g_pushes[i].until || (h && h->pinned) || !game::exists(g_pushes[i].e)) {
            g_pushes[i] = g_pushes.back();
            g_pushes.pop_back();
            continue;
        }
        ENTITY::SET_ENTITY_VELOCITY(g_pushes[i].e, g_pushes[i].speed);
        ++i;
    }
}

bool cutscene() { return AUDIO::_0x5729033625EDA6F2() != FALSE; }  // IS_CUTSCENE_PLAYING
bool canRun() {
    const Ped me = game::me();
    return game::exists(me) && !PED::IS_PED_DEAD_OR_DYING(me, TRUE) && !cutscene();
}

// For the log: who is held, who had to be stopped more than once (and the one most often), and what handles were made for.
std::string tally() {
    int people = 0, vehicles = 0, pinned = 0, twice = 0, without = 0, made = 0;
    float farthest = 0;
    const Held* worst = nullptr;
    const Vector3 at = game::coords(game::me());
    for (const auto& [key, h] : g_held) {
        if (h.kind != VH_WORLD_OBJECTS && !h.known) continue;  // outside the area
        if (h.kind == VH_WORLD_PEDS) ++people;
        if (h.kind == VH_WORLD_VEHICLES) ++vehicles;
        if (h.pinned) ++pinned, farthest = std::max(farthest, pools::apart(h.at, {at.x, at.y, at.z}));
        if (h.again) ++twice;
        if (h.again && (!worst || h.again > worst->again)) worst = &h;
    }
    for (const pools::Watch& w : g_watch) without += w.without, made += w.made;
    char text[320];
    std::snprintf(text, sizeof(text), "%d people, %d vehicles, %d pinned as far as %.0f m, %d poses, %d handles made, %d without; %d moved again, %d times", people,
                  vehicles, pinned, farthest, posehold::held(), made, without, twice, g_again);
    std::string out = std::string(kAreaNames[g_area]) + ": " + text;
    if (g_scans) std::snprintf(text, sizeof(text), "; %.2f ms a look, %.1f at most", g_scanMs / g_scans, g_worstMs), out += text;
    if (worst && game::exists(worst->e)) {
        std::snprintf(text, sizeof(text), " (most: model 0x%08X, %d times, %s)", unsigned(ENTITY::GET_ENTITY_MODEL(worst->e)), worst->again,
                      worst->kind == VH_WORLD_PEDS ? "a person" : "a vehicle");
        out += text;
    }
    return out;
}

void start() {
    if (!canRun()) {
        g_want = false;
        return util::notify("Couldn't stop time now: not while you're down or in a cutscene");
    }
    if (!preparePools() && (!entities::works(VH_WORLD_PEDS) || !entities::works(VH_WORLD_VEHICLES))) {
        g_want = false;
        return util::notify("Couldn't stop time: this ViceHook can't list who is around you");
    }
    const bool poses = preparePoses();
    g_on = g_want = true;
    g_next = 0;
    g_pushes.clear();
    g_again = g_scans = 0;
    g_scanMs = g_worstMs = 0;
    CLOCK::PAUSE_CLOCK(TRUE, FALSE);
    player::unnoticed(true);
    const double now = util::now();
    const Vector3 at = game::coords(game::me());
    for (const int kind : {VH_WORLD_PEDS, VH_WORLD_VEHICLES}) everyone(kind, {at.x, at.y, at.z});  // who is new is left for one look (pools.h): that was it
    scan(now);
    util::log("stop time: on, %s", tally().c_str());
    util::toast(poses ? "Time stopped, except for you" : "Time stopped. People may keep moving on the spot");
}

// The clock and who notices you, as this copy's own options have them.
void ownAgain() {
    CLOCK::PAUSE_CLOCK(world::clockFrozen() ? TRUE : FALSE, FALSE);
    player::unnoticed(false);
}

// YOURS: this copy of Kerosene has the game. If not, the clock and who notices you are for the one that has it (left).
void finish(const char* why, bool yours = true) {
    g_want = false;
    if (!g_on) return;
    g_on = false;
    const std::string held = tally();
    const double now = util::now();
    posehold::letAllGo();
    for (auto& [key, h] : g_held) letGo(h, true, now);
    g_held.clear();
    if (yours) ownAgain();
    util::log("stop time: off (%s), %s, %d unreadable", why, held.c_str(), posehold::faults());
}

// This copy is about to do nothing any more: nobody's pose held, and to the next copy what is left to do.
void leave(const char* why, bool yours) {
    const bool was = g_on;
    posehold::uninstall();  // first: who it lets go below would keep the game's threads waiting in it
    finish(why, yours);
    g_poses = Poses::Unknown;  // should this copy's turn come again
    if (Left* const n = left(); n && (!g_pushes.empty() || (was && !yours))) {
        n->count = 0;
        for (const Push& p : g_pushes) {
            if (n->count == std::size(n->all)) break;
            if (!game::exists(p.e)) continue;
            const Vector3 at = game::coords(p.e);
            n->all[n->count++] = {p.e, p.speed, {at.x, at.y, at.z}};
        }
        n->at = util::now();
        n->yours = was && !yours;
        n->size = sizeof(Left);
    }
    g_pushes.clear();
}
// What the copy before this one left. A speed set once is sometimes lost, and that copy had no more than once.
void takeOver(double now) {
    Left* const n = left();
    if (!n || n->size != sizeof(Left)) return;
    n->size = 0;
    int again = 0;
    for (uint32_t i = 0; i < n->count && i < std::size(n->all); ++i) {
        const Left::One& o = n->all[i];
        if (!game::exists(o.e)) continue;
        const Vector3 at = game::coords(o.e);
        if (!stillThere(pools::apart({at.x, at.y, at.z}, o.at), now - n->at)) continue;
        g_pushes.push_back({o.e, o.speed, now + kPushFor}), ++again;
    }
    if (n->yours && !g_on) ownAgain();
    util::log("stop time: another copy of Kerosene ended it, %d of its %u vehicles pushed on", again, n->count);
}

// Insert, an update or Reset Kerosene: this module goes.
void unload() { leave("unload", !instance::otherCopyOwns()); }
}  // namespace

bool on() { return g_on; }
void off() { finish("everything off"); }
void handOver() { leave("another copy of Kerosene has the game", false); }

void tick(double now) {
    takeOver(now);
    if (ui::hotkeyPressed(ui::Hotkey::StopTime)) {
        g_want = !g_on;
        if (g_want) start();
        else finish("hotkey"), util::toast("Time goes on");
    }
    if (!g_pushes.empty()) pushOn(now);
    if (!g_on) return;
    if (!canRun()) {
        finish("you're down, or a cutscene");
        return util::toast("Time goes on");
    }
    const auto from = std::chrono::steady_clock::now();
    scan(now);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    ++g_scans, g_scanMs += ms, g_worstMs = std::max(g_worstMs, ms);
    if (now < g_next) return;
    g_next = now + kScan;
    things(you());
    CLOCK::PAUSE_CLOCK(TRUE, FALSE);
    player::unnoticed(true);
}

void rows(ui::Menu& m) {
    static const bool s_unload = util::onPluginUnload(&unload);
    (void)s_unload;
    m.toggle("Stop Time Except You", &g_want,
             "Everyone and everything around you stands still, and you move as always. Vehicles get their speed back afterwards. "
             "What flies stops only within 80 m of you. Water, smoke and sounds go on. Ends by itself when you die or a cutscene starts.",
             [] { if (g_want) start(); else finish("menu"); })
        .noSave()  // never on by itself at a start (Remember Options)
        .exp()
        .markNew("0.15.6");
    m.list("Stop Time Area", &g_area, std::vector<std::string>(std::begin(kAreaNames), std::end(kAreaNames)),
           "How far around you time stops. It moves with you: who comes in stops, and who is left behind goes on.")
        .markNew("0.15.6");
    settingsm::hotkeyRow(m, ui::Hotkey::StopTime, "Stop Time Hotkey");
}
}  // namespace stoptime
