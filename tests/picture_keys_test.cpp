// Standalone: compile this file and src/ttpf.cpp with C++17.
// Pass the main ttdb_ui.ttpf to exercise the decoder. Optional arguments after
// it are partial UI layers to reject before loading the main store (#308).
#include "../src/preview_store.h"
#include "../src/extra_picture_keys.h"
#include "../src/ttpf.h"
#include <cassert>
#include <cstdio>

namespace catalog {
#include "../src/weapons_catalog.inc"
}

using namespace picture_keys;

template<size_t N>
void check(const Binding (&table)[N], bool icons, bool square = false) {
    uint64_t last = 0;
    for (auto b : table) {
        assert(b.row > last && b.texture);
        assert(lookup(table, b.row) == b.texture);
        last = b.row;
        if (!ttpf::isOpen()) continue;
        std::string why;
        ttpf::Picture pic;
        const bool ok = ttpf::decode(b.texture, &pic, 1, &why);
        if (!ok) std::fprintf(stderr, "%016llX: %s\n", (unsigned long long)b.texture, why.c_str());
        assert(ok && pic.width > 0 && pic.height > 0);
        assert(pic.bgra.size() == size_t(pic.width) * pic.height);
        assert(std::any_of(pic.bgra.begin(), pic.bgra.end(), [](uint32_t p) { return p >> 24; }));
        if (square) {
            assert(pic.width == pic.height);
        } else if (icons) {
            assert(std::any_of(pic.bgra.begin(), pic.bgra.end(), [](uint32_t p) { return !(p >> 24); }));
        } else {
            assert(pic.width == 2 * pic.height);
        }
    }
    assert(!lookup(table, 0) && !lookup(table, UINT64_MAX));
}

void checkStoreOrder() {
    const std::wstring main = LR"(G:\Game\data\ttdb\ui\ttdb_ui.ttpf)";
    const std::wstring patch = LR"(G:\Game\pack\core_restofworld\data\ttdb\ui\ttdb_ui.ttpf)";
    std::vector<std::wstring> visited;
    auto accept = [&](const std::wstring& file) {
        visited.push_back(file);
        return file == patch || file == main;
    };
    assert(vpreview::storeUnder(L"G:/Game/pack/core_restofworld/", accept) == main);
    assert(visited.size() == 1);
    assert(vpreview::storeUnder(LR"(G:\Game\PACK\core_restofworld001\data\ttdb\ui)", accept) == main);
    assert(visited.size() == 2);
    assert(vpreview::storeUnder(LR"(G:\Game\bin)", accept) == main);
    assert(vpreview::storeUnder(LR"(G:\Game\pack\core_restofworld)", [&](const auto& file) { return file == patch; }) == patch);
    assert(vpreview::storeUnder(LR"(G:\Missing)", [](const auto&) { return false; }).empty());
}

int main(int argc, char** argv) {
    checkStoreOrder();
    if (argc > 1) {
        std::string path = argv[1], why;
        const uint64_t missing = ttpf::name64("GRID_SML_L_VEH_WHEELCHAIR");
        const uint64_t known = ttpf::name64("GRID_SML_L_VEH_EMERUS");
        for (int i = 2; i < argc; ++i) {
            const std::string layer = argv[i];
            assert(!ttpf::open(std::wstring(layer.begin(), layer.end()), &why, {missing, known}));
            assert(!ttpf::isOpen() && why == "no matching preview textures in this UI layer");
        }
        // The first row can lack a picture even when the selected store is correct.
        if (!ttpf::open(std::wstring(path.begin(), path.end()), &why, {missing, known})) {
            std::fprintf(stderr, "%s\n", why.c_str());
            return 1;
        }
    }
    check(animals, false);
    check(weapons, true);
    check(items, true);
    check(props, true);
    check(vehicleParts, false, true);
    check(styles, false, true);
    check(tattoos, false, true);
    check(categoryIcons, true);
    check(wildlife, false);
    for (const auto& b : styles) {
        assert(!lookup(categoryIcons, b.row));
        assert(!lookup(tattoos, b.row));
    }
    for (const auto& b : wildlife) assert(!lookup(items, b.row));
    assert(lookup(vehicleParts, 0x008DAB45u));
    assert(!lookup(vehicleParts, 0));
    assert(lookup(animals, ttpf::name64("crb_peafowl_indian_m_00")) == 0xA5EDEC9EDF9324A3ull);
    for (const auto& row : catalog::kVariants)
        assert(lookup(weapons, row.base));  // shared icon, never a guessed variant image
    if (ttpf::isOpen()) {
        ttpf::Picture pic;
        std::string why;
        assert(ttpf::decode(ttpf::name64("GRID_SML_L_VEH_FLAMINGO"), &pic, 1, &why));
        assert(pic.width == 512 && pic.height == 256);
    }
    const auto gator = ttpf::name64("GRID_SML_L_ANML_ALLIGATOR_AMERICAN");
    assert(lookup(animals, ttpf::name64("crr_alligator_american_m_00")) == gator);
    assert(lookup(animals, ttpf::name64("crr_alligator_american_m_01")) == gator);
    assert(!lookup(animals, ttpf::name64("prop_am_basketball_01a")));
    assert(lookup(props, ttpf::name64("prop_am_basketball_01a")));
    assert(!lookup(props, ttpf::name64("prop_am_tennis_ball_01a")));
}
