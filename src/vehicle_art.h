#pragma once
#include <cstdint>
#include <string>
#include <utility>

// Include after the texture reader. Both the menu and the store tests resolve
// the exact same base-model images, including the four nonstandard IDs.
namespace vehicleArt {
// The game's picture names that aren't GRID_SML_L_VEH_<MODEL> (research/vehicles/PICTURES.md): spelled with an
// underscore, or only as one of the model's presets.
inline constexpr std::pair<const char*, const char*> kNames[] = {
    {"cometretro", "GRID_SML_L_VEH_COMET_RETRO"},
    {"italirsx", "GRID_SML_L_VEH_ITALI_RSX"},
    {"wymankitcar", "GRID_SML_L_VEH_WYMAN_KITCAR"},
    {"216cstreamer", "GRID_SML_L_VEH_216C_STREAMER"},
    {"coastguard", "GRID_SML_L_VEH_COASTGUARD_POLICE"},
    {"digger", "GRID_SML_L_VEH_DIGGER_BUCKET"},
    {"taco", "GRID_SML_L_VEH_TACO_TRUCK"},
    {"inflatableflamingo", "GRID_SML_L_VEH_FLAMINGO"},  // afkarxyz, #151
};
inline std::string textureName(const std::string& model) {
    for (const auto& [m, n] : kNames)
        if (model == m) return n;
    std::string up = "GRID_SML_L_VEH_";
    for (char c : model) up += char(c >= 'a' && c <= 'z' ? c - 32 : c);
    return up;
}

inline uint64_t baseKey(const std::string& entry) {
    // The stock studio images have their own store IDs. The EXCON, CMP
    // and UNIQUE pictures belong exclusively to named standout presets.
    if (entry=="comet7") return 0x3B7D228373F31F84ull;
    if (entry=="gauntlet5") return 0x590FD14E6E4E7A24ull;
    if (entry=="tulip2") return 0xA255C1A9D806399Bull;
    if (entry=="baller8") return 0x1F5260669AE1CBB8ull;
    return ttpf::name64(textureName(entry));
}
// A queued image counts as selected. Never flash the stock picture while the
// requested livery is still loading. The caller draws only a finished texture.
enum class Source { None, Exact, Base };
template<class Request>
Source select(const std::string& model, uint64_t exact, bool variant, Request request) {
    if (exact && request(exact)) return Source::Exact;
    if (model.empty()) return Source::None;
    const auto key = baseKey(model);
    if (!key || key == exact || !request(key)) return Source::None;
    return variant ? Source::Base : Source::Exact;
}
} // namespace vehicleArt
