// Check against the full catalog. No game installation needed.
#include "../src/wheel_catalog.h"

#include <cstdio>

int main() {
    using namespace wheel;
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("FAIL: %s\n", what), ++failed;
    };
    int guns = 0, blunt = 0, melee = 0, thrown = 0, gold = 0, snipers = 0;
    for (const CatWeapon& w : kCatalog) {
        const Kind fallback = classify(w.hash, -1);
        if (w.cat <= 9) {
            check(fallback == Kind::Sidearm || fallback == Kind::Long, w.name);
            check(classify(w, 2) == Kind::Sidearm && classify(w, 3) == Kind::Long, w.name);
            ++guns;
        } else {
            check(classify(w, 2) == fallback && classify(w, 3) == fallback, w.name);
            if (w.cat >= 15) check(fallback == Kind::None, w.name);
            if (fallback == Kind::Blunt) ++blunt;
            if (fallback == Kind::Melee) ++melee;
            if (fallback == Kind::Thrown) ++thrown;
        }
        if (special(w.hash)) ++gold;
        if (w.cat == 6) check(sniperOrder(w.hash) == snipers++, w.name);
    }
    check(guns == 56 && snipers == 5, "all firearms, with the five sniper models first going left");
    check(sniperOrder(0x5694B416u) == 5 && sniperOrder(0xE685E32Fu) == 6, "then W-22 and Mediator");
    check(blunt == 26 && melee == 14 && thrown == 5, "only the three non-gun sectors");
    check(classify(0x29E48687u, 1) == Kind::Blunt && classify(0x2ADA4BA0u, 1) == Kind::Blunt, "bat and wrench");
    check(classify(0x304358EDu, 1) == Kind::Melee && classify(0x4969611Cu, 1) == Kind::Melee, "baton and knife");
    check(classify(0xC24E18BFu, 1) == Kind::Thrown && classify(0xA2FB1CAEu, 1) == Kind::Thrown, "grenade and gas can");
    check(classify(0x9B1C613Cu, 3) == Kind::None && classify(0x5595784Fu, 2) == Kind::None, "binoculars and unarmed");
    check(gold == 8 && special(0xD1882243u) && special(0x1FEF3CBDu) && special(0xF591E1D5u), "heavy and special guns");
    check(!special(0xF6F083A9u) && !special(0) && sniperOrder(0) == -1, "stock sniper and unknown");

    int scoped = 0;
    for (const CatVariant& v : kVariants) {
        check(classify(v.mod, 3) == Kind::None && !special(v.mod), "a variant part is not a weapon");
        check(classify(v.base, -1) != Kind::None, v.name);
        if (sniperOrder(v.base) >= 0) ++scoped;
    }
    check(scoped == 16, "all named variants of the seven sniper families have a base");
    std::printf("wheel catalog: %d firearms, %d blunts, %d melee, %d thrown, %d failures\n", guns, blunt, melee, thrown, failed);
    return failed ? 1 : 0;
}
