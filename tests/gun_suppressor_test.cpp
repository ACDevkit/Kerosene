// Standalone: no game, hook or simulator needed. Compile as C++17.
#include "../src/gun_suppressor.h"

#include <cstdio>
#include <set>

int main() {
    using namespace suppressor;
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        if (!ok) ++failed, std::printf("FAIL: %s\n", name);
    };
    int supported = 0, rows = 0, conditional = 0, integral = 0;
    std::set<uint32_t> parts;
    for (const WmWeapon& w : kWmWeapons) {
        const auto empty = choose(w, [](uint32_t, uint32_t) { return Missing; });
        int count = 0;
        for (uint16_t i = 0; i < w.count; ++i) {
            const WmSlot& s = kWmSlots[w.first + i];
            for (uint16_t j = 0; s.palette < 0 && j < s.count; ++j) {
                const WmPart& p = kWmParts[s.first + j];
                if (!std::strstr(p.name, "Suppressor")) continue;
                ++count;
                ++rows;
                parts.insert(p.hash);
                const auto owned = choose(w, [&](uint32_t slot, uint32_t item) {
                    return slot == s.slot && item == p.hash ? Owned : Missing;
                });
                check(owned.part == &p && owned.slot == s.slot && owned.state == Owned, "prefer an owned suppressor");
                const auto on = choose(w, [&](uint32_t slot, uint32_t item) {
                    return slot == s.slot && item == p.hash ? Fitted : Owned;
                });
                check(on.part == &p && on.state == Fitted, "never replace the other fitted suppressor");
                if (owned.needed) {
                    ++conditional;
                    check(w.weapon == 0x241C85A2u && owned.needed->hash == 0x9B4BD939u, "W-10 needs its short barrel");
                    auto barrel = [&](uint32_t hash) {
                        return choose(w, [&](uint32_t slot, uint32_t item) {
                            if (slot == 0xBDD96FBDu && item == hash) return Fitted;
                            return item == p.hash ? Owned : Missing;
                        });
                    };
                    check(barrel(0x8DF9C969u).needed && !barrel(0x9B4BD939u).needed, "only the 6-inch barrel qualifies");
                }
                if (std::strcmp(kWmKinds[s.kind], "Parts|Barrel") == 0) {
                    ++integral;
                    check(w.weapon == 0x42A2194Au && p.hash == 0x7149C682u && !owned.needed, "DW-9 integral barrel");
                }
            }
        }
        check(bool(count) == bool(empty.part), "unsupported weapons have no selection");
        if (empty.part) {
            ++supported;
            check(empty.state == Missing, "empty slot uses a catalog part");
            if (w.weapon == 0xF6F083A9u)
                check(empty.part->hash == 0x5AF60ACDu && empty.slot == 0xF169C2C6u, "FF-50");
            if (w.weapon == 0x2F824957u)
                check(empty.part->hash == 0xC434F4E4u && empty.slot == 0x100CB60Cu, "FF-SR");
        }
    }
    check(rows == 69 && supported == 42 && parts.size() == 53, "catalog coverage for 1.0.2.1");
    check(conditional == 2 && integral == 1, "conditional and integral suppressors");

    const Draw a{1, {1, 2}}, b{1, {1, 3}};
    Trigger t;
    check(!t.ready({}, false) && !t.ready(a, false) && !t.ready(a, true), "wait for a stable draw and idle worker");
    check(t.ready(a, false) && !t.ready(a, false) && !t.ready(a, false), "one attempt per draw");
    check(!t.ready(b, false) && t.ready(b, false), "same weapon, different held copy");
    check(!t.ready({}, false) && !t.ready(b, false) && t.ready(b, false), "holster and redraw");
    struct Copy { uint64_t g[2]; uint32_t slot; };
    const Copy copies[] = {{{1, 2}, gunlocker::kTrunk}, {{1, 3}, gunlocker::kOnBody},
                           {{1ull << 32, 2ull << 32}, gunlocker::kOnBody2}, {{1, 2}, gunlocker::kTheirs}};
    check(heldCopy(a, copies, 2) == -1 && heldCopy(b, copies, 2) == 1, "never pick a trunk copy or another GUID");
    check(heldCopy(a, copies, 3) == 2 && heldCopy(a, copies, 4) == -1, "swapped words accepted only when unique");
    std::printf("Auto Suppressor: %d weapons, %d suppressors, %zu unique parts, %d failures\n", supported, rows, parts.size(), failed);
    return failed ? 1 : 0;
}
