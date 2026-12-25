#pragma once
// Kerosene Body Shape - Garment Inspection, Skin-Under-Garment Tucking & Per-Garment Overrides
// Pure C++17 (no game headers required) so it can be unit-tested standalone and included by bodyshape.cpp.
//
// Bone tables & category rules verified against HeavyWeight.asi v0.27.3 (GTA VI 1.0.2.1):
//   - Skin tuck table: 37 BM_*/SEC_* bones across 4 zones (0=belly/under, 1=chest, 2=butt, 3=arms)
//   - Hip puff table: 9 GM_L01_* pelvis/thigh bones
//   - Belly weight rule: _C_ Spine0/1/2 front=1.0, sides=0.4; Pelvis front=0.7; Spine3 front=0.4
//   - Garment INI format: <key>.<drawable_name>=<percent> for size, belly, under, chest, butt, arms, hips, love.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace bs_garments {

// Garment slot classification bits
enum SlotBits : uint32_t {
    SLOT_NONE  = 0,
    SLOT_UPPER = 1u << 0,   // tops, shirts, hoodies, tanktops
    SLOT_OUTER = 1u << 1,   // jackets, coats, overshirts, gm_u02_*
    SLOT_LOWER = 1u << 2,   // pants, shorts, jeans, leggings, gm_l01_*
    SLOT_DRESS = 1u << 3,   // dresses, skirts, towels, jumpsuits
    SLOT_BRA       = 1u << 4,   // bras, lingerie, bikinis, gm_bra_*
    SLOT_SWIM      = 1u << 5,   // one-piece swimsuits
    SLOT_ACCESSORY = 1u << 6,   // necklaces, pendants, chains, ties, scarves, belts, holsters, straps, bags, bracelets, watches
};

// Garment fit-cut tiers parsed from GTA VI drawable tokens
enum FitCut : uint8_t {
    FIT_REGULAR     = 0,
    FIT_COMPRESSION = 1, // _compression_, leggings, swimsuit, bodysuit, bikini
    FIT_SLIM        = 2, // _slim_, dressmini, dresscocktail, skirtpencil
    FIT_LOOSE       = 3, // _loose_, oversized, baggy, hoodie
};

inline float fitSizeMult(FitCut fc) {
    switch (fc) {
        case FIT_COMPRESSION: return 1.20f;
        case FIT_SLIM:        return 1.10f;
        case FIT_LOOSE:       return 0.82f;
        default:              return 1.00f;
    }
}

inline float fitTuckMult(FitCut fc) {
    switch (fc) {
        case FIT_COMPRESSION: return 1.15f;
        case FIT_SLIM:        return 1.08f;
        case FIT_LOOSE:       return 0.85f;
        default:              return 1.00f;
    }
}

inline float fitClearanceMeters(FitCut fc) {
    switch (fc) {
        case FIT_COMPRESSION: return +0.006f;  // +0.6 cm tight fabric safety margin
        case FIT_SLIM:        return +0.0035f;
        case FIT_LOOSE:       return -0.003f;  // avoid tent-ballooning baggy clothes
        default:              return 0.f;
    }
}

inline float fitClosedLoopRatio(FitCut fc) {
    switch (fc) {
        case FIT_COMPRESSION: return 0.96f;
        case FIT_SLIM:        return 0.94f;
        case FIT_LOOSE:       return 0.88f;
        default:              return 0.92f;
    }
}

// Skin tuck zones (matching HeavyWeight table 0x180068d50)
enum TuckZone : int {
    TZ_UNDER = 0,  // belly / stomach / waist skin
    TZ_CHEST = 1,  // breast skin
    TZ_BUTT  = 2,  // butt / pelvis / upper thigh skin
    TZ_ARMS  = 3,  // upper arm / deltoid skin under sleeves
    TZ_COUNT = 4
};

struct TuckBoneDef {
    const char* name;
    int zone;
    float weight;
};

// Expanded skin tuck table (62 bones: covers chest, belly, back, butt, hips, thighs, deltoids, arms; strictly 0% when uncovered/naked!)
constexpr TuckBoneDef kTuckBones[] = {
    // Zone 0: belly / waist / back (17 bones)
    {"bm_stomach",             TZ_UNDER, 1.0f},
    {"bm_stomach_low",         TZ_UNDER, 1.0f},
    {"bm_stomach_l_low",       TZ_UNDER, 1.0f},
    {"bm_stomach_r_low",       TZ_UNDER, 1.0f},
    {"bm_stomachupper",        TZ_UNDER, 0.8f},
    {"bm_pelvisfront",         TZ_UNDER, 0.8f},
    {"bm_l_spine1",            TZ_UNDER, 0.5f},
    {"bm_r_spine1",            TZ_UNDER, 0.5f},
    {"bm_l_spine0",            TZ_UNDER, 0.5f},
    {"bm_r_spine0",            TZ_UNDER, 0.5f},
    {"bm_rearspine0",          TZ_UNDER, 0.9f},
    {"bm_l_rearspine0",        TZ_UNDER, 0.85f},
    {"bm_r_rearspine0",        TZ_UNDER, 0.85f},
    {"bm_rearspine1",          TZ_UNDER, 1.0f},
    {"bm_rearspine2",          TZ_UNDER, 1.0f},
    {"bm_rearspine3",          TZ_UNDER, 0.9f},
    {"bm_rearspine4",          TZ_UNDER, 0.7f},
    // Zone 1: chest / breasts / pectorals (10 bones)
    {"bm_l_breast",            TZ_CHEST, 1.0f},
    {"bm_r_breast",            TZ_CHEST, 1.0f},
    {"sec_l_mid_breast",       TZ_CHEST, 1.0f},
    {"sec_r_mid_breast",       TZ_CHEST, 1.0f},
    {"sec_l_full_breast",      TZ_CHEST, 0.95f},
    {"sec_r_full_breast",      TZ_CHEST, 0.95f},
    {"bm_l_pectoralis",        TZ_CHEST, 0.9f},
    {"bm_r_pectoralis",        TZ_CHEST, 0.9f},
    {"bm_l_pectoralislo",      TZ_CHEST, 0.9f},
    {"bm_r_pectoralislo",      TZ_CHEST, 0.9f},
    // Zone 2: butt / hips / upper thighs (17 bones)
    {"bm_l_butt",              TZ_BUTT,  1.0f},
    {"bm_r_butt",              TZ_BUTT,  1.0f},
    {"bm_pelvisrear",          TZ_BUTT,  1.0f},
    {"bm_l_pelvis",            TZ_BUTT,  0.5f},
    {"bm_r_pelvis",            TZ_BUTT,  0.5f},
    {"bm_l_thigh",             TZ_BUTT,  0.5f},
    {"bm_r_thigh",             TZ_BUTT,  0.5f},
    {"mh_l_butt",              TZ_BUTT,  0.95f},
    {"mh_r_butt",              TZ_BUTT,  0.95f},
    {"mh_l_hipside",           TZ_BUTT,  0.85f},
    {"mh_r_hipside",           TZ_BUTT,  0.85f},
    {"mh_l_hipfront",          TZ_BUTT,  0.75f},
    {"mh_r_hipfront",          TZ_BUTT,  0.75f},
    {"bm_l_quadriceps",        TZ_BUTT,  0.65f},
    {"bm_r_quadriceps",        TZ_BUTT,  0.65f},
    {"bm_l_hamstrings",        TZ_BUTT,  0.65f},
    {"bm_r_hamstrings",        TZ_BUTT,  0.65f},
    // Zone 3: arms / deltoids (18 bones)
    {"bm_l_upperarm",          TZ_ARMS,  1.0f},
    {"bm_l_upperarmlo",        TZ_ARMS,  1.0f},
    {"bm_l_bicep",             TZ_ARMS,  1.0f},
    {"bm_l_tricep",            TZ_ARMS,  1.0f},
    {"bm_l_deltoid",           TZ_ARMS,  0.95f},
    {"bm_l_deltoidmid",        TZ_ARMS,  1.0f},
    {"bm_l_deltoidfront",      TZ_ARMS,  1.0f},
    {"bm_l_deltoidback",       TZ_ARMS,  1.0f},
    {"bm_l_deltoiddefinition", TZ_ARMS,  1.0f},
    {"bm_r_upperarm",          TZ_ARMS,  1.0f},
    {"bm_r_upperarmlo",        TZ_ARMS,  1.0f},
    {"bm_r_bicep",             TZ_ARMS,  1.0f},
    {"bm_r_tricep",            TZ_ARMS,  1.0f},
    {"bm_r_deltoid",           TZ_ARMS,  0.95f},
    {"bm_r_deltoidmid",        TZ_ARMS,  1.0f},
    {"bm_r_deltoidfront",      TZ_ARMS,  1.0f},
    {"bm_r_deltoidback",       TZ_ARMS,  1.0f},
    {"bm_r_deltoiddefinition", TZ_ARMS,  1.0f},
};
constexpr int kTuckBoneCount = int(sizeof(kTuckBones) / sizeof(kTuckBones[0]));

struct WeightBoneDef {
    const char* name;
    float weight;
};

// Verified 9-bone hip-puff reduction table (0x18006dd50)
constexpr WeightBoneDef kHipPuffBones[] = {
    {"gm_l01_c_pelvis_lb",     1.0f},
    {"gm_l01_c_pelvis_rb",     1.0f},
    {"gm_l01_c_pelvis_l",      0.8f},
    {"gm_l01_c_pelvis_r",      0.8f},
    {"gm_l01_c_pelvis_cb",     0.5f},
    {"gm_l01_l_thighbutt_cb",  0.7f},
    {"gm_l01_r_thighbutt_cb",  0.7f},
    {"gm_l01_l_thigh01_o",     0.5f},
    {"gm_l01_r_thigh01_o",     0.5f},
};
constexpr int kHipPuffBoneCount = int(sizeof(kHipPuffBones) / sizeof(kHipPuffBones[0]));

inline std::string toLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

inline std::string trimAscii(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline float clampf(float v, float lo, float hi) {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

// Back-worn gear: backpack, duffel, parachute/chute, satchel, quiver, harness, sling, bandolier,
// crossbody, gymbag, messengerbag, tote, and any "_bag_" or trailing "bag" drawable.
// "baggy" never matches: it ends in "gy", not "bag", and has no "_bag_" token.
inline bool isBackGearDrawable(const std::string& n) {
    return n.find("backpack") != std::string::npos || n.find("duffel") != std::string::npos ||
           n.find("parachute") != std::string::npos || n.find("chute") != std::string::npos ||
           n.find("satchel") != std::string::npos || n.find("quiver") != std::string::npos ||
           n.find("harness") != std::string::npos || n.find("sling") != std::string::npos ||
           n.find("bandolier") != std::string::npos || n.find("crossbody") != std::string::npos ||
           n.find("gymbag") != std::string::npos || n.find("messengerbag") != std::string::npos ||
           n.find("tote") != std::string::npos || n.find("_bag_") != std::string::npos ||
           (n.size() >= 3 && n.compare(n.size() - 3, 3, "bag") == 0);
}

// Waist-worn gear: belt, holster, pouch, fannypack, sheath, canteen, flask, walkie.
inline bool isWaistGearDrawable(const std::string& n) {
    return n.find("belt") != std::string::npos || n.find("holster") != std::string::npos ||
           n.find("pouch") != std::string::npos || n.find("fannypack") != std::string::npos ||
           n.find("sheath") != std::string::npos || n.find("canteen") != std::string::npos ||
           n.find("flask") != std::string::npos || n.find("walkie") != std::string::npos;
}

// Per-garment override fields (percent), matching HeavyWeight garments.ini format 100%.
enum OverrideMask : uint8_t {
    OV_SIZE  = 1u << 0,
    OV_BELLY = 1u << 1,
    OV_UNDER = 1u << 2,
    OV_CHEST = 1u << 3,
    OV_BUTT  = 1u << 4,
    OV_ARMS  = 1u << 5,
    OV_HIPS  = 1u << 6,
    OV_LOVE  = 1u << 7,
};

struct GarmentTuning {
    float size  = 0.f;   // 0..40%: garment morph inflation all over
    float belly = 0.f;   // 0..40%: extra front belly room
    float under = 0.f;   // 0..60%: belly skin tuck under garment
    float chest = 0.f;   // 0..60%: breast skin tuck under garment
    float butt  = 0.f;   // 0..60%: butt/hip skin tuck under garment
    float arms  = 0.f;   // 0..60%: upper arm skin tuck under sleeves
    float hips  = 0.f;   // 0..60%: hip-puff reduction on gm_l01 pelvis/thigh
    float love  = 0.f;   // 0..60%: love_handles control attenuation while worn
    uint8_t mask = 0;

    bool has(uint8_t bit) const { return (mask & bit) != 0; }
    void setField(uint8_t bit, float& dst, float val, float hi) {
        dst = clampf(val, 0.f, hi);
        mask |= bit;
    }
    void clearField(uint8_t bit, float& dst) {
        dst = 0.f;
        mask &= uint8_t(~bit);
    }
};

struct GarmentClassInfo {
    uint32_t slots = SLOT_NONE;
    bool covBelly = false;
    bool covChest = false;
    bool covButt  = false;
    bool covArms  = false;
    bool sleeveless = false;
    bool tightDressOrSkirt = false;
    FitCut fitCut = FIT_REGULAR;
    bool isCulledInner = false; // _cull_00 / _cull_ inner top under jacket/overshirt
    bool isOpenFront   = false; // _o_ / _o_oc_ / _o_hl_ open jacket or overshirt
    bool isTightBottom = false; // tight pants/jeans/leggings/dress/skirt/swimsuit (damps butt/thigh bounce)
    bool isAccessory   = false; // necklace/chain/pendant/tie/scarf/belt/holster/strap/bag/watch/bracelet
    bool isBackGear    = false; // backpack/duffel/parachute/satchel/harness/sling/bandolier/crossbody/gymbag/messengerbag/tote/bag
    bool isWaistGear   = false; // belt/holster/pouch/fannypack/sheath/canteen/flask/walkie
    const char* label = "Garment";
};

inline std::string stripStoryPrefix(const std::string& lowerName) {
    // Strip prefixes like "player_story000_00_" or "player_story001_00_"
    if (lowerName.compare(0, 12, "player_story") == 0) {
        const size_t p1 = lowerName.find('_', 12);
        if (p1 != std::string::npos) {
            const size_t p2 = lowerName.find('_', p1 + 1);
            if (p2 != std::string::npos && p2 + 1 < lowerName.size()) return lowerName.substr(p2 + 1);
        }
    }
    return lowerName;
}

inline GarmentClassInfo classifyGarmentName(const std::string& rawName, uint32_t hintSlot = SLOT_NONE) {
    GarmentClassInfo ci;
    ci.slots = hintSlot;
    const std::string n = stripStoryPrefix(toLowerAscii(rawName));
    auto starts = [&](const char* p) { return n.compare(0, std::strlen(p), p) == 0; };
    auto has = [&](const char* p) { return n.find(p) != std::string::npos; };

    ci.isCulledInner = has("_cull_") || (n.size() >= 5 && n.compare(n.size() - 5, 5, "_cull") == 0);
    ci.isOpenFront   = has("_o_") || has("_o_oc_") || has("_o_hl_") || has("openfront");
    if (has("_compression_") || starts("leggings") || starts("swimsuit") || starts("onepiece") ||
        starts("bodysuit") || starts("bikini") || starts("corset") || starts("bra")) {
        ci.fitCut = FIT_COMPRESSION;
    } else if (has("_slim_") || has("dressmini") || has("dresscocktail") || has("skirtpencil") || has("skinny")) {
        ci.fitCut = FIT_SLIM;
    } else if (has("_loose_") || has("oversized") || has("baggy") || starts("hoodie") || starts("sweatshirt") || starts("coat")) {
        ci.fitCut = FIT_LOOSE;
    } else {
        ci.fitCut = FIT_REGULAR;
    }

    if (starts("dress") || starts("shirtdress") || starts("costume") || starts("jumpsuit") || starts("romper") || starts("overalls")) {
        ci.slots |= SLOT_DRESS | SLOT_UPPER | SLOT_LOWER;
        ci.covBelly = ci.covChest = ci.covButt = true;
        ci.sleeveless = has("strapless") || has("halter") || has("mini") || has("cocktail") || has("tank") || has("slip");
        ci.covArms = !ci.sleeveless;
        ci.tightDressOrSkirt = true;
        ci.isTightBottom = (ci.fitCut != FIT_LOOSE);
        ci.label = "Dress";
    } else if (starts("skirt")) {
        ci.slots |= SLOT_DRESS | SLOT_LOWER;
        ci.covBelly = ci.covButt = true;
        ci.tightDressOrSkirt = true;
        ci.isTightBottom = (ci.fitCut != FIT_LOOSE);
        ci.label = "Skirt";
    } else if (starts("towel")) {
        ci.slots |= SLOT_DRESS | SLOT_LOWER;
        ci.covBelly = ci.covButt = true;
        ci.tightDressOrSkirt = true;
        ci.label = "Towel";
    } else if (starts("swimsuit") || starts("onepiece")) {
        ci.slots |= SLOT_SWIM | SLOT_UPPER | SLOT_LOWER | SLOT_BRA;
        ci.covBelly = ci.covChest = ci.covButt = true;
        ci.isTightBottom = true;
        ci.label = "Swimsuit";
    } else if (starts("bra") || starts("lingerie") || starts("corset") || starts("bikini")) {
        ci.slots |= SLOT_BRA;
        ci.covChest = true;
        ci.label = "Bra/Lingerie";
    } else if (starts("pants") || starts("shorts") || starts("jeans") || starts("leggings") || starts("trousers") ||
               starts("trunks") || starts("undies") || starts("panties") || starts("briefs") || starts("boxers") || starts("basebottoms")) {
        ci.slots |= SLOT_LOWER;
        ci.covButt = true;
        ci.covBelly = !starts("undies") && !starts("panties") && !starts("briefs") && !starts("boxers");
        const bool snugType = starts("leggings") || starts("pantsjeans") || starts("pantsdress") || starts("pantstrack") || starts("jeans");
        ci.isTightBottom = (ci.fitCut == FIT_COMPRESSION || ci.fitCut == FIT_SLIM || (snugType && ci.fitCut != FIT_LOOSE));
        ci.label = "Bottom";
    } else if (starts("jacket") || starts("coat") || starts("blazer") || starts("cardigan") || starts("overshirt") || starts("gilet")) {
        ci.slots |= SLOT_OUTER | SLOT_UPPER;
        ci.covBelly = ci.covChest = true;
        ci.sleeveless = starts("gilet") || has("sleeveless");
        ci.covArms = !ci.sleeveless;
        ci.label = "Outer";
    } else if (starts("tanktop") || starts("vest") || starts("crop") || starts("camisole") || starts("tube") || starts("halter")) {
        ci.slots |= SLOT_UPPER;
        ci.covBelly = ci.covChest = true;
        ci.sleeveless = true;
        ci.covArms = false;
        ci.label = "Top (Sleeveless)";
    } else if (starts("tshirt") || starts("shirt") || starts("sweatshirt") || starts("hoodie") || starts("blouse") ||
               starts("sweater") || starts("polo") || starts("top") || starts("basetop")) {
        ci.slots |= SLOT_UPPER;
        ci.covBelly = ci.covChest = true;
        ci.covArms = !has("sleeveless");
        ci.sleeveless = has("sleeveless");
        ci.label = "Top";
    } else if (has("necklace") || has("pendant") || has("choker") || has("necktie") || has("bowtie") ||
               has("scarf") || has("holster") || has("strap") || has("backpack") || has("duffel") ||
               has("belt") || has("bracelet") || has("watch") || has("chain") ||
               has("satchel") || has("purse") || has("handbag") || has("crossbody") || has("fannypack") ||
               has("parachute") || has("chute") || has("quiver") || has("sheath") || has("pouch") ||
               has("harness") || has("sling") || has("bandolier") || has("lanyard") || has("badge") ||
               has("platecarrier") || has("kevlar") || has("walkie") || has("canteen") || has("flask") ||
               has("gymbag") || has("duffelbag") || has("messengerbag") || has("tote") ||
               has("_bag_") || (n.size() >= 3 && n.compare(n.size() - 3, 3, "bag") == 0)) {
        ci.slots |= SLOT_ACCESSORY;
        ci.isAccessory = true;
        ci.isBackGear = isBackGearDrawable(n);
        ci.isWaistGear = isWaistGearDrawable(n);
        ci.label = "Accessory";
    } else if (hintSlot & SLOT_BRA) {
        ci.covChest = true;
        ci.label = "Bra/Lingerie";
    } else if (hintSlot & SLOT_OUTER) {
        ci.covBelly = ci.covChest = ci.covArms = true;
        ci.label = "Outer";
    } else if (hintSlot & SLOT_LOWER) {
        ci.covButt = true;
        ci.covBelly = true;
        ci.label = "Bottom";
    } else if (hintSlot & SLOT_UPPER) {
        ci.covBelly = ci.covChest = ci.covArms = true;
        ci.label = "Top";
    }
    return ci;
}

inline float hipPuffWeightOf(const char* boneName) {
    if (!boneName) return 0.f;
    const std::string n = toLowerAscii(boneName);
    for (int i = 0; i < kHipPuffBoneCount; ++i)
        if (n == kHipPuffBones[i].name) return kHipPuffBones[i].weight;
    return 0.f;
}

// Verified belly inflation weight rule from HeavyWeight 0x18000aae0..0x18000ac3c
inline float bellyWeightOf(const char* boneName) {
    if (!boneName) return 0.f;
    const std::string n = toLowerAscii(boneName);
    const size_t cpos = n.find("_c_");
    if (cpos == std::string::npos) return 0.f;
    const char* seg = n.c_str() + cpos + 3;
    const char* suf = std::strchr(seg, '_');
    if (!suf) return 0.f;
    const bool front = (std::strcmp(suf, "_cf") == 0 || std::strcmp(suf, "_lf") == 0 || std::strcmp(suf, "_rf") == 0);
    const bool side  = (std::strcmp(suf, "_l") == 0  || std::strcmp(suf, "_r") == 0);
    if (std::strncmp(seg, "spine0", 6) == 0 || std::strncmp(seg, "spine1", 6) == 0 || std::strncmp(seg, "spine2", 6) == 0) {
        if (front) return 1.0f;
        if (side)  return 0.4f;
        return 0.f;
    }
    if (std::strncmp(seg, "pelvis", 6) == 0) return front ? 0.7f : 0.f;
    if (std::strncmp(seg, "spine3", 6) == 0) return front ? 0.4f : 0.f;
    return 0.f;
}

// Database of per-garment overrides (baseline defaults + user overrides)
class GarmentDB {
public:
    void clear() {
        m_base.clear();
        m_user.clear();
    }

    bool loadFile(const std::wstring& path, bool asUser) {
#if defined(_WIN32)
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") != 0) f = nullptr;
#else
        std::string narrow(path.begin(), path.end());
        FILE* f = std::fopen(narrow.c_str(), "rb");
#endif
        if (!f) return false;
        fseek(f, 0, SEEK_END);
        const long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > 4 * 1024 * 1024) {
            std::fclose(f);
            return false;
        }
        std::string text(size_t(sz), '\0');
        const size_t got = std::fread(&text[0], 1, size_t(sz), f);
        std::fclose(f);
        text.resize(got);
        return parseText(text, asUser);
    }

    bool parseText(const std::string& text, bool asUser) {
        auto& dst = asUser ? m_user : m_base;
        size_t pos = 0;
        int loaded = 0;
        while (pos < text.size()) {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            std::string line = trimAscii(text.substr(pos, nl - pos));
            pos = nl + 1;
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = toLowerAscii(trimAscii(line.substr(0, eq)));
            const std::string valStr = trimAscii(line.substr(eq + 1));
            const float val = std::strtof(valStr.c_str(), nullptr);
            if (!std::isfinite(val)) continue;
            const size_t dot = key.find('.');
            if (dot == std::string::npos || dot == 0 || dot + 1 >= key.size()) continue;
            const std::string field = key.substr(0, dot);
            const std::string name = key.substr(dot + 1);
            GarmentTuning& t = dst[name];
            if      (field == "size")  { t.setField(OV_SIZE,  t.size,  val, 40.f); ++loaded; }
            else if (field == "belly") { t.setField(OV_BELLY, t.belly, val, 40.f); ++loaded; }
            else if (field == "under") { t.setField(OV_UNDER, t.under, val, 60.f); ++loaded; }
            else if (field == "chest") { t.setField(OV_CHEST, t.chest, val, 60.f); ++loaded; }
            else if (field == "butt")  { t.setField(OV_BUTT,  t.butt,  val, 60.f); ++loaded; }
            else if (field == "arms")  { t.setField(OV_ARMS,  t.arms,  val, 60.f); ++loaded; }
            else if (field == "hips")  { t.setField(OV_HIPS,  t.hips,  val, 60.f); ++loaded; }
            else if (field == "love")  { t.setField(OV_LOVE,  t.love,  val, 60.f); ++loaded; }
        }
        return loaded > 0;
    }

    bool saveUserFile(const std::wstring& path) const {
#if defined(_WIN32)
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"wb") != 0) f = nullptr;
#else
        std::string narrow(path.begin(), path.end());
        FILE* f = std::fopen(narrow.c_str(), "wb");
#endif
        if (!f) return false;
        std::fprintf(f, "# Kerosene Body Shape: per-garment anti-clip overrides (percent).\n");
        std::fprintf(f, "# Fields: size, belly (garment expansion); under, chest, butt, arms (skin tuck); hips (hip-puff tame); love (love handles trim).\n");
        for (const auto& kv : m_user) {
            const std::string& n = kv.first;
            const GarmentTuning& t = kv.second;
            auto wr = [&](uint8_t bit, const char* fld, float v) {
                if (t.has(bit)) std::fprintf(f, "%s.%s=%g\n", fld, n.c_str(), double(v));
            };
            wr(OV_SIZE,  "size",  t.size);
            wr(OV_BELLY, "belly", t.belly);
            wr(OV_UNDER, "under", t.under);
            wr(OV_CHEST, "chest", t.chest);
            wr(OV_BUTT,  "butt",  t.butt);
            wr(OV_ARMS,  "arms",  t.arms);
            wr(OV_HIPS,  "hips",  t.hips);
            wr(OV_LOVE,  "love",  t.love);
        }
        std::fclose(f);
        return true;
    }

    // Lookup merged override (user overlays baseline)
    bool lookup(const std::string& rawName, GarmentTuning& out) const {
        out = GarmentTuning{};
        const std::string k = toLowerAscii(rawName);
        bool found = false;
        auto merge = [&](const std::map<std::string, GarmentTuning>& m) {
            auto it = m.find(k);
            if (it == m.end()) return;
            found = true;
            const GarmentTuning& s = it->second;
            if (s.has(OV_SIZE))  out.setField(OV_SIZE,  out.size,  s.size,  40.f);
            if (s.has(OV_BELLY)) out.setField(OV_BELLY, out.belly, s.belly, 40.f);
            if (s.has(OV_UNDER)) out.setField(OV_UNDER, out.under, s.under, 60.f);
            if (s.has(OV_CHEST)) out.setField(OV_CHEST, out.chest, s.chest, 60.f);
            if (s.has(OV_BUTT))  out.setField(OV_BUTT,  out.butt,  s.butt,  60.f);
            if (s.has(OV_ARMS))  out.setField(OV_ARMS,  out.arms,  s.arms,  60.f);
            if (s.has(OV_HIPS))  out.setField(OV_HIPS,  out.hips,  s.hips,  60.f);
            if (s.has(OV_LOVE))  out.setField(OV_LOVE,  out.love,  s.love,  60.f);
        };
        merge(m_base);
        merge(m_user);
        return found;
    }

    void setUserOverride(const std::string& rawName, const GarmentTuning& t) {
        const std::string k = toLowerAscii(rawName);
        if (t.mask == 0) m_user.erase(k);
        else m_user[k] = t;
    }

    void resetUserOverride(const std::string& rawName) {
        m_user.erase(toLowerAscii(rawName));
    }

    size_t baseCount() const { return m_base.size(); }
    size_t userCount() const { return m_user.size(); }

private:
    std::map<std::string, GarmentTuning> m_base;
    std::map<std::string, GarmentTuning> m_user;
};

struct WornGarment {
    std::string name;         // drawable name (e.g. "dressmini_fr1_004")
    uint32_t slots = 0;       // SlotBits
    int subSkelIdx = -1;      // sub-skeleton index if discovered via gm_* bones
    GarmentClassInfo cls;
};

struct ZoneFatLevels {
    float belly = 0.f;  // 0..2.5 (1.0 = 100% fat, 1.9 = 190%, 2.5 = 250%)
    float chest = 0.f;
    float butt  = 0.f;
    float arms  = 0.f;
    float vol   = 0.f;  // 0..2.0 extra volume overflow
};

struct EffectiveFit {
    // Skin tucking fractions (0..0.60, ONLY non-zero when zone is covered by worn clothing!)
    float tuck[TZ_COUNT] = {};
    // Garment morph inflation / shaping (percent 0..40 / 0..60)
    float sizeUpperPct = 0.f;
    float sizeOuterPct = 0.f;
    float sizeLowerPct = 0.f;
    float sizeBraPct   = 0.f;
    float bellyUpperPct = 0.f;
    float bellyOuterPct = 0.f;
    float bellyLowerPct = 0.f;
    float hipPuffTamePct = 0.f;
    float loveTrimPct    = 0.f;  // 0..60%: applied to love_handles control target while worn
    // Coverage flags
    bool covBelly = false;
    bool covChest = false;
    bool covButt  = false;
    bool covArms  = false;
    bool hasBra   = false;
    bool hasOuter = false;
    bool hasLower = false;
    bool hasDress = false;
    bool hasTightBottom = false;
    bool hasAccessory = false;
    int garmentCount = 0;
};

// Map MetaPed category hash (verified 100% against metaped.cpp kCovering) to coverage/slot flags
inline uint32_t slotMaskFromMetaPedCat(uint32_t cat) {
    switch (cat) {
        // Underwear (bottoms)
        case 0x768BC00Au: // undies
        case 0x3E3E663Eu: // altundies
        case 0xC78A7E1Bu: // proxyundies
            return SLOT_LOWER;
        // Bras & lingerie
        case 0xA997270Cu: // bras
        case 0x05028601u: // altbras
        case 0xF8B760F6u: // proxybras
        case 0xB26E035Du: // lingerie
        case 0x156C4292u: // altlingerie
        case 0x8BE5B104u: // proxylingerie
            return SLOT_BRA;
        // One-piece swimwear
        case 0x1FA32872u: // swimsuit
        case 0x12E116B2u: // altswimsuit
        case 0xDBF778A1u: // proxyswimsuit
            return SLOT_SWIM | SLOT_UPPER | SLOT_LOWER | SLOT_BRA;
        // Shirts, t-shirts, tanktops, sweatshirts, hoodies, vests
        case 0x1B3E549Cu: // shirts
        case 0xD0C4E8D3u: // altshirts
        case 0xC4F25EB5u: // proxyshirts
        case 0xB7174333u: // tshirts
        case 0x2530336Du: // alttshirts
        case 0x1D36A415u: // proxytshirts
        case 0x3F50F104u: // tanktops
        case 0xCDC8E407u: // alttanktops
        case 0xC18815D6u: // proxytanktops
        case 0x690FFEE0u: // sweatshirts
        case 0x2CAA4535u: // altsweatshirts
        case 0x332E92D8u: // proxysweatshirts
        case 0x70D4BE6Au: // hoodies
        case 0x0818A780u: // althoodies
        case 0x7C3C43E7u: // proxyhoodies
        case 0x485EE834u: // vests
        case 0x52B16A2Eu: // altvests
        case 0x995B4F19u: // proxyvests
            return SLOT_UPPER;
        // Coats, jackets, gilets (outer layer)
        case 0xB82D0DBAu: // jackets
        case 0xAD664D61u: // altjackets
        case 0x53D302D9u: // proxyjackets
        case 0xE06D30CEu: // coats
        case 0xECE2D351u: // altcoats
        case 0x9DEBFCC2u: // proxycoats
        case 0xAC641C9Au: // gilets
        case 0x69BE105Fu: // altgilets
        case 0x58FED40Cu: // proxygilets
            return SLOT_OUTER | SLOT_UPPER;
        // Dresses & costumes (full body)
        case 0xE067789Fu: // dress
        case 0xF6DA9DB6u: // altdress
        case 0x98647411u: // proxydress
        case 0x596DBAB8u: // costume
        case 0xF6D4976Du: // cycling
            return SLOT_DRESS | SLOT_UPPER | SLOT_LOWER;
        // Pants & shorts
        case 0x1D4C528Au: // pants
        case 0xC9A23663u: // altpants
        case 0xAED56539u: // proxypants
        case 0x917311A8u: // shorts
        case 0x49C12CE0u: // altshorts
        case 0xF5D208E9u: // proxyshorts
            return SLOT_LOWER;
        // Skirts
        case 0xA0E3AB7Fu: // skirts
        case 0xDAB87ACEu: // altskirts
        case 0xFC364CF7u: // proxyskirts
            return SLOT_DRESS | SLOT_LOWER;
        // Armor (from metaped.cpp kCovering)
        case 0xF8BB65BEu: // armortorso
        case 0xD61925EEu: // altarmortorso
        case 0x67C09EC8u: // proxyarmortorso
        case 0x23858DCEu: // armorarm
        case 0xDF42DDF8u: // altarmorarm
        case 0x12805080u: // proxyarmorarm
            return SLOT_OUTER | SLOT_UPPER;
        case 0x8E88BCDEu: // armorleg
        case 0xF31023B4u: // altarmorleg
        case 0xD8814344u: // proxyarmorleg
            return SLOT_LOWER;
        default:
            return SLOT_NONE;
    }
}

// Compute effective anti-clip tuning for a ped given live worn garments + fat levels + DB overrides.
// Strictly preserves uncovered skin (tuck == 0 when naked or zone uncovered!).
inline EffectiveFit computeEffectiveFit(const std::vector<WornGarment>& worn,
                                        bool fallbackCovBelly, bool fallbackCovChest,
                                        bool fallbackCovButt, bool fallbackCovArms,
                                        bool fallbackHasBra, bool fallbackHasOuter,
                                        bool fallbackHasLower, bool fallbackHasDress,
                                        const ZoneFatLevels& fat,
                                        const GarmentDB& db,
                                        bool autoFit) {
    EffectiveFit ef;
    ef.covBelly = fallbackCovBelly;
    ef.covChest = fallbackCovChest;
    ef.covButt  = fallbackCovButt;
    ef.covArms  = fallbackCovArms;
    ef.hasBra   = fallbackHasBra;
    ef.hasOuter = fallbackHasOuter;
    ef.hasLower = fallbackHasLower;
    ef.hasDress = fallbackHasDress;
    ef.garmentCount = int(worn.size());

    // Progressive smooth ramps spanning 8%..250% fat (no dead zone below 20%, no premature 100% clamp).
    auto rampTuck = [](float f, float maxPct) -> float {
        if (f <= 0.08f) return 0.f;
        const float t = clampf((f - 0.08f) / 2.42f, 0.f, 1.f);
        return maxPct * std::pow(t, 0.85f);
    };
    auto rampSize = [](float f, float maxPct) -> float {
        if (f <= 0.08f) return 0.f;
        const float t = clampf((f - 0.08f) / 2.42f, 0.f, 1.f);
        return maxPct * std::pow(t, 0.80f);
    };

    // Baseline automatic values when autoFit is enabled (applied only to covered zones!)
    float maxUnderPct = 0.f, maxChestPct = 0.f, maxButtPct = 0.f, maxArmsPct = 0.f;
    float hipTame = 0.f, loveTrim = 0.f;
    bool gotUpperSize = false, gotOuterSize = false, gotLowerSize = false, gotBraSize = false;
    bool gotUpperBelly = false, gotOuterBelly = false, gotLowerBelly = false;
    bool hasAnyOverrideUnder = false, hasAnyOverrideChest = false, hasAnyOverrideButt = false, hasAnyOverrideArms = false;

    std::vector<GarmentClassInfo> classes;
    classes.reserve(worn.size());
    bool anyOuterWorn = fallbackHasOuter;
    bool anyCulledInner = false;
    for (const WornGarment& g : worn) {
        const GarmentClassInfo ci = g.cls.slots ? g.cls : classifyGarmentName(g.name, g.slots);
        if (ci.isCulledInner) anyCulledInner = true;
        if (ci.slots & SLOT_OUTER) anyOuterWorn = true;
        classes.push_back(ci);
    }
    if (anyCulledInner) {
        for (const GarmentClassInfo& ci : classes) {
            if (ci.isOpenFront && !ci.isCulledInner && (ci.slots & SLOT_UPPER)) {
                anyOuterWorn = true;
                break;
            }
        }
    }

    for (size_t gi = 0; gi < worn.size(); ++gi) {
        const WornGarment& g = worn[gi];
        const GarmentClassInfo& ci = classes[gi];
        if (ci.isAccessory) {
            ef.hasAccessory = true;
            if ((ci.slots & ~SLOT_ACCESSORY) == 0) continue; // pure accessories NEVER tuck naked skin!
        }
        if (ci.covBelly) ef.covBelly = true;
        if (ci.covChest) ef.covChest = true;
        if (ci.covButt)  ef.covButt  = true;
        if (ci.covArms)  ef.covArms  = true;
        if (ci.slots & SLOT_BRA)   ef.hasBra   = true;
        const bool treatAsOuter = (ci.slots & SLOT_OUTER) != 0 ||
                                  (ci.isOpenFront && !ci.isCulledInner && (ci.slots & SLOT_UPPER) != 0 && anyCulledInner);
        if (treatAsOuter) ef.hasOuter = true;
        if (ci.slots & SLOT_LOWER) ef.hasLower = true;
        if (ci.slots & SLOT_DRESS) ef.hasDress = true;
        if (ci.isTightBottom) ef.hasTightBottom = true;

        GarmentTuning ov;
        const bool hasOv = !g.name.empty() && db.lookup(g.name, ov);
        const float tuckMult = fitTuckMult(ci.fitCut);
        const float innerComp = (ci.isCulledInner && anyOuterWorn) ? 0.84f : 1.0f;
        const float sizeMult = fitSizeMult(ci.fitCut) * innerComp;

        // Skin tuck per garment (override replaces auto for that garment)
        if (hasOv && ov.has(OV_UNDER)) { hasAnyOverrideUnder = true; maxUnderPct = std::max(maxUnderPct, ov.under); }
        else if (autoFit && ci.covBelly) maxUnderPct = std::max(maxUnderPct, std::min(60.f, rampTuck(fat.belly + fat.vol * 0.4f, 48.f) * tuckMult));

        if (hasOv && ov.has(OV_CHEST)) { hasAnyOverrideChest = true; maxChestPct = std::max(maxChestPct, ov.chest); }
        else if (autoFit && ci.covChest) maxChestPct = std::max(maxChestPct, std::min(60.f, rampTuck(fat.chest + fat.vol * 0.3f, (ci.slots & SLOT_BRA) ? 28.f : 44.f) * tuckMult));

        if (hasOv && ov.has(OV_BUTT)) { hasAnyOverrideButt = true; maxButtPct = std::max(maxButtPct, ov.butt); }
        else if (autoFit && ci.covButt) maxButtPct = std::max(maxButtPct, std::min(60.f, rampTuck(fat.butt + fat.vol * 0.4f, 46.f) * tuckMult));

        if (hasOv && ov.has(OV_ARMS)) { hasAnyOverrideArms = true; maxArmsPct = std::max(maxArmsPct, ov.arms); }
        else if (autoFit && ci.covArms) maxArmsPct = std::max(maxArmsPct, std::min(60.f, rampTuck(fat.arms + fat.vol * 0.35f, 48.f) * tuckMult));

        // Hip puff & love handle trim
        if (hasOv && ov.has(OV_HIPS)) hipTame = std::max(hipTame, ov.hips);
        else if (autoFit && ci.tightDressOrSkirt && fat.butt > 0.50f) hipTame = std::max(hipTame, clampf(25.f * (fat.butt - 0.50f), 0.f, 30.f));

        const bool snugFit = (ci.fitCut == FIT_COMPRESSION || ci.fitCut == FIT_SLIM);
        if (hasOv && ov.has(OV_LOVE)) loveTrim = std::max(loveTrim, ov.love);
        else if (autoFit && ci.tightDressOrSkirt && fat.belly > 0.45f) {
            loveTrim = std::max(loveTrim, clampf(20.f * (fat.belly - 0.45f) * (snugFit ? 1.15f : 1.0f), 0.f, 60.f));
        } else if (autoFit && (ci.covBelly || (ci.slots & SLOT_LOWER)) && snugFit && fat.belly > 0.55f) {
            loveTrim = std::max(loveTrim, clampf(16.f * (fat.belly - 0.55f) * 1.15f, 0.f, 28.f));
        } else if (autoFit && (ci.covBelly || (ci.slots & SLOT_LOWER)) && fat.belly > 0.70f) {
            loveTrim = std::max(loveTrim, clampf(16.f * (fat.belly - 0.70f), 0.f, 24.f));
        }

        // Garment sizing per layer (explicit override = 0 MUST be respected!)
        const float autoSz = autoFit ? clampf(rampSize(std::max({fat.belly, fat.chest, fat.butt}) + fat.vol * 0.4f, 26.f) * sizeMult, 0.f, 40.f) : 0.f;
        const float autoBl = autoFit ? clampf(rampSize(fat.belly + fat.vol * 0.3f, 24.f) * sizeMult, 0.f, 40.f) : 0.f;
        const float autoBraSz = autoFit ? clampf(rampSize(fat.chest + fat.vol * 0.25f, 28.f) * sizeMult, 0.f, 36.f) : 0.f;
        if (ci.slots & SLOT_BRA) {
            gotBraSize = true;
            ef.sizeBraPct = std::max(ef.sizeBraPct, (hasOv && ov.has(OV_SIZE)) ? ov.size : autoBraSz);
        }
        if (treatAsOuter) {
            gotOuterSize = true;
            ef.sizeOuterPct = std::max(ef.sizeOuterPct, (hasOv && ov.has(OV_SIZE)) ? ov.size : std::min(40.f, autoSz * 1.15f));
            gotOuterBelly = true;
            ef.bellyOuterPct = std::max(ef.bellyOuterPct, (hasOv && ov.has(OV_BELLY)) ? ov.belly : std::min(40.f, autoBl * 1.05f));
        } else if (ci.slots & SLOT_UPPER) {
            gotUpperSize = true;
            ef.sizeUpperPct = std::max(ef.sizeUpperPct, (hasOv && ov.has(OV_SIZE)) ? ov.size : autoSz);
            gotUpperBelly = true;
            ef.bellyUpperPct = std::max(ef.bellyUpperPct, (hasOv && ov.has(OV_BELLY)) ? ov.belly : autoBl);
        }
        if (ci.slots & (SLOT_LOWER | SLOT_DRESS)) {
            gotLowerSize = true;
            ef.sizeLowerPct = std::max(ef.sizeLowerPct, (hasOv && ov.has(OV_SIZE)) ? ov.size : autoSz * 0.90f);
            gotLowerBelly = true;
            ef.bellyLowerPct = std::max(ef.bellyLowerPct, (hasOv && ov.has(OV_BELLY)) ? ov.belly : autoBl * 0.90f);
        }
    }

    // Fallback coverage from MetaPed categories (garments without gm_* sub-skeletons)
    if (autoFit) {
        if (ef.covBelly && !hasAnyOverrideUnder) maxUnderPct = std::max(maxUnderPct, rampTuck(fat.belly + fat.vol * 0.4f, 44.f));
        if (ef.covChest && !hasAnyOverrideChest) maxChestPct = std::max(maxChestPct, rampTuck(fat.chest + fat.vol * 0.3f, ef.hasBra ? 24.f : 40.f));
        if (ef.covButt  && !hasAnyOverrideButt)  maxButtPct  = std::max(maxButtPct,  rampTuck(fat.butt + fat.vol * 0.4f, 42.f));
        if (ef.covArms  && !hasAnyOverrideArms)  maxArmsPct  = std::max(maxArmsPct,  rampTuck(fat.arms + fat.vol * 0.35f, 44.f));

        const float autoSz = rampSize(std::max({fat.belly, fat.chest, fat.butt}) + fat.vol * 0.4f, 26.f);
        const float autoBl = rampSize(fat.belly + fat.vol * 0.3f, 24.f);
        const float autoBraSz = rampSize(fat.chest + fat.vol * 0.25f, 28.f);
        if (!gotBraSize && ef.hasBra) ef.sizeBraPct = autoBraSz;
        if (!gotUpperSize && (ef.covBelly || ef.covChest)) ef.sizeUpperPct = autoSz;
        if (!gotOuterSize && ef.hasOuter) ef.sizeOuterPct = autoSz * 1.15f;
        if (!gotLowerSize && (ef.hasLower || ef.hasDress)) ef.sizeLowerPct = autoSz * 0.90f;
        if (!gotUpperBelly && ef.covBelly) ef.bellyUpperPct = autoBl;
        if (!gotOuterBelly && ef.hasOuter) ef.bellyOuterPct = autoBl * 1.05f;
        if (!gotLowerBelly && (ef.hasLower || ef.hasDress)) ef.bellyLowerPct = autoBl * 0.90f;
        if (ef.hasDress && hipTame == 0.f && fat.butt > 0.50f) hipTame = clampf(25.f * (fat.butt - 0.50f), 0.f, 30.f);
        if (ef.hasDress && loveTrim == 0.f && fat.belly > 0.45f) loveTrim = clampf(20.f * (fat.belly - 0.45f), 0.f, 30.f);
        else if ((ef.covBelly || ef.hasLower) && loveTrim == 0.f && fat.belly > 0.70f) loveTrim = clampf(16.f * (fat.belly - 0.70f), 0.f, 24.f);
    }

    // Strict uncovered-skin rule: if a zone is NOT covered, skin tucking MUST be 0!
    ef.tuck[TZ_UNDER] = ef.covBelly ? clampf(maxUnderPct * 0.01f, 0.f, 0.60f) : 0.f;
    ef.tuck[TZ_CHEST] = ef.covChest ? clampf(maxChestPct * 0.01f, 0.f, 0.60f) : 0.f;
    ef.tuck[TZ_BUTT]  = ef.covButt  ? clampf(maxButtPct  * 0.01f, 0.f, 0.60f) : 0.f;
    ef.tuck[TZ_ARMS]  = ef.covArms  ? clampf(maxArmsPct  * 0.01f, 0.f, 0.60f) : 0.f;
    ef.hipPuffTamePct = clampf(hipTame, 0.f, 60.f);
    ef.loveTrimPct    = ef.covBelly || ef.hasDress ? clampf(loveTrim, 0.f, 60.f) : 0.f;
    return ef;
}

// Closed-loop skin-reference bone mapping for automatic anti-clipping across all garments
enum SkinRefId : int {
    SR_BELLY_LO = 0, SR_BELLY_HI = 1,
    SR_BREAST_L = 2, SR_BREAST_R = 3,
    SR_BUTT_L   = 4, SR_BUTT_R   = 5,
    SR_BACK_LO  = 6, SR_BACK_HI  = 7,
    SR_THIGH_L  = 8, SR_THIGH_R  = 9,
    SR_ARM_L    = 10, SR_ARM_R   = 11,
    SR_DELT_L   = 12, SR_DELT_R  = 13,
    SR_CHEST_C  = 14,
    SR_COUNT    = 15
};

inline int skinRefOfGarmentBone(const char* rawName) {
    if (!rawName || !rawName[0]) return -1;
    const std::string n = toLowerAscii(rawName);
    auto has = [&](const char* k) { return n.find(k) != std::string::npos; };
    auto ends = [&](const char* k) {
        const size_t len = std::strlen(k);
        return n.size() >= len && n.compare(n.size() - len, len, k) == 0;
    };
    if (has("neck") || has("trap") || has("clavicle") || has("armpit")) return -1;

    if (has("gm_bra_l_") || has("_l_bust_") || has("spine4_lf") || has("spine5_lf") || has("spine6_lf")) return SR_BREAST_L;
    if (has("gm_bra_r_") || has("_r_bust_") || has("spine4_rf") || has("spine5_rf") || has("spine6_rf")) return SR_BREAST_R;
    if (has("gm_bra_c_") || has("spine4_cf") || has("spine5_cf") || has("spine6_cf") || has("spine3_cf")) return SR_CHEST_C;
    if (has("spine3_lf")) return SR_BREAST_L;
    if (has("spine3_rf")) return SR_BREAST_R;
    // Butt & back MUST be checked before lateral "_l"/"_r" so spine*_lb/rb map to back instead of belly.
    if ((has("thighbutt") && has("_l_")) || has("pelvis_lb") || has("l_thigh01_cb")) return SR_BUTT_L;
    if ((has("thighbutt") && has("_r_")) || has("pelvis_rb") || has("r_thigh01_cb")) return SR_BUTT_R;
    if (has("pelvis_cb") || has("spine0_cb") || has("spine0_lb") || has("spine0_rb")) return SR_BACK_LO;
    if (has("spine1_cb") || has("spine1_lb") || has("spine1_rb") ||
        has("spine2_cb") || has("spine2_lb") || has("spine2_rb") ||
        has("spine3_cb") || has("spine3_lb") || has("spine3_rb") ||
        has("spine4_cb") || has("spine4_lb") || has("spine4_rb") ||
        has("spine5_cb") || has("spine5_lb") || has("spine5_rb") ||
        has("spine6_cb") || has("spine6_lb") || has("spine6_rb")) return SR_BACK_HI;
    if (has("spine0_cf") || has("spine0_lf") || has("spine0_rf") ||
        has("spine1_cf") || has("spine1_lf") || has("spine1_rf") ||
        has("pelvis_cf") || has("pelvis_lf") || has("pelvis_rf") || has("pelvis_cm")) return SR_BELLY_LO;
    if (ends("pelvis_l") || has("pelvis_l_")) return SR_BUTT_L;
    if (ends("pelvis_r") || has("pelvis_r_")) return SR_BUTT_R;
    if (ends("spine4_l") || has("spine4_l_") || ends("spine5_l") || has("spine5_l_") || ends("spine6_l") || has("spine6_l_")) return SR_BREAST_L;
    if (ends("spine4_r") || has("spine4_r_") || ends("spine5_r") || has("spine5_r_") || ends("spine6_r") || has("spine6_r_")) return SR_BREAST_R;
    if (has("spine2_cf") || has("spine2_lf") || has("spine2_rf") ||
        ends("spine0_l") || has("spine0_l_") || ends("spine0_r") || has("spine0_r_") ||
        ends("spine1_l") || has("spine1_l_") || ends("spine1_r") || has("spine1_r_") ||
        ends("spine2_l") || has("spine2_l_") || ends("spine2_r") || has("spine2_r_") ||
        ends("spine3_l") || has("spine3_l_") || ends("spine3_r") || has("spine3_r_")) return SR_BELLY_HI;
    if (has("l_thigh01_") || has("l_thigh02_") || has("l_knee_") || has("c_thigh01_")) return SR_THIGH_L;
    if (has("r_thigh01_") || has("r_thigh02_") || has("r_knee_")) return SR_THIGH_R;
    if (has("l_upperarm") || has("l_forearm") || has("l_elbow") || has("l_bicep") || has("l_tricep") || has("l_sleeve")) return SR_ARM_L;
    if (has("r_upperarm") || has("r_forearm") || has("r_elbow") || has("r_bicep") || has("r_tricep") || has("r_sleeve")) return SR_ARM_R;
    if (has("l_delt") || has("l_shoulder")) return SR_DELT_L;
    if (has("r_delt") || has("r_shoulder")) return SR_DELT_R;
    return -1;
}

inline float computeClosedLoopDeficitPush(float skinExpM, float gmExpM) {
    if (!std::isfinite(skinExpM) || !std::isfinite(gmExpM) || skinExpM <= 0.012f) return 0.f;
    const float target = skinExpM * 0.90f;
    if (gmExpM >= target) return 0.f;
    return clampf((target - gmExpM) * 0.85f, 0.f, 0.050f);
}

// Scale-invariant closed-loop deficit push (immune to Stage 3 parent volume scale & restT differences)
inline float computeClosedLoopDeficitPushRel(float skinRel, float gmRel, float gmRestR, float parentScale, float targetRatio = 0.92f) {
    if (!std::isfinite(skinRel) || !std::isfinite(gmRel) || !std::isfinite(gmRestR) || !std::isfinite(parentScale))
        return 0.f;
    if (skinRel <= 0.12f || gmRestR <= 0.01f) return 0.f;
    const float tr = clampf(targetRatio, 0.75f, 1.05f);
    const float targetRel = skinRel * tr;
    if (gmRel >= targetRel) return 0.f;
    const float deficitM = (targetRel - gmRel) * std::max(0.05f, gmRestR) * clampf(parentScale, 0.5f, 3.0f);
    return clampf(deficitM * 0.90f, 0.f, 0.075f);
}

// Radial YZ translation growth combined with local bone scale expansion (catches scale-driven RAGE fat morphs!)
inline float computeSkinRelWithScale(const float curT[3], const float restT[3],
                                     const float curS[3], const float restS[3]) {
    const float rNowYZ  = std::sqrt(curT[1] * curT[1] + curT[2] * curT[2]);
    const float rRestYZ = std::sqrt(restT[1] * restT[1] + restT[2] * restT[2]);
    float tRel = 0.f;
    if (std::isfinite(rNowYZ) && std::isfinite(rRestYZ) && rRestYZ > 0.01f && rNowYZ > rRestYZ)
        tRel = (rNowYZ - rRestYZ) / std::max(0.05f, rRestYZ);
    const float sRest = std::max({0.25f, restS[0], restS[1], restS[2]});
    const float sNow  = std::max({curS[0], curS[1], curS[2]});
    float sRel = 0.f;
    if (std::isfinite(sNow) && std::isfinite(sRest) && sNow > sRest)
        sRel = (sNow - sRest) / sRest;
    return clampf(std::max(tRel, sRel * 0.90f), 0.f, 2.5f);
}

// Per-drawable bone morph tuning (prevents one garment's explicit 0 override or layer from leaking onto another drawable)
struct BoneGarmentTuning {
    float sizeFrac  = 0.f;
    float bellyFrac = 0.f;
    float hipFrac   = 0.f;
    bool  explicitSizeZero = false;
    FitCut fitCut = FIT_REGULAR;
    float fitClearanceM = 0.f;
    float closedLoopRatio = 0.92f;
    bool isCulledInner = false;
    bool isOpenFront   = false;
    bool isAccessory   = false;
    bool isBackGear    = false;
    bool isWaistGear   = false;
};

inline BoneGarmentTuning computeGarmentBoneTuning(const std::string& rawName,
                                                  uint32_t hintSlot,
                                                  const ZoneFatLevels& fat,
                                                  const GarmentDB& db,
                                                  bool autoFit,
                                                  bool hasOuterContext = false) {
    BoneGarmentTuning bt;
    const std::string name = toLowerAscii(rawName);
    const GarmentClassInfo ci = classifyGarmentName(name, hintSlot);
    GarmentTuning ov;
    const bool hasOv = !name.empty() && db.lookup(name, ov);
    bt.explicitSizeZero = (hasOv && ov.has(OV_SIZE) && ov.size <= 0.01f);
    bt.fitCut = ci.fitCut;
    bt.isCulledInner = ci.isCulledInner;
    bt.isOpenFront = ci.isOpenFront;
    bt.isAccessory = ci.isAccessory;
    bt.isBackGear = ci.isBackGear;
    bt.isWaistGear = ci.isWaistGear;
    bt.closedLoopRatio = fitClosedLoopRatio(ci.fitCut);
    bt.fitClearanceM = autoFit ? fitClearanceMeters(ci.fitCut) : 0.f;

    auto rampSize = [](float f, float maxPct) -> float {
        if (f <= 0.08f) return 0.f;
        const float t = clampf((f - 0.08f) / 2.42f, 0.f, 1.f);
        return maxPct * std::pow(t, 0.80f);
    };
    const float autoSz = autoFit ? rampSize(std::max({fat.belly, fat.chest, fat.butt}) + fat.vol * 0.4f, 26.f) : 0.f;
    const float autoBl = autoFit ? rampSize(fat.belly + fat.vol * 0.3f, 24.f) : 0.f;
    const float sizeMult = fitSizeMult(ci.fitCut);

    if (ci.isAccessory && ((ci.slots & ~SLOT_ACCESSORY) == 0)) {
        bt.sizeFrac = autoFit ? std::min(0.32f, autoSz * 1.10f * 0.01f) : 0.f;
        bt.bellyFrac = autoFit ? std::min(0.28f, autoBl * 0.90f * 0.01f) : 0.f;
        bt.closedLoopRatio = 0.96f;
        bt.fitClearanceM = autoFit ? 0.008f : 0.f;
        return bt;
    }

    // Explicit OV_SIZE override is ALWAYS respected (even when 0.f!)
    if (hasOv && ov.has(OV_SIZE)) {
        bt.sizeFrac = ov.size * 0.01f;
    } else if (autoFit) {
        if (ci.slots & SLOT_OUTER)
            bt.sizeFrac = std::min(0.40f, (autoSz * 1.15f * sizeMult) * 0.01f);
        else if (ci.slots & (SLOT_LOWER | SLOT_DRESS))
            bt.sizeFrac = std::min(0.40f, (autoSz * 0.90f * sizeMult) * 0.01f);
        else if ((ci.slots & SLOT_BRA) && !(ci.slots & SLOT_UPPER))
            bt.sizeFrac = std::min(0.40f, (autoSz * 0.45f * sizeMult) * 0.01f);
        else if (ci.slots & SLOT_UPPER)
            bt.sizeFrac = std::min(0.40f, (autoSz * sizeMult) * 0.01f);
        else if (ci.slots & SLOT_BRA)
            bt.sizeFrac = std::min(0.40f, (autoSz * 0.45f * sizeMult) * 0.01f);
        if (ci.isCulledInner && hasOuterContext) bt.sizeFrac *= 0.84f;
    }

    // Explicit OV_BELLY override is ALWAYS respected (even when 0.f!)
    if (hasOv && ov.has(OV_BELLY)) {
        bt.bellyFrac = ov.belly * 0.01f;
    } else if (autoFit) {
        if (ci.slots & SLOT_OUTER)
            bt.bellyFrac = std::min(0.40f, (autoBl * 1.05f * sizeMult) * 0.01f);
        else if (ci.slots & (SLOT_LOWER | SLOT_DRESS))
            bt.bellyFrac = std::min(0.40f, (autoBl * 0.90f * sizeMult) * 0.01f);
        else if ((ci.slots & SLOT_BRA) && !(ci.slots & SLOT_UPPER))
            bt.bellyFrac = 0.f;
        else if (ci.slots & SLOT_UPPER)
            bt.bellyFrac = std::min(0.40f, (autoBl * sizeMult) * 0.01f);
        if (ci.isCulledInner && hasOuterContext) bt.bellyFrac *= 0.84f;
    }

    // Cyberpunk GarmentSupport principle: compress inner culled shirts snugly beneath outer jackets
    if (ci.isCulledInner && hasOuterContext && autoFit) {
        bt.fitClearanceM -= 0.004f;
    }

    // Explicit OV_HIPS override is ALWAYS respected (even when 0.f!)
    if (hasOv && ov.has(OV_HIPS)) {
        bt.hipFrac = ov.hips * 0.01f;
    } else if (autoFit && ci.tightDressOrSkirt && fat.butt > 0.50f) {
        bt.hipFrac = clampf(25.f * (fat.butt - 0.50f), 0.f, 30.f) * 0.01f;
    }
    return bt;
}

// 14 Pause-menu Body Fat tier labels (verified against HeavyWeight.asi @ 0x180068950)
inline constexpr const char* kFatTierLabels[14] = {
    "Low",      "Medium 1", "Medium 2", "Medium 3",
    "Chubby 1", "Chubby 2", "Chubby 3", "Chubby 4",
    "High 1",   "High 2",   "High 3",   "High 4",
    "High 5",   "Max"
};

inline int fatTierFromAvgPct(float avgFatPct) {
    if (avgFatPct <   5.f) return 0;
    if (avgFatPct <  25.f) return 1;
    if (avgFatPct <  45.f) return 2;
    if (avgFatPct <  65.f) return 3;
    if (avgFatPct <  85.f) return 4;
    if (avgFatPct < 105.f) return 5;
    if (avgFatPct < 125.f) return 6;
    if (avgFatPct < 145.f) return 7;
    if (avgFatPct < 165.f) return 8;
    if (avgFatPct < 185.f) return 9;
    if (avgFatPct < 205.f) return 10;
    if (avgFatPct < 220.f) return 11;
    if (avgFatPct < 240.f) return 12;
    return 13;
}

}  // namespace bs_garments
