// Kerosene - Auto Suppressor. Use the original part names in the catalog before any translation.
// These rules also run without the game in tests/gun_suppressor_test.cpp.
#pragma once
#include "gun_locker.h"
#include "weapon_mods_catalog.inc"

namespace suppressor {
struct Draw {
    uint32_t weapon = 0;
    uint64_t guid[2] = {};
    bool operator==(const Draw& d) const { return weapon == d.weapon && guid[0] == d.guid[0] && guid[1] == d.guid[1]; }
};

// Two samples of the same draw. A busy worker delays the job. Even a failed fit waits for a new draw before retrying.
struct Trigger {
    Draw last;
    bool tried = false;
    bool ready(const Draw& d, bool busy) {
        if (!(last == d)) {
            last = d;
            tried = false;
            return false;
        }
        if (!d.weapon || !(d.guid[0] || d.guid[1]) || busy || tried) return false;
        tried = true;
        return true;
    }
};

// The two inventory APIs can order the 32-bit words in each half of the GUID differently. Never guess between
// matching records or use a copy in the trunk. The caller also rejects a truncated inventory search.
template <typename Copy> int heldCopy(const Draw& d, const Copy* copies, int count) {
    auto swap = [](uint64_t v) { return v << 32 | v >> 32; };
    int pick = -1;
    if (!(d.guid[0] || d.guid[1])) return -1;
    for (int i = 0; i < count; ++i) {
        const Copy& c = copies[i];
        if (c.slot != gunlocker::kTheirs && c.slot != gunlocker::kOnBody && c.slot != gunlocker::kOnBody2) continue;
        if ((c.g[0] == d.guid[0] && c.g[1] == d.guid[1]) || (c.g[0] == swap(d.guid[0]) && c.g[1] == swap(d.guid[1]))) {
            if (pick >= 0) return -1;
            pick = i;
        }
    }
    return pick;
}

enum State { Missing, Owned, Fitted };
struct Choice {
    const WmPart* part = nullptr;
    uint32_t slot = 0;
    State state = Missing;
    const WmPart* needed = nullptr;  // a prerequisite the player must fit first
};

// Prefer the fitted suppressor, then one already owned, then catalog order. The DW-9 takes an integral barrel.
// The W-10 takes either suppressor only with its short barrel. Don't silently replace the player's long one.
template <typename Lookup> Choice choose(const WmWeapon& gun, Lookup state) {
    Choice best;
    uint16_t have = 0;
    const WmPart* barrel = nullptr;
    for (uint16_t i = 0; i < gun.count; ++i) {
        const WmSlot& s = kWmSlots[gun.first + i];
        if (s.finish || s.palette >= 0) continue;
        const bool isBarrel = !std::strcmp(kWmKinds[s.kind], "Parts|Barrel");
        if (!isBarrel && std::strcmp(kWmKinds[s.kind], "Parts|Muzzle")) continue;
        for (uint16_t j = 0; j < s.count; ++j) {
            const WmPart& p = kWmParts[s.first + j];
            const State seen = state(s.slot, p.hash);
            if (isBarrel && p.gives) {
                if (seen == Fitted) have |= p.gives;
                if (p.flags & 1) barrel = &p;
            }
            if (std::strstr(p.name, "Suppressor") && (!best.part || seen > best.state))
                best = {&p, s.slot, seen, nullptr};
        }
    }
    if (best.part && (best.part->needs & ~have)) {
        if (!barrel || (best.part->needs & ~(have | barrel->gives))) return {};
        best.needed = barrel;
    }
    return best;
}
}  // namespace suppressor
