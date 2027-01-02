// One animal from Ped Spawner. It uses the game's own movement and combat tasks.
// No weapons, seats, changes to the player's group or orders to ambient animals.
#pragma once
#include "core.h"

namespace companion {
using engine::Handle;
namespace ent = engine::entity;
namespace pd = engine::ped;
namespace world = engine::world;

enum class Mode { Follow, Stay, Guard };

inline bool canFollow(const std::string& category, const std::string& model) {
    return category == "Animals/Mammals/Land" || category == "Animals/Reptiles/Land" ||
           (category == "Animals/Reptiles/Water" && (model.rfind("crr_alligator_", 0) == 0 ||
            model.rfind("crr_crocodile_", 0) == 0 || model.rfind("crr_caiman_", 0) == 0));
}

struct Pet {
    Handle animal, leader, target;
    uint64_t model = 0;
    uint32_t originalSide = 0;
    Mode mode = Mode::Follow;
    bool waiting = false;
    double retryAt = 0;

    // Check both halves of the handle and the model before touching a saved ped again.
    bool present() const {
        return animal.valid() && ent::isPed(animal) && ent::model(animal) == model &&
               animal != world::player() && animal != world::storyCharacter() && !pd::isPlayer(animal);
    }

    void order(Mode next) {
        mode = next;
        leader = {};  // force a new task, even when repeating Follow to call it back
    }

    Handle attacker(Handle me, uint32_t side) const {
        const Handle group = pd::groupOf(me), story = world::storyCharacter();
        for (Handle p : world::nearbyPeds(18.f, 24)) {
            if (p == animal || p == me || p == story || !ent::isPed(p) || pd::isPlayer(p) || bodyguards::isBodyguard(p)) continue;
            if (!pd::inCombatWith(p, me) && !(pd::isShooting(p) && pd::currentTarget(p) == me)) continue;
            if (pd::isKilled(p) || (side && pd::side(p) == side) || (group.valid() && pd::inGroup(p, group))) continue;
            return p;
        }
        return {};
    }

    // Called at 4 Hz. The caller releases a dead companion or drops a stale handle.
    bool tick(double now) {
        if (!present() || pd::isKilled(animal)) return false;
        const Handle me = world::player();
        const bool alive = ent::isPed(me) && !ent::isDead(me);
        const bool wait = !alive || mode == Mode::Stay || pd::inAnyVehicle(me);
        const uint32_t side = alive ? pd::side(me) : 0;
        if (side && pd::side(animal) != side) pd::setSide(animal, side);
        Handle threat;
        if (!wait && mode == Mode::Guard && engine::dist(ent::position(animal), ent::position(me)) <= 25.f)
            threat = attacker(me, side);
        const bool changed = leader != me || target != threat || waiting != wait;
        if (!changed && now < retryAt) return true;
        if (changed) pd::clearTasks(animal, false);
        leader = me;
        target = threat;
        waiting = wait;
        retryAt = now + 3.0;
        if (wait) pd::standStill(animal);
        else if (target.valid()) {
            if (changed || !pd::inCombatWith(animal, target)) pd::fight(animal, target);
        } else if (changed || engine::dist(ent::position(animal), ent::position(me)) > 5.f) {
            pd::follow(animal, me, {-1.5f, -2.f, 0.f}, 2.f);
        }
        return true;
    }
};
}  // namespace companion
