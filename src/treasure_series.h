#pragma once
#include <cstdint>
#include <initializer_list>

// These are inventory IDs, not world pickup locations. The order is the
// permanent number in the menu, independent of the locale and ownership.
namespace treasure {
struct Series {
    uint32_t name;
    uint32_t hint;
    const uint32_t* ids;
    int count;
    int numbered;  // generic entries come first, named varieties follow
    const char* icon;
    uint32_t cover;  // preferred member's studio photo, never the grant ID
};
inline constexpr uint32_t coins[] = {
    0xC20B6692, 0xFCEACA6E, 0x9C8C62B3,
    0xEAD810EE, 0x104BDBD5, 0x1C9DF479, 0x48EFCD1C, 0x35F3A724
};
inline constexpr uint32_t rocks[] = {
    0x11FC3A9D, 0x328E0CEA, 0x37F297A7, 0x3999F575, 0x45E33394,
    0x737FF884, 0x8CCF7914, 0xACEBF38C, 0xB7E806A8, 0xEF0585CE,
    0x7DA0A3DF, 0xC200A887, 0x8D711E9E
};
inline constexpr Series doubloons{0xFCEACA6E, 0x579C84E4, coins, 8, 3, "blip_ambient_collectible_doubloons.png", 0xEAD810EE};
inline constexpr Series meteorites{0x739DD2F2, 0xD0C10FA2, rocks, 13, 10, "blip_ambient_collectible_meteorite.png", 0};

// Series links may borrow a member's photo. Individual rows always use their own ID.
template<class Lookup>
inline uint64_t coverTexture(const Series& group, Lookup photo) {
    if (group.cover)
        if (auto key = photo(group.cover)) return key;
    for (int i = 0; i < group.count; ++i)
        if (auto key = photo(group.ids[i])) return key;
    return 0;
}
inline const Series* series(uint32_t id, int* ordinal=nullptr) {
    for (const Series* group : {&doubloons, &meteorites})
        for (int i=0; i<group->count; ++i)
            if (group->ids[i]==id) {
                if (ordinal) *ordinal=i+1;
                return group;
            }
    return nullptr;
}
} // namespace treasure
