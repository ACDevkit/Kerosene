#pragma once
// Kerosene Body Shape - Multi-Zone Soft-Tissue & Synchronized Cloth Physics
// Pure C++17 (no game headers, no thread_local) for standalone unit verification & bodyshape.cpp inclusion.
//
// Features:
//   - 8 independent damped-spring channels: Breast L/R, Butt L/R, Belly Low/High, Thigh L/R
//   - World-space ped-local acceleration impulse injection (jumps, landings, sprint, stairs, cars, turns)
//   - Anisotropic stiffness (softer Z bounce, controlled X sway) + subtle gravity sag
//   - Smooth tanhf asymptotic displacement limiting (zero hard clipping walls at 300% bounce)
//   - Frame-time EMA smoothing (0.2f within [0.5x, 2x]), sub-2ms duplicate-pass skip, >0.25s/0.3m teleport reset
//   - Bra/clothing support damping (attenuates breast bounce while bra is worn, 0 when undressed)
//   - Full garment bounce-follow mapping covering gm_bra_*, gm_u01_*, gm_u02_*, gm_l01_*, and dynamic attached bones

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace bs_physics {

enum SpringId : int {
    SP_BREAST_L    = 0,
    SP_BREAST_R    = 1,
    SP_BUTT_L      = 2,
    SP_BUTT_R      = 3,
    SP_BELLY_LO    = 4,
    SP_BELLY_HI    = 5,
    SP_THIGH_L     = 6,
    SP_THIGH_R     = 7,
    SP_CLOTH_UPPER = 8,
    SP_CLOTH_LOWER = 9,
    SP_ARM_L       = 10,
    SP_ARM_R       = 11,
    SP_COUNT       = 12
};

enum SpringGroup : int {
    SG_BREAST = 0,
    SG_BUTT   = 1,
    SG_BELLY  = 2,
    SG_THIGH  = 3,
    SG_CLOTH  = 4,
    SG_ARM    = 5,
    SG_COUNT  = 6
};

struct PhysicsParams {
    float breastAmt     = 0.f;    // 0..3.0 (0..300%)
    float buttAmt       = 0.f;    // 0..3.0 (0..300%)
    float bellyAmt      = 0.f;    // 0..2.0 (0..200%)
    float thighAmt      = 0.f;    // 0..2.0 (0..200%)
    float armAmt        = 0.f;    // 0..1.5 (subtle heavy upper-arm/tricep motion)
    float bodySoft      = 0.5f;   // 0..1.0 (breast/butt/thigh softness)
    float bodySettle    = 0.5f;   // 0..1.0 (breast/butt/thigh settling)
    float bellySoft     = 0.5f;   // 0..1.0
    float bellySettle   = 0.5f;   // 0..1.0
    float worldImpulse  = 1.0f;   // 0..2.0 (100% default)
    float braSupport    = 0.25f;  // 0..1.0 (25% default)
    float garmentFollow = 1.0f;   // 0..1.5 (100% default)
    float clothSway      = 1.0f;   // 0..2.0 (100% default secondary hem/tail inertia)
    float fatMassNorm    = 0.f;    // 0..2.5 (average body fat / 100): lowers natural frequency & adds heavy inertia
    float postureFlex    = 0.f;    // 0 = standing, 1 = deep crouch or seated
    bool  hasBra         = false;
    bool  hasSleeves     = false;  // sleeved tops/jackets mildly damp upper-arm bounce
    bool  hasTightBottom = false;  // tight pants/jeans/leggings/dress damps butt & thigh bounce (~20%)
    bool  seated         = false;  // chair/bench/vehicle sitting
    bool  inVehicle      = false;  // sitting in or entering a vehicle
    bool  ragdoll        = false;
    bool  interacting    = false;  // true while interacting with objects/weapons/props/NPCs
    float npcContact     = 0.f;    // 0..1 chest-to-chest NPC contact smooth (0 none, 1 touching)
};

struct SpringState {
    float x[3] = {};
    float v[3] = {};
    float out[3] = {};    // smoothed object-space offset for this pass
    bool  init = false;
};

struct PhysicsRuntime {
    SpringState sp[SP_COUNT];
    double lastTime = 0.0;
    float  prevDt = 0.f;
    bool   anyActive = false;

    void reset() {
        for (SpringState& s : sp) s = SpringState{};
        lastTime = 0.0;
        prevDt = 0.f;
        anyActive = false;
    }
};

struct PedMotion {
    float aLocal[3] = {};   // ped-local linear acceleration (m/s^2), clamped [-25, 25]
    float yawRate = 0.f;    // rad/s, clamped [-12, 12]
    bool  valid = false;
};

struct SpringBoneDef {
    const char* name;
    int spA;        // primary spring (-1 unused)
    int spB;        // optional secondary spring to average (-1 none)
    float weight;
};

// Multi-bone soft-tissue driver table (all names verified in GTA VI 1.0.2.1)
constexpr SpringBoneDef kSkinSpringBones[] = {
    // Breasts & pectorals (unified whole-chest motion on both Jason and Lucia)
    {"sec_l_full_breast",  SP_BREAST_L, -1,          1.00f},
    {"sec_r_full_breast",  SP_BREAST_R, -1,          1.00f},
    {"sec_l_mid_breast",   SP_BREAST_L, -1,          0.72f},
    {"sec_r_mid_breast",   SP_BREAST_R, -1,          0.72f},
    {"bm_l_breast",        SP_BREAST_L, -1,          0.55f},
    {"bm_r_breast",        SP_BREAST_R, -1,          0.55f},
    {"bm_l_pectoralislo",  SP_BREAST_L, -1,          0.58f},
    {"bm_r_pectoralislo",  SP_BREAST_R, -1,          0.58f},
    {"bm_l_pectoralis",    SP_BREAST_L, -1,          0.36f},
    {"bm_r_pectoralis",    SP_BREAST_R, -1,          0.36f},
    // Butt
    {"bm_l_butt",          SP_BUTT_L,   -1,          1.00f},
    {"bm_r_butt",          SP_BUTT_R,   -1,          1.00f},
    {"bm_pelvisrear",      SP_BUTT_L,   SP_BUTT_R,   0.35f},
    // Belly chain
    {"bm_stomach_low",     SP_BELLY_LO, -1,          1.00f},
    {"bm_stomach_l_low",   SP_BELLY_LO, -1,          0.85f},
    {"bm_stomach_r_low",   SP_BELLY_LO, -1,          0.85f},
    {"bm_pelvisfront",     SP_BELLY_LO, -1,          0.45f},
    {"bm_stomach",         SP_BELLY_HI, -1,          1.00f},
    {"bm_stomachupper",    SP_BELLY_HI, -1,          0.55f},
    // Thighs
    {"bm_l_thigh",         SP_THIGH_L,  -1,          1.00f},
    {"bm_r_thigh",         SP_THIGH_R,  -1,          1.00f},
    {"bm_l_hamstrings",    SP_THIGH_L,  -1,          0.65f},
    {"bm_r_hamstrings",    SP_THIGH_R,  -1,          0.65f},
    // Heavy upper arms / triceps
    {"bm_l_tricep",        SP_ARM_L,    -1,          1.00f},
    {"bm_r_tricep",        SP_ARM_R,    -1,          1.00f},
    {"bm_l_upperarmlo",    SP_ARM_L,    -1,          0.65f},
    {"bm_r_upperarmlo",    SP_ARM_R,    -1,          0.65f},
    {"bm_l_upperarm",      SP_ARM_L,    -1,          0.40f},
    {"bm_r_upperarm",      SP_ARM_R,    -1,          0.40f},
};
constexpr int kSkinSpringBoneCount = int(sizeof(kSkinSpringBones) / sizeof(kSkinSpringBones[0]));

// Maximum asymptotic displacement per spring group (metres, smooth tanhf saturation)
inline float maxDispOf(int group) {
    switch (group) {
        case SG_BREAST: return 0.085f;
        case SG_BUTT:   return 0.085f;
        case SG_BELLY:  return 0.075f;
        case SG_THIGH:  return 0.030f;
        case SG_CLOTH:  return 0.055f;
        case SG_ARM:    return 0.018f;
        default:        return 0.060f;
    }
}

inline int groupOfSpring(int id) {
    return id / 2;
}

inline float amountOf(const PhysicsParams& p, int group) {
    switch (group) {
        case SG_BREAST: {
            const float sup = p.hasBra ? (1.f - 0.30f * std::min(1.f, std::max(0.f, p.braSupport))) : 1.f;
            return std::min(3.f, std::max(0.f, p.breastAmt)) * sup;
        }
        case SG_BUTT: {
            const float sup = (p.hasTightBottom ? 0.80f : 1.0f) * (p.seated ? 0.20f : 1.0f);
            return std::min(3.f, std::max(0.f, p.buttAmt)) * sup;
        }
        case SG_BELLY:  return std::min(2.f, std::max(0.f, p.bellyAmt));
        case SG_THIGH: {
            const float pAttn = p.seated ? 0.20f : (p.postureFlex > 0.20f ? (1.f - 0.45f * std::min(1.f, p.postureFlex)) : 1.0f);
            const float sup = (p.hasTightBottom ? 0.82f : 1.0f) * pAttn;
            return std::min(2.f, std::max(0.f, p.thighAmt)) * sup;
        }
        case SG_CLOTH: {
            const float sup = p.seated ? 0.25f : 1.0f;
            return std::min(2.f, std::max(0.f, p.clothSway)) * sup;
        }
        case SG_ARM: {
            const float sup = (p.hasSleeves ? 0.72f : 1.0f) * (p.seated ? 0.40f : 1.0f);
            return std::min(1.5f, std::max(0.f, p.armAmt)) * sup;
        }
        default:        return 0.f;
    }
}

// Compute smoothed dt matching HeavyWeight 0x18002cd4c..0x18002cdbb
inline bool computeDt(PhysicsRuntime& rt, double nowSec, float& outDt, bool& outFresh) {
    outDt = 0.f;
    outFresh = false;
    double raw = rt.lastTime > 0.0 ? (nowSec - rt.lastTime) : 0.0;
    if (rt.lastTime > 0.0 && raw >= 0.0 && raw < 0.002) return false;  // duplicate pose pass in same frame
    rt.lastTime = nowSec;
    if (raw <= 0.0 || raw > 0.25) {
        outFresh = true;
        rt.prevDt = 0.f;
        return true;
    }
    float dt = float(raw);
    if (dt > 1.f / 30.f) dt = 1.f / 30.f;
    if (rt.prevDt > 0.f && dt <= rt.prevDt * 2.f && dt >= rt.prevDt * 0.5f) {
        dt = rt.prevDt + (dt - rt.prevDt) * 0.2f;
    }
    rt.prevDt = dt;
    outDt = dt;
    return true;
}

// Step one spring channel toward target object-space anchor `pt` with optional world-motion acceleration `motion`.
inline void stepSpring(SpringState& s, int id, const float pt[3], float dt, bool fresh,
                       const PhysicsParams& p, const PedMotion& motion, float gravitySagMult) {
    const int grp = groupOfSpring(id);
    float amt = amountOf(p, grp);
    // Chest-to-chest NPC contact damps breast/belly extreme displacement so the torso stays soft
    // against another body instead of pushing through it.
    if (p.interacting && (grp == SG_BREAST || grp == SG_BELLY))
        amt *= 1.f - 0.35f * std::clamp(p.npcContact, 0.f, 1.f);
    if (amt <= 1e-4f || p.ragdoll || !std::isfinite(pt[0] + pt[1] + pt[2])) {
        s.x[0] = pt[0]; s.x[1] = pt[1]; s.x[2] = pt[2];
        s.v[0] = s.v[1] = s.v[2] = 0.f;
        s.out[0] = s.out[1] = s.out[2] = 0.f;
        s.init = std::isfinite(pt[0] + pt[1] + pt[2]);
        return;
    }

    const float dx = s.x[0] - pt[0], dy = s.x[1] - pt[1], dz = s.x[2] - pt[2];
    if (fresh || !s.init || !std::isfinite(dx + dy + dz) || (dx * dx + dy * dy + dz * dz) > 0.09f) {
        s.x[0] = pt[0]; s.x[1] = pt[1]; s.x[2] = pt[2];
        s.v[0] = s.v[1] = s.v[2] = 0.f;
        s.out[0] = s.out[1] = s.out[2] = 0.f;
        s.init = true;
        return;
    }

    const float soft   = std::min(1.f, std::max(0.f, grp == SG_BELLY ? p.bellySoft : p.bodySoft));
    const float settle = std::min(1.f, std::max(0.f, grp == SG_BELLY ? p.bellySettle : p.bodySettle));
    float hz   = 6.0f - 3.5f * soft;
    float zeta = 0.45f - 0.37f * settle;
    if (grp == SG_BREAST && p.hasBra) hz *= (1.f + 0.25f * std::min(1.f, std::max(0.f, p.braSupport)));
    if (grp == SG_BELLY) hz *= (id == SP_BELLY_LO ? 1.0f : 1.15f);
    if (grp == SG_THIGH) { hz = 7.0f - 2.5f * soft; zeta = 0.50f - 0.25f * settle; }
    if (grp == SG_CLOTH) { hz = 3.2f - 1.2f * soft; zeta = 0.28f - 0.14f * settle; }
    if (grp == SG_ARM)   { hz = 7.5f - 2.5f * soft; zeta = 0.52f - 0.24f * settle; }
    // Mass-scaled heavy adipose tissue inertia (XPBD / KawaiiPhysics omega_n = sqrt(k/m))
    const float massN = std::min(2.5f, std::max(0.f, p.fatMassNorm));
    if (grp != SG_CLOTH && massN > 0.10f) {
        const float massScale = std::sqrt(1.f + 0.42f * massN);
        hz /= massScale;
        zeta = std::min(0.85f, zeta + 0.06f * std::min(1.5f, massN));
    }

    const float w = 6.2831853f * hz;
    const float kBase = w * w;
    const float cBase = 2.f * zeta * w;

    // Anisotropic stiffness: slightly tighter laterally (X), softer vertically (Z)
    const float kAxis[3] = {kBase * 1.15f, kBase * 0.95f, kBase * 0.85f};
    const float cAxis[3] = {cBase * 1.05f, cBase * 1.00f, cBase * 0.95f};

    // World-space inertial coupling (ped-local acceleration -> opposite spring force)
    float extA[3] = {0.f, 0.f, 0.f};
    if (motion.valid && p.worldImpulse > 1e-4f) {
        const float wi = std::min(2.f, std::max(0.f, p.worldImpulse)) * (p.inVehicle ? 0.35f : 1.0f) * (p.interacting ? 0.55f : 1.0f);
        const float coup = (grp == SG_CLOTH ? 0.014f : (grp == SG_ARM ? 0.0035f : (grp == SG_THIGH ? 0.004f : (grp == SG_BELLY ? 0.009f : 0.011f)))) * wi;
        // Clamp injected acceleration strictly so extreme collisions/explosions never explode the spring
        const float ax = std::min(25.f, std::max(-25.f, motion.aLocal[0]));
        const float ay = std::min(25.f, std::max(-25.f, motion.aLocal[1]));
        const float az = std::min(25.f, std::max(-25.f, motion.aLocal[2]));
        extA[0] = -ax * coup * kBase;
        extA[1] = -ay * coup * kBase;
        extA[2] = -az * coup * kBase;
        // Subtle rotational sway from turning yaw rate
        const float yr = std::min(12.f, std::max(-12.f, motion.yawRate));
        if (grp == SG_BREAST) extA[0] += yr * 0.006f * wi * kBase;
        else if (grp == SG_BUTT) extA[0] -= yr * 0.005f * wi * kBase;
        else if (grp == SG_CLOTH) extA[0] -= yr * (id == SP_CLOTH_LOWER ? 0.010f : 0.006f) * wi * kBase;
    }

    const int steps = std::max(1, int(std::ceil(dt * 240.0f)));
    const float h = dt / float(steps);
    for (int st = 0; st < steps; ++st) {
        for (int a = 0; a < 3; ++a) {
            const float acc = -kAxis[a] * (s.x[a] - pt[a]) - cAxis[a] * s.v[a] + extA[a];
            s.v[a] += acc * h;
            s.x[a] += s.v[a] * h;
        }
    }

    // Raw displacement scaled by slider amount + subtle static gravity sag (-Z)
    float off[3] = {
        (s.x[0] - pt[0]) * amt,
        (s.x[1] - pt[1]) * amt,
        (s.x[2] - pt[2]) * amt,
    };
    if (gravitySagMult > 0.f && (grp == SG_BREAST || grp == SG_BELLY)) {
        float sagBase = (grp == SG_BREAST ? 0.008f : 0.006f) * soft * std::min(1.5f, amt) * gravitySagMult;
        if (grp == SG_BELLY) sagBase *= std::max(0.15f, 1.f - 0.85f * std::min(1.f, std::max(0.f, p.postureFlex)));
        const float braAtten = (grp == SG_BREAST && p.hasBra) ? (1.f - 0.65f * std::min(1.f, std::max(0.f, p.braSupport))) : 1.f;
        off[2] -= sagBase * braAtten;
    }
    if (grp == SG_BELLY && p.postureFlex > 0.20f) {
        const float pf = std::min(1.f, std::max(0.f, p.postureFlex));
        const float minZ = -(0.010f + 0.065f * (1.f - pf));
        if (off[2] < minZ) off[2] = minZ;
    }

    const float len = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
    if (!std::isfinite(len)) {
        s.init = false;
        s.out[0] = s.out[1] = s.out[2] = 0.f;
        return;
    }

    // Smooth tanhf asymptotic ceiling (verified from HeavyWeight 0x18002d09a)
    const float maxD = maxDispOf(grp);
    if (len > 1e-6f) {
        const float sat = maxD * std::tanh(len / maxD) / len;
        off[0] *= sat;
        off[1] *= sat;
        off[2] *= sat;
    }
    s.out[0] = off[0];
    s.out[1] = off[1];
    s.out[2] = off[2];
}

// Map a garment bone name (gm_bra_*, gm_u01_*, gm_u02_*, gm_l01_*, gm_srfl_*) to spring channel(s) and follow weight.
inline bool garmentFollowOf(const char* rawName, int& spA, int& spB, float& weight) {
    spA = -1; spB = -1; weight = 0.f;
    if (!rawName || !rawName[0]) return false;
    std::string s = rawName;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    auto has = [&](const char* k) { return s.find(k) != std::string::npos; };
    auto ends = [&](const char* k) {
        const size_t l = std::strlen(k);
        return s.size() >= l && s.compare(s.size() - l, l, k) == 0;
    };

    if (has("gm_bra_l_")) { spA = SP_BREAST_L; weight = 1.00f; return true; }
    if (has("gm_bra_r_")) { spA = SP_BREAST_R; weight = 1.00f; return true; }
    if (has("gm_bra_c_")) { spA = SP_BREAST_L; spB = SP_BREAST_R; weight = 0.70f; return true; }

    const bool isOuter = has("gm_u02_");
    const float breastW = isOuter ? 0.70f : 0.80f;
    if (has("_l_bust_") || has("spine4_lf") || has("spine5_lf") || has("spine6_lf")) { spA = SP_BREAST_L; weight = breastW; return true; }
    if (has("_r_bust_") || has("spine4_rf") || has("spine5_rf") || has("spine6_rf")) { spA = SP_BREAST_R; weight = breastW; return true; }
    if (has("spine4_cf") || has("spine5_cf") || has("spine6_cf")) { spA = SP_BREAST_L; spB = SP_BREAST_R; weight = breastW * 0.75f; return true; }
    if (has("spine3_lf")) { spA = SP_BREAST_L; weight = breastW * 0.56f; return true; }
    if (has("spine3_rf")) { spA = SP_BREAST_R; weight = breastW * 0.56f; return true; }
    if (has("spine3_cf")) { spA = SP_BREAST_L; spB = SP_BREAST_R; weight = breastW * 0.48f; return true; }
    if (ends("spine4_l") || has("spine4_l_") || ends("spine5_l") || has("spine5_l_")) { spA = SP_BREAST_L; weight = 0.42f; return true; }
    if (ends("spine4_r") || has("spine4_r_") || ends("spine5_r") || has("spine5_r_")) { spA = SP_BREAST_R; weight = 0.42f; return true; }

    if (has("thighbutt")) {
        if (has("_l_")) { spA = SP_BUTT_L; weight = 0.95f; return true; }
        if (has("_r_")) { spA = SP_BUTT_R; weight = 0.95f; return true; }
    }
    if (has("pelvis_lb") || has("l_thigh01_cb")) { spA = SP_BUTT_L; weight = 0.80f; return true; }
    if (has("pelvis_rb") || has("r_thigh01_cb")) { spA = SP_BUTT_R; weight = 0.80f; return true; }
    if (has("pelvis_cb")) { spA = SP_BUTT_L; spB = SP_BUTT_R; weight = 0.65f; return true; }

    // Belly front & sides (spine0/1/2 + pelvis front)
    if (has("spine0_cf") || has("spine0_lf") || has("spine0_rf") ||
        has("spine1_cf") || has("spine1_lf") || has("spine1_rf") ||
        has("pelvis_cf") || has("pelvis_lf") || has("pelvis_rf")) {
        spA = SP_BELLY_LO;
        weight = isOuter ? 0.78f : 0.90f;
        return true;
    }
    if (has("spine2_cf") || has("spine2_lf") || has("spine2_rf")) {
        spA = SP_BELLY_HI;
        weight = isOuter ? 0.68f : 0.78f;
        return true;
    }
    if (has("spine0_l") || has("spine0_r") || has("spine1_l") || has("spine1_r")) {
        spA = SP_BELLY_LO;
        weight = 0.45f;
        return true;
    }
    if (has("spine2_l") || has("spine2_r")) {
        spA = SP_BELLY_HI;
        weight = 0.40f;
        return true;
    }
    if (has("spine0_lb") || has("spine0_rb") || has("spine1_lb") || has("spine1_rb")) {
        spA = SP_BELLY_LO;
        weight = 0.35f;
        return true;
    }
    if (has("spine2_lb") || has("spine2_rb")) {
        spA = SP_BELLY_HI;
        weight = 0.30f;
        return true;
    }

    // Thighs (lower garments)
    if (has("l_thigh01_") || has("l_thigh02_")) { spA = SP_THIGH_L; weight = 0.75f; return true; }
    if (has("r_thigh01_") || has("r_thigh02_")) { spA = SP_THIGH_R; weight = 0.75f; return true; }
    // Upper arm sleeves
    if (has("l_upperarm")) { spA = SP_ARM_L; weight = isOuter ? 0.60f : 0.72f; return true; }
    if (has("r_upperarm")) { spA = SP_ARM_R; weight = isOuter ? 0.60f : 0.72f; return true; }
    return false;
}

inline bool clothDragOf(const char* rawName, int& spCloth, float& weight) {
    spCloth = -1;
    weight = 0.f;
    if (!rawName || !rawName[0]) return false;
    std::string s = rawName;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    auto has = [&](const char* k) { return s.find(k) != std::string::npos; };

    if (has("neck") || has("trap") || has("clavicle") || has("armpit")) return false;

    const bool isU02 = has("gm_u02_");
    const bool isU01 = has("gm_u01_");
    if (has("hem") || has("knee") || has("thigh02") || has("gm_srfl_")) {
        spCloth = SP_CLOTH_LOWER;
        weight = 0.85f;
        return true;
    }
    if (has("thigh01") || (isU02 && (has("pelvis") || has("spine0")))) {
        spCloth = SP_CLOTH_LOWER;
        weight = 0.60f;
        return true;
    }
    if ((isU02 && (has("spine1") || has("spine2") || has("upperarm02"))) ||
        (isU01 && (has("pelvis") || has("spine0")))) {
        spCloth = SP_CLOTH_UPPER;
        weight = 0.55f;
        return true;
    }
    return false;
}

inline void sampleSpring(const float swing[SP_COUNT][3], int spA, int spB, float weight, float out[3]) {
    if (spA < 0 || spA >= SP_COUNT || weight <= 0.f) {
        out[0] = out[1] = out[2] = 0.f;
        return;
    }
    if (spB >= 0 && spB < SP_COUNT) {
        out[0] = (swing[spA][0] + swing[spB][0]) * 0.5f * weight;
        out[1] = (swing[spA][1] + swing[spB][1]) * 0.5f * weight;
        out[2] = (swing[spA][2] + swing[spB][2]) * 0.5f * weight;
    } else {
        out[0] = swing[spA][0] * weight;
        out[1] = swing[spA][1] * weight;
        out[2] = swing[spA][2] * weight;
    }
}

// Project out any inward radial component from secondary cloth sway so hems/tails never clip through skin
inline void projectOutwardClothSway(const float jlCloth[3], float by, float bz, float out[3]) {
    out[0] = jlCloth[0];
    out[1] = jlCloth[1];
    out[2] = jlCloth[2];
    const float r = std::sqrt(by * by + bz * bz);
    if (!std::isfinite(r) || r < 0.01f) return;
    const float uy = by / r;
    const float uz = bz / r;
    const float radial = out[1] * uy + out[2] * uz;
    if (radial < 0.f) {
        out[1] -= radial * uy;
        out[2] -= radial * uz;
    }
}

}  // namespace bs_physics
