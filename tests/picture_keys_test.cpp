// Picture cards for animals, weapons, items and props (src/picture_keys.h, 0.14.2: afkarxyz's #151; their test, without
// the store-order part: #371's vpreview_store.h finds the store now, tests/vpreview_store_test.cpp).
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\picture_keys_test.cpp src\ttpf.cpp /Fe:build\picture_keys_test.exe
// Run with the game's data\ttdb\ui\ttdb_ui.ttpf as the argument (or KEROSENE_SIM_TTPF set) to decode every picture too.
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS  // getenv, for KEROSENE_SIM_TTPF
#endif
#include "../src/extra_picture_keys.h"
#include "../src/catalog_art.h"
#include "../src/treasure_series.h"
#include "../src/catalog_cards.h"
#include <set>
#include "../src/ttpf.h"
#include "../src/vehicle_art.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#ifndef _MSC_VER
#include <filesystem>
#endif
#include <string>

namespace catalog {
#include "../src/weapons_catalog.inc"
}

using namespace picture_keys;
static int g_fail = 0, g_pass = 0;
#define CHECK(c, ...) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// Sorted, unique, every row found by lookup; with the store open, every picture decodes: a photo (2:1, animals) or
// inventory art (transparent somewhere), or a square part/style photo.
template <size_t N>
void check(const char* what, const Binding (&table)[N], bool icons, bool square = false) {
    uint64_t last = 0;
    int decoded = 0;
    for (const Binding& b : table) {
        CHECK(b.row > last && b.texture, "%s: %016llX sorted and with a picture", what, (unsigned long long)b.row);
        CHECK(lookup(table, b.row) == b.texture, "%s: %016llX found", what, (unsigned long long)b.row);
        last = b.row;
        if (!ttpf::isOpen()) continue;
        std::string why;
        ttpf::Picture pic;
        const bool ok = ttpf::decode(b.texture, &pic, 1, &why) && pic.width > 0 && pic.height > 0 &&
                        pic.bgra.size() == size_t(pic.width) * size_t(pic.height);
        CHECK(ok, "%s: %016llX decodes (%s)", what, (unsigned long long)b.texture, why.c_str());
        if (!ok) continue;
        ++decoded;
        CHECK(std::any_of(pic.bgra.begin(), pic.bgra.end(), [](uint32_t p) { return (p >> 24) != 0; }), "%s: %016llX not empty", what,
              (unsigned long long)b.texture);
        if (square)
            CHECK(pic.width == pic.height, "%s: %016llX is square", what, (unsigned long long)b.texture);
        else if (icons)
            CHECK(std::any_of(pic.bgra.begin(), pic.bgra.end(), [](uint32_t p) { return (p >> 24) == 0; }), "%s: %016llX is transparent art",
                  what, (unsigned long long)b.texture);
        else
            CHECK(pic.width == 2 * pic.height, "%s: %016llX is a 2:1 photo (%dx%d)", what, (unsigned long long)b.texture, pic.width, pic.height);
    }
    CHECK(!lookup(table, 0) && !lookup(table, UINT64_MAX), "%s: 0 and all-ones find nothing", what);
    std::printf("%s: %zu rows%s\n", what, N, ttpf::isOpen() ? (", " + std::to_string(decoded) + " decoded").c_str() : "");
}

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv) {
    const wchar_t* store = argc > 1 ? argv[1] : _wgetenv(L"KEROSENE_SIM_TTPF");
#else
int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : std::getenv("KEROSENE_SIM_TTPF");
    const auto wide = std::filesystem::u8path(path ? path : "").wstring();
    const auto* store = wide.c_str();
#endif
    if (store && *store) {
        std::string why;
        if (!ttpf::open(store, &why)) {
            std::printf("can't open the UI store: %s\n", why.c_str());
            return 1;
        }
    }
    check("animals", animals, false);
    check("weapons", weapons, true);
    check("items", picture_keys::items, true);
    check("props", props, true);
    check("vehicle parts", vehicleParts, false, true);
    check("wardrobe styles", styles, false, true);
    check("tattoos", tattoos, false, true);
    check("category icons", categoryIcons, true);
    check("wildlife", wildlife, false);
    for (const auto& row : styles)
        CHECK(!lookup(tattoos, row.row) && !lookup(categoryIcons, row.row), "style has a single picture");
    for (const auto& row : tattoos)
        CHECK(!lookup(categoryIcons, row.row), "tattoo has a single picture");
    for (const auto& row : wildlife)
        CHECK(!lookup(picture_keys::items, row.row), "species picture does not replace an inventory icon");
    // A variant has its own record, photo and description, even if its base gun also has an icon.
    std::set<uint64_t> images;
    std::set<uint32_t> descriptions;
    auto detail = [](uint32_t id) -> const cards::Details* {
        for (const auto& r : cards::details)
            if (r.id == id) return &r;
        return nullptr;
    };
    for (const auto& row : catalog::kVariants) {
        auto photo = lookup(variantArt, row.mod);
        auto base = detail(row.base), variant = detail(row.mod);
        CHECK(photo && images.insert(photo).second, "variant %08X needs its own picture", row.mod);
        CHECK(base && variant && variant->labels[cards::Description] &&
            variant->labels[cards::Description] != base->labels[cards::Description] &&
            descriptions.insert(variant->labels[cards::Description]).second, "variant %08X description", row.mod);
    }
    CHECK(images.size() == std::size(variantArt), "every variant picture is used");
    uint32_t previous = 0;
    for (const auto& row : cards::details) {
        CHECK(row.id > previous, "catalog detail keys must be strictly increasing for lookup: %08X", row.id);
        previous = row.id;
    }
    // Progress counts entries, not raw model keys or permutations of paint.
    std::set<uint32_t> classes, names, blurbs;
    for (const auto& c : cards::vehicleClasses)
        CHECK(c.label && classes.insert(c.label).second, "unique vehicle class");
    size_t ordinary = 0, other = 0, taxi = 0, variants = 0;
    for (const auto& b : cards::models) {
        if (!b.progress) {
            ++other;
            CHECK(!b.category, "non-Progress model follows trainer categories: %s", b.model);
            continue;
        }
        ++ordinary;
        CHECK(classes.count(b.category) && names.insert(b.progress).second &&
              b.description && blurbs.insert(b.description).second, "progress row %s", b.model);
        CHECK(images.insert(vehicleArt::baseKey(b.model)).second, "one stock picture for %s", b.model);
    }
    for (const auto& kit : cards::versions) {
        if (kit.taxi) ++taxi;
        else ++variants;
    }
    CHECK(taxi == 2 && ordinary + 1 == 277 && other == 51 && classes.count(cards::transportClass) &&
          images.insert(cards::taxiImage).second, "277 standard entries including one taxi, 51 other models");
    CHECK(variants + cards::extraPresets.size() == 37, "37 variants excluding taxi bodies");
    size_t cursor = 0;
    for (size_t i = 0; i < cards::themes.size(); ++i) {
        const auto& theme = cards::themes[i];
        CHECK(theme.first >= 0 && size_t(theme.first) == cursor && theme.count > 0 &&
              cursor + theme.count <= cards::standouts.size(), "standout theme %zu range", i);
        for (int n = 0; n < theme.count && cursor < cards::standouts.size(); ++n, ++cursor) {
            const auto& v = cards::standouts[cursor];
            char setup[32];
            std::snprintf(setup, sizeof setup, "preset=0x%08X", v.preset);
            CHECK(v.theme == int(i) && std::string(v.setup) == setup, "standout theme and spawn preset %s", v.model);
        }
    }
    CHECK(cursor == cards::standouts.size(), "every standout belongs to exactly one theme");
    std::set<uint32_t> packIds;
    for (const auto& row : cards::packs) {
        CHECK(packIds.insert(row.id).second && row.deck >= 0 && size_t(row.deck) < std::size(cards::decks) &&
              detail(row.id), "card %08X has one pack and record", row.id);
    }
    std::set<std::pair<uint64_t,uint32_t>> presets;
    for (const auto& v : cards::standouts) {
        CHECK(v.baseKey == ttpf::name64(v.model) && v.preset && presets.emplace(v.baseKey, v.preset).second &&
              v.theme >= 0 && size_t(v.theme) < cards::themes.size(), "standout %s %s", v.model, v.setup);
        CHECK(v.label && v.description && v.texture && images.insert(v.texture).second, "standout picture %s %s", v.model, v.setup);
    }
    CHECK(cards::standouts.size() == 281 && cards::themes.size() == 25, "281 entries across 25 themes");
    for (const auto& v : cards::standouts)
        CHECK(names.insert(v.label).second && blurbs.insert(v.description).second,
              "unique progress text: %s %s", v.model, v.setup);
    for (const auto& v : cards::extraPresets) {
        CHECK(v.theme < 0 && v.preset && v.baseKey == ttpf::name64(v.model) &&
              presets.emplace(v.baseKey,v.preset).second && v.label && v.description, "non-progress preset %s", v.model);
        if (v.texture) CHECK(images.insert(v.texture).second, "unique variant art for %s", v.model);
    }
    using Source = vehicleArt::Source;
    size_t exact = 0, stock = 0;
    auto checkVehicle = [&](const char* model, uint64_t own) {
        const auto base = vehicleArt::baseKey(model);
        uint64_t selected = 0;
        auto choose = [&](uint64_t id) { selected = id; return true; };
        const auto source = vehicleArt::select(model,own,true,choose);
        CHECK(selected == (own ? own : base) && source == (own ? Source::Exact : Source::Base),
              "variant image priority %s",model);
        CHECK(vehicleArt::select(model,own,true,[&](uint64_t id){ return id == base; }) == Source::Base,
              "only the matching stock model may substitute for %s",model);
        CHECK(vehicleArt::select(model,own,true,[](uint64_t){ return false; }) == Source::None,
              "no vehicle panel without a picture: %s",model);
        if (store && *store) CHECK(ttpf::has(selected),"vehicle photo exists: %s",model);
        images.insert(selected);
    };
    for (const auto& kit : cards::versions) {
        checkVehicle(kit.model,kit.texture);
        if (kit.taxi) {
            CHECK(kit.description && kit.label && (std::string(kit.model) == "minivan" ? !kit.texture :
                  std::string(kit.model) == "stanierg2" && kit.texture == cards::taxiImage),
                  "taxi label, description and photo match %s",kit.model);
        } else if (kit.texture) ++exact;
        else ++stock;
    }
    for (const auto& v : cards::extraPresets) {
        checkVehicle(v.model,v.texture);
        if (v.texture) ++exact;
        else ++stock;
    }
    CHECK(exact == 2 && stock == 35, "37 specials use two kit photos and 35 stock references");
    if (store && *store) {
        size_t withPhoto = 0;
        for (const auto& b : cards::models) if (!b.progress) {
            const auto result = vehicleArt::select(b.model,0,false,[](uint64_t key) { return ttpf::has(key); });
            if (result == Source::Exact) { ++withPhoto; images.insert(vehicleArt::baseKey(b.model)); }
            CHECK((result == Source::Exact) == (std::string(b.model) == "bison4" ||
                  std::string(b.model) == "inflatableflamingo"),"other model %s",b.model);
        }
        CHECK(withPhoto==2,"two other models with art, 49 without panels");
    }
    auto art = [&](const auto& rows) {
        for (const auto& row : rows)
            CHECK(lookup(rows,row.row) == row.texture && row.texture && images.insert(row.texture).second,
                  "unique art for %016llX", (unsigned long long)row.row);
    };
    art(weaponArt);
    art(collectibleArt);
    art(toolArt);
    std::set<uint32_t> treasures;
    for (const auto* series : {&treasure::doubloons, &treasure::meteorites}) {
        for (int i=0; i<series->count; ++i) {
            const auto id=series->ids[i];
            int ordinal=0;
            CHECK(treasures.insert(id).second && treasure::series(id,&ordinal)==series && ordinal==i+1 &&
                  !packIds.count(id), "unique treasure ID and number %08X", id);
        }
    }
    CHECK(treasures.size()==21 && !treasure::series(0), "8 doubloons, 13 meteorites");
    const auto photo = [](uint32_t id) { return lookup(collectibleArt, id); };
    CHECK(treasure::series(treasure::doubloons.cover)==&treasure::doubloons &&
          treasure::coverTexture(treasure::doubloons, photo)==0x70F4FBDFF945F7D1ull, "gold coin cover");
    CHECK(!treasure::coverTexture(treasure::meteorites, [](uint32_t) { return 0ull; }), "no unrelated art on an empty series");
    CHECK(treasure::coverTexture(treasure::meteorites, [](uint32_t id) {
        return id==treasure::rocks[11] ? 123ull : 0ull;
    })==123ull, "series can use a later member without changing its item ID");
    CHECK(!lookup(weaponArt,0xEC26DA4Au) && lookup(weapons,0xEC26DA4Au) &&
        lookup(weapons,0xEC26DA4Au)!=lookup(variantArt,0x02679E44u), "the two knives have distinct pictures");
    if (store && *store) for (const auto id : images) {
        ttpf::Picture pic;
        std::string why;
        CHECK(ttpf::decode(id, &pic, 1, &why) &&
              std::any_of(pic.bgra.begin(), pic.bgra.end(), [](uint32_t p){ return (p >> 24) != 0; }),
              "catalog art %016llX decodes and is visible", (unsigned long long)id);
    }
    CHECK(lookup(animals, ttpf::name64("crb_peafowl_indian_m_00")) == 0xA5EDEC9EDF9324A3ull, "Indian Peafowl");
    const uint64_t gator = ttpf::name64("GRID_SML_L_ANML_ALLIGATOR_AMERICAN");
    CHECK(lookup(animals, ttpf::name64("crr_alligator_american_m_00")) == gator &&
          lookup(animals, ttpf::name64("crr_alligator_american_m_01")) == gator, "both alligators share the species' picture");
    CHECK(!lookup(animals, ttpf::name64("prop_am_basketball_01a")) && lookup(props, ttpf::name64("prop_am_basketball_01a")),
          "a prop is a prop, not an animal");
    CHECK(!lookup(props, ttpf::name64("prop_am_tennis_ball_01a")), "a prop with no picture finds none");
    if (ttpf::isOpen()) {
        ttpf::Picture pic;
        std::string why;
        CHECK(ttpf::decode(ttpf::name64("GRID_SML_L_VEH_FLAMINGO"), &pic, 1, &why) && pic.width == 512 && pic.height == 256,
              "the Inflatable Flamingo's picture (vpreview.cpp kNames)");
    }
    std::printf("picture_keys_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
