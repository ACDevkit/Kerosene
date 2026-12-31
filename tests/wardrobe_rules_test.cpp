// Wardrobe rules (src/wardrobe_rules.h, 0.15.0: #406, #407).
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\wardrobe_rules_test.cpp /Fe:build\wardrobe_rules_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror tests/wardrobe_rules_test.cpp -o build/wardrobe_rules_test
#include "../src/wardrobe_rules.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <vector>

struct Piece { uint32_t item = 0, cat = 0; };
static int g_fail = 0, g_pass = 0;
#define CHECK(c, what) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL: %s\n", what); } } while (0)

int main() {
    using wardroberules::dropped;
    using wardroberules::tryPurchase;
    CHECK(tryPurchase(2, true), "Andy's Biker Jacket (an award's, room for it) is bought");
    CHECK(!tryPurchase(2, false), "an award piece with no room isn't");
    CHECK(tryPurchase(0, true) && !tryPurchase(0, false), "a shop piece: only with room (Beachy Waves has none)");
    CHECK(tryPurchase(4, false) && tryPurchase(4, true), "a piece sold in no shop is always tried, as in 0.14.2");
    CHECK(tryPurchase(20, false), "sold in no shop and never unlocked: as in 0.14.2");
    CHECK(!tryPurchase(16, true), "a piece the game never unlocks isn't");

    CHECK(dropped({1, 2, 3}, {3, 2, 1}).empty(), "all still on");
    CHECK((dropped({1, 2, 3, 2}, {1, 3}) == std::vector<uint32_t>{2}), "a lost piece once");
    CHECK(dropped({0, 1}, {1}).empty(), "a piece with no item isn't one");
    CHECK(dropped({1}, {1, 9}).empty(), "one the build added isn't lost");

    using wardroberules::trustBuild;
    CHECK(trustBuild("Hoodies", "Jackets & Coats"), "a hoodie the build left out under the jacket picked stays off");
    CHECK(trustBuild("Jackets & Coats", "Hoodies"), "and a jacket under the hoodie picked");
    CHECK(!trustBuild("T-Shirts & Tops", "Jackets & Coats") && !trustBuild("Shirts", "Vests & Gilets"), "a T-shirt or shirt is tried by hand");
    CHECK(!trustBuild("Hoodies", "Pants") && !trustBuild("Shoes", "Jackets & Coats") && !trustBuild("Hoodies", ""), "nothing else is in its way");

    using wardroberules::colourCategory;
    CHECK(colourCategory("Hair Color") && colourCategory("Facial Hair & Brow Color"), "a hair or brow colour needs a whole build");
    CHECK(!colourCategory("Hairstyles") && !colourCategory("Hoodies") && !colourCategory(""), "nothing else counts as a colour");

    using wardroberules::lookOrder;
    CHECK((lookOrder({-1, -1}, {}, 2, 8) == std::vector<int>{0, 1}), "no look known: each of the model's looks, in order");
    CHECK((lookOrder({3, -1}, {5, 3}, 7, 4) == std::vector<int>{3, 5, 0, 1}), "the known look first, then the loaded ones, none twice, at most four");
    CHECK((lookOrder({9}, {-2, 1}, 2, 8) == std::vector<int>{1, 0}), "a look the model doesn't have is never tried");
    CHECK(lookOrder({0}, {0}, 0, 8).empty(), "a model with no looks: nothing to try");

    using wardroberules::Sort;
    using wardroberules::sortOf;
    CHECK(sortOf(true, true, true, false) == Sort::Clothing, "bike shorts filed under basebottoms are clothing");
    CHECK(sortOf(false, true, true, false) == Sort::Build, "the body's own layer and the head need a build");
    CHECK(sortOf(false, false, true, false) == Sort::Body, "eyes, nails and colouring go on by piece");
    CHECK(sortOf(true, false, false, true) == Sort::Clothing && sortOf(false, false, false, true) == Sort::Clothing, "ordinary clothing as before");
    CHECK(sortOf(true, false, false, false) == Sort::Other, "a category with no name is still left to the game");

    const std::vector<uint32_t> body = {0x3817131D, 0x44925BFD, 0x4E347DC1};
    CHECK(wardroberules::overBody(0x4E347DC1, true, body), "Fishnet Pantyhose over her own legs come off");
    CHECK(!wardroberules::overBody(0x4E347DC1, false, body), "a basebottoms piece that's no catalog clothing can be the body");
    CHECK(!wardroberules::overBody(0x4E347DC1, true, {0x3817131D, 0x4E347DC1}), "nothing comes off with no legs under it");
    CHECK(!wardroberules::overBody(0x44925BFD, true, body) && !wardroberules::overBody(0x378AD10C, true, body), "the legs and the head stay");

    {   // off by item, and what it is read again before each removal
        struct Fake {
            std::vector<Piece> on; double t = 0; int backs = 0; std::vector<Piece> back; std::set<uint32_t> notClothing; std::vector<uint32_t> asked; bool holds = false;
            bool worn(std::vector<Piece>* v) { *v = on; return true; }
            bool clothing(uint32_t i) { return !notClothing.count(i); }
            bool remove(uint32_t i) { asked.push_back(i); if (!holds) on.erase(std::remove_if(on.begin(), on.end(), [i](const Piece& x) { return x.item == i; }), on.end()); return true; }
            double now() { return t; }
            void wait(int ms) { t += ms / 1000.0; if (ms > 100 && backs-- > 0) on = back; }
        };
        const uint32_t up = 0x3817131D, low = 0x44925BFD, base = 0x4E347DC1;
        const std::vector<Piece> all{{0, up}, {7, low}, {5, base}, {0, base}};  // parts with no item of their own count as the body too
        Fake a; a.on = all;
        auto r = wardroberules::takeOver<Piece>(a);
        CHECK(r.off.size() == 1 && r.stuck.empty() && a.asked == std::vector<uint32_t>{5} && a.on.size() == 3, "the tights come off by item, a part with no item of its own counts as the body");
        Fake b; b.on = all, b.backs = 1, b.back = all;  // the game puts it back: once more
        r = wardroberules::takeOver<Piece>(b);
        CHECK(r.off.size() == 1 && b.asked.size() == 2 && b.on.size() == 3, "the game puts them back: off once more");
        Fake c; c.on = all, c.backs = 1, c.back = {{0, up}, {7, low}, {9, base}}, c.notClothing = {9};  // a body part comes back in its place
        r = wardroberules::takeOver<Piece>(c);
        CHECK(c.asked == std::vector<uint32_t>{5} && c.on.size() == 3, "a body part in their place stays");
        Fake d; d.on = all, d.backs = 1, d.back = {{0, up}, {5, base}};  // it comes back with no legs under it: left on
        r = wardroberules::takeOver<Piece>(d);
        CHECK(d.asked.size() == 1 && r.stuck.size() == 1 && d.on.size() == 2, "back with no legs under them: left on");
        Fake e; e.on = all, e.holds = true;  // never comes off: it ends
        r = wardroberules::takeOver<Piece>(e);
        CHECK(r.stuck.size() == 1 && e.asked.size() == 2 && e.t < 6, "tights that never come off end it");
        Fake f; f.on = all, f.backs = 1, f.back = all;
        r = wardroberules::takeOver<Piece>(f, false);
        CHECK(r.off.size() == 1 && f.asked.size() == 1 && f.t < 0.5, "no second look where the caller has its own");
        CHECK(wardroberules::baseCat(base) && wardroberules::baseCat(0x34596CE1) && !wardroberules::baseCat(up) && !wardroberules::baseCat(low), "the categories that only come off by item");
    }

    std::printf("wardrobe_rules_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
