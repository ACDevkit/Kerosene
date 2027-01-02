// MSVC: cl /nologo /std:c++17 /utf-8 /EHsc /W4 /WX /wd4324 tests\animal_companion_test.cpp /Fe:build\animal_companion_test.exe
// Stub the game boundary. Two peds can share the first half of a handle.
#include "../src/animal_companion.h"
#include <cstdio>

using engine::Handle;
static constexpr Handle me{1, 1}, pet{1, 2}, enemy{1, 3}, friendPed{1, 4}, guard{1, 5},
                        member{1, 6}, story{1, 7}, otherPlayer{1, 8}, stranger{1, 9};
static Handle playerNow = me, attacking, shooting, aimingAt, fought, followed;
static bool inCar, missing, dead, ownerDead;
static uint64_t modelKey = 42;
static uint32_t team = 77;
static float distanceToPlayer = 2.f;
static int follows, waits, fights, clears;

namespace bodyguards {
bool isBodyguard(const Handle& h) { return h == guard; }
}
namespace engine::world {
Handle player() { return playerNow; }
Handle storyCharacter() { return story; }
std::vector<Handle> nearbyPeds(float, int) { return {pet, me, story, otherPlayer, guard, member, friendPed, stranger, enemy}; }
}
namespace engine::entity {
bool isPed(Handle p) { return p.valid() && !(p == pet && missing); }
bool isDead(Handle p) { return p == me && ownerDead; }
uint64_t model(Handle) { return modelKey; }
Vec3 position(Handle p) { return {p == pet ? distanceToPlayer : 0.f, 0.f, 0.f}; }
}
namespace engine::ped {
bool isPlayer(Handle p) { return p == playerNow || p == otherPlayer; }
bool isKilled(Handle p) { return p == pet && dead; }
bool inAnyVehicle(Handle) { return inCar; }
uint32_t side(Handle p) { return p == pet ? team : p == me || p == friendPed ? 12u : 98u; }
void setSide(Handle, uint32_t s) { team = s; }
Handle groupOf(Handle) { return {42, 42}; }
bool inGroup(Handle p, Handle) { return p == member; }
bool inCombatWith(Handle p, Handle who) { return p == attacking && who == me; }
bool isShooting(Handle p) { return p == shooting; }
Handle currentTarget(Handle) { return aimingAt; }
void clearTasks(Handle, bool) { ++clears; }
void fight(Handle, Handle p) { fought = p; ++fights; }
void standStill(Handle) { ++waits; }
void follow(Handle, Handle p, Vec3, float) { followed = p; ++follows; }
}

static int passed;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } ++passed; } while (0)
int main() {
    using namespace companion;
    CHECK(canFollow("Animals/Mammals/Land", "crm_dog_boxer_m_00"));
    CHECK(canFollow("Animals/Reptiles/Water", "crr_alligator_american_m_00"));
    CHECK(canFollow("Animals/Reptiles/Water", "crr_crocodile_american_m_02"));
    CHECK(canFollow("Animals/Reptiles/Water", "crr_caiman_spectacled_m_00"));
    CHECK(!canFollow("Animals/Fish/Water", "shark"));
    CHECK(!canFollow("Animals/Reptiles/Water", "crr_turtle_seagreen_m_00"));
    CHECK(!canFollow("Animals/Birds/Sky", "hawk"));
    CHECK(!canFollow("Police", "police"));
    Pet a;
    CHECK(!a.tick(0));
    a.animal = pet;
    a.model = modelKey;
    attacking = enemy;
    CHECK(a.tick(0) && team == 12 && followed == me && follows == 1 && !fights);
    CHECK(a.tick(0.25) && follows == 1 && clears == 1);
    a.order(Mode::Stay);
    CHECK(a.tick(0.5) && waits == 1 && !fights);
    a.order(Mode::Guard);
    for (Handle ally : {story, otherPlayer, guard, member, friendPed, pet, me}) {
        attacking = ally;
        CHECK(a.tick(1) && !fights);
    }
    attacking = {};
    shooting = stranger;
    aimingAt = friendPed;
    CHECK(a.tick(1.25) && !fights);
    attacking = enemy;
    CHECK(a.tick(1.5) && fights == 1 && fought == enemy);
    CHECK(a.tick(1.75) && fights == 1);
    attacking = {};
    CHECK(a.tick(2) && follows == 3 && !a.target.valid());
    aimingAt = me;
    CHECK(a.tick(2.25) && fights == 2 && fought == stranger);
    distanceToPlayer = 30;
    CHECK(a.tick(2.5) && !a.target.valid() && follows == 4);
    inCar = true;
    CHECK(a.tick(2.75) && waits == 2 && !a.target.valid());
    inCar = false;
    ownerDead = true;
    CHECK(a.tick(3) && waits == 2);
    ownerDead = false;
    a.order(Mode::Follow);
    CHECK(a.tick(3.25) && follows == 5);
    CHECK(a.tick(7) && follows == 6);
    playerNow = stranger;
    CHECK(a.tick(7.25) && followed == stranger && team == 98);
    const int before = clears;
    missing = true;
    CHECK(!a.tick(8));
    missing = false;
    ++modelKey;
    CHECK(!a.tick(9));
    --modelKey;
    dead = true;
    CHECK(!a.tick(10));
    dead = false;
    playerNow = pet;
    CHECK(!a.tick(11) && clears == before);
    std::printf("Animal companion: %d checks passed\n", passed);
    return 0;
}
