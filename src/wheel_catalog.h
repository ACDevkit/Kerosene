// Kerosene - what belongs in each sector of the weapon wheel. Use the same catalog as Give Weapons.
#pragma once
#include <cstdint>
#include "weapons_catalog.inc"

namespace wheel {
enum class Kind { None, Sidearm, Long, Blunt, Melee, Thrown };

// The game's carry class decides where even a compact SMG or a short shotgun goes. If unknown, use the
// category for the preview only. A transfer needs a confirmed class, never a guess from the picture.
inline Kind classify(const CatWeapon& w, int carryClass) {
    if (w.cat <= 9) {
        if (carryClass == 2) return Kind::Sidearm;
        if (carryClass == 3) return Kind::Long;
        const bool small = w.cat <= 1 || w.hash == 0xCECD88ABu || w.hash == 0xF591E1D5u;  // Flasher, Shocker
        return small ? Kind::Sidearm : Kind::Long;
    }
    if (w.cat == 10 || w.hash == 0xA2FB1CAEu) return Kind::Thrown;  // including the gas can
    if (w.cat == 11 || w.hash == 0x304358EDu || w.hash == 0xE9578D10u) return Kind::Melee;  // blades, baton, knuckles
    if (w.cat == 12) return Kind::Blunt;  // temporary bats and tools
    switch (w.hash) {
        case 0x0208AC5Fu: case 0x2B14D923u: case 0x6D3C24F6u: case 0x1D1EABBBu: case 0x74FBF8D2u:  // golf clubs
        case 0x7B806ACEu:  // tennis racket
            return Kind::Blunt;
        default:  // toys, gadgets, NPC/story copies and unused items
            return Kind::None;
    }
}

static inline Kind classify(uint32_t weapon, int carryClass) {
    for (const CatWeapon& w : kCatalog)
        if (w.hash == weapon) return classify(w, carryClass);
    return Kind::None;
}

// Machine guns, launchers and special guns. Named variants can be highlighted separately, once identified.
static inline bool special(uint32_t weapon) {
    for (const CatWeapon& w : kCatalog)
        if (w.hash == weapon) return w.cat >= 7 && w.cat <= 9;
    return false;
}

// First families reached by going left. W-22 and Mediator also have named sniper variants.
inline int sniperOrder(uint32_t weapon) {
    switch (weapon) {
        case 0xF6F083A9u: return 0;  // FF-50
        case 0x2F824957u: return 1;  // FF-SR
        case 0x13A8DC79u: return 2;  // Laird 350
        case 0x3DB03763u: return 3;  // SM-69
        case 0xC4E9D4EDu: return 4;  // SMS-01
        case 0x5694B416u: return 5;  // W-22
        case 0xE685E32Fu: return 6;  // Mediator
        default: return -1;
    }
}
}  // namespace wheel
