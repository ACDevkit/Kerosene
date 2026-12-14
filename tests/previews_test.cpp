// Standalone, no game or SDK: cl /std:c++17 /EHsc tests\previews_test.cpp
#include "../src/previews.h"
#include <cassert>
#include <vector>

int main() {
    using namespace previews;
    assert(key(Kind::Animal, "CRM_Tiger_Bengal_M_00") == "animals\\crm_tiger_bengal_m_00");
    assert(key(Kind::Animal, "../other").empty());
    assert(key(Kind::Vehicle, "Bus2_DMG") == "vehicles\\bus2_dmg");
    assert(key(Kind::Prop, "prop_am_sofa") == "props\\prop_am_sofa");
    assert(key(Kind::Inventory, "0A123BCD") == "weapons\\0a123bcd");
    for (auto bad : {"", ".", "..", "../a", "a\\b", "C:alt", "name.png", "/path"})
        assert(key(Kind::Vehicle, bad).empty());
    assert(key(Kind::Inventory, "123").empty());
    assert(key(Kind::Inventory, "abcdefgz").empty());

    Cache c;
    std::vector<std::string> reads;
    auto load = [&](const std::string& file) {
        reads.push_back(file);
        return file == "vehicles\\bus2.webp" ? 0 : file == "props\\sample.png" ? 2 : -1;
    };
    const auto bus = key(Kind::Vehicle, "bus2"), prop = key(Kind::Prop, "sample");
    assert(c.texture(bus, 0, load) == -1);
    assert(c.texture(prop, .02, load) == -1);
    assert(c.texture("", .2, load) == -1 && reads.empty());
    assert(c.texture(bus, .3, load) == -1);
    assert(c.texture(bus, .4, load) == 0 && reads.size() == 1);
    assert(c.texture(prop, .5, load) == -1);
    assert(c.texture(prop, .6, load) == 2 && reads.size() == 3);
    assert(c.texture(bus, .7, load) == 0 && reads.size() == 3);
    assert(c.texture("vehicles\\absent", .8, load) == -1);
    assert(c.texture("vehicles\\absent", 1, load) == -1 && reads.size() == 5);
    assert(c.texture("vehicles\\absent", 2, load) == -1 && reads.size() == 5);

    // A bitmap can leave the overlay's decoded set while its texture ID remains valid.
    Cache catalogue;
    int registrations = 0;
    auto registerOnce = [&](const std::string&) { return registrations++; };
    for (int i = 0; i < 100; ++i) {
        const auto path = key(Kind::Prop, "prop_" + std::to_string(i));
        assert(catalogue.texture(path, i, registerOnce) == -1);
        assert(catalogue.texture(path, i + .1, registerOnce) == i);
    }
    assert(catalogue.texture(key(Kind::Prop, "PROP_0"), 101, registerOnce) == 0);
    assert(registrations == 100);

    for (float w : {800.f, 1280.f, 1920.f, 3440.f, 3840.f}) {
        for (float h : {600.f, 720.f, 1080.f, 1440.f, 2160.f}) {
            for (float x : {.03f, .37f, .72f}) {
                for (float top : {0.f, .07f, .95f}) {
                    auto b = place(w, h, x*w, top*h, .25f*w, 36);
                    assert(b.w > 0 && b.w <= 400 && std::abs(b.h - b.w*9/16) <= .5f);
                    assert(b.x >= 0 && b.y >= 36 && b.x + b.w <= w && b.y + b.h <= h);
                    assert(b.x + b.w < x*w || b.x > (x+.25f)*w);
                }
            }
        }
    }
    assert(!place(320, 240, 40, 10, 240, 24).w);
}
