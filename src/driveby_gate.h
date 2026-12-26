#pragma once
#include <cstdint>

// Context/intent gate for the offline game's permitted handheld drive-by action.
// No input is overridden here: the currently selected native logical attack must
// stay pressed. Seat or item changes never transfer an armed gesture.
namespace drivebygate {
enum class Mapping { None, Driver, Passenger };
inline Mapping mappingForSeat(int seat) {
    if (seat == -1) return Mapping::Driver;
    return seat >= 0 && seat < 16 ? Mapping::Passenger : Mapping::None;
}
// Use only ordinary carried game inventory categories, no launchers, gadgets or mounted actions.
inline bool portableCategory(int cat) { return cat >= 0 && cat <= 7; }
struct Identity {
    uint64_t actorA=0, actorB=0, vehicleA=0, vehicleB=0;
    int seat=-2;
    uint32_t item=0;
    Mapping mapping=Mapping::None;
    bool valid() const {
        return (actorA||actorB) && (vehicleA||vehicleB) && item &&
               mapping!=Mapping::None && mapping==mappingForSeat(seat);
    }
    bool operator==(const Identity& b) const {
        return actorA==b.actorA && actorB==b.actorB && vehicleA==b.vehicleA &&
               vehicleB==b.vehicleB && seat==b.seat && item==b.item && mapping==b.mapping;
    }
};
struct Gate {
    Identity context{};
    bool released=false, armed=false, pending=false, lastLogical=false;
    void reset() { *this={}; }
    // A new context must see a fully released physical and logical input.
    // driveBy may become true just after a real press, as the game enters its
    // own pose; wait for that confirmation, not for a guessed control mapping.
    bool step(bool allowed,const Identity& id,bool physical,bool logical,bool driveBy) {
        if (!allowed || !id.valid()) { reset(); return false; }
        if (!(context==id)) { reset(); context=id; }
        const bool logicalEdge=logical && !lastLogical;
        lastLogical=logical;
        if (!physical || !logical) {
            if (armed || pending || logical) released=false;
            armed=false; pending=false;
            // Driver RT can be a completely unrelated accelerator. Do not arm
            // from it alone or leave a previously armed gesture latched.
            if (!physical && !logical) released=true;
            return false;
        }
        if (logicalEdge) {
            if (!released) return false;
            pending=true; released=false;
        }
        if (!driveBy) {
            if (armed) { armed=false; pending=false; }
            return false;
        }
        if (!pending && !armed) return false;
        armed=true; pending=false;
        return true;
    }
};
}
