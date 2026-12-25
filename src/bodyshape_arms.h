#pragma once
// Kerosene Body Shape - Geometric Arm-vs-Hip/Butt/Thigh/Belly Collision Solver
// Pure C++17 (no game headers, no thread_local) for standalone unit verification & bodyshape.cpp inclusion.
//
// Collision bone list verified against HeavyWeight.asi v0.27.3 (.rdata @ 0x180069f80, 22 bones per side).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bs_arms {

struct ColliderDef {
    const char* nameL;
    const char* nameR;
    float baseRadius;   // metres, horizontal body surface estimate at 0% fat
    float fatGain;      // extra metres per 1.0 (100%) fat
    float zBand;        // vertical half-height band (metres)
    uint8_t zone;       // 0=belly/waist, 1=hip/pelvis, 2=butt, 3=thigh/knee, 4=chest/ribs
};

// 26-bone-per-side collision table (22 verified HeavyWeight 0x180069f80 + 4 chest/rib side colliders)
constexpr ColliderDef kColliders[] = {
    {"bm_l_hamstrings",  "bm_r_hamstrings",  0.075f, 0.055f, 0.14f, 3},
    {"bm_l_pelvis",      "bm_r_pelvis",      0.080f, 0.060f, 0.13f, 1},
    {"bm_l_quadriceps",  "bm_r_quadriceps",  0.078f, 0.055f, 0.14f, 3},
    {"bm_l_rearspine0",  "bm_r_rearspine0",  0.075f, 0.050f, 0.13f, 0},
    {"bm_l_spine0",      "bm_r_spine0",      0.082f, 0.065f, 0.14f, 0},
    {"bm_l_spine1",      "bm_r_spine1",      0.084f, 0.065f, 0.14f, 0},
    {"bm_l_thigh",       "bm_r_thigh",       0.082f, 0.060f, 0.15f, 3},
    {"bm_l_thighinner",  "bm_r_thighinner",  0.065f, 0.045f, 0.14f, 3},
    {"bm_rearspine1",    "bm_rearspine1",    0.090f, 0.055f, 0.14f, 0},
    {"bm_stomach",       "bm_stomach",       0.095f, 0.080f, 0.16f, 0},
    {"bm_stomach_l_low", "bm_stomach_r_low", 0.085f, 0.075f, 0.15f, 0},
    {"bm_stomach_low",   "bm_stomach_low",   0.092f, 0.080f, 0.15f, 0},
    {"bm_pelvisfront",   "bm_pelvisfront",   0.090f, 0.065f, 0.14f, 1},
    {"bm_pelvisrear",    "bm_pelvisrear",    0.088f, 0.070f, 0.14f, 2},
    {"mh_l_butt",        "mh_r_butt",        0.090f, 0.080f, 0.15f, 2},
    {"mh_l_hipfront",    "mh_r_hipfront",    0.078f, 0.060f, 0.13f, 1},
    {"mh_l_hipside",     "mh_r_hipside",     0.082f, 0.070f, 0.14f, 1},
    {"mh_l_knee",        "mh_r_knee",        0.058f, 0.025f, 0.10f, 3},
    {"mh_l_kneecrease",  "mh_r_kneecrease",  0.055f, 0.020f, 0.10f, 3},
    {"mh_l_thigh",       "mh_r_thigh",       0.080f, 0.058f, 0.15f, 3},
    {"rb_l_thigh02",      "rb_r_thigh02",      0.070f, 0.045f, 0.13f, 3},
    {"rb_l_thigh03",      "rb_r_thigh03",      0.062f, 0.032f, 0.12f, 3},
    {"bm_l_pectoralis",   "bm_r_pectoralis",   0.078f, 0.060f, 0.12f, 4},
    {"bm_l_pectoralislo", "bm_r_pectoralislo", 0.080f, 0.065f, 0.12f, 4},
    {"mh_riblo",          "mh_riblo",          0.086f, 0.065f, 0.13f, 4},
    {"mh_ribmid",         "mh_ribmid",         0.084f, 0.060f, 0.13f, 4},
};
constexpr int kColliderCount = int(sizeof(kColliders) / sizeof(kColliders[0]));

struct PostureMetrics {
    float flex       = 0.f;    // 0 = standing/running, 1 = deep crouch or seated
    float kneeBend   = 0.f;    // 0..1 bilateral knee flexion
    float thighHoriz = 0.f;    // 0..1 bilateral horizontal thigh pitch (sitting / squat)
    bool  seated     = false;  // chair/bench/couch/car sitting detected
};

// Compute bilateral crouch/sit posture from object-space hip (thigh), knee (calf), and ankle (foot) positions.
// Uses std::min(left, right) so single-leg walking/sprinting strides NEVER false-trigger!
inline PostureMetrics computePostureMetrics(const float thighL[3], const float calfL[3], const float footL[3],
                                            const float thighR[3], const float calfR[3], const float footR[3],
                                            bool inVehicle, bool ducking) {
    PostureMetrics pm;
    auto legMetrics = [](const float T[3], const float K[3], const float F[3], float& outKnee, float& outHoriz) -> bool {
        const float tx = K[0] - T[0], ty = K[1] - T[1], tz = K[2] - T[2];
        const float cx = F[0] - K[0], cy = F[1] - K[1], cz = F[2] - K[2];
        const float tl = std::sqrt(tx * tx + ty * ty + tz * tz);
        const float cl = std::sqrt(cx * cx + cy * cy + cz * cz);
        if (!std::isfinite(tl + cl) || tl < 0.08f || cl < 0.08f) return false;
        const float cosKnee = (tx * cx + ty * cy + tz * cz) / (tl * cl);
        // Standing: cosKnee ~ 0.95..1.0; Crouch/Sit (65..135 deg): cosKnee ~ +0.42..-0.70
        outKnee = std::min(1.f, std::max(0.f, (0.86f - cosKnee) / 0.80f));
        // Standing: -tz/tl ~ 0.92..1.0; Seated/deep squat: -tz/tl ~ -0.15..+0.45
        const float downThigh = -tz / tl;
        outHoriz = std::min(1.f, std::max(0.f, (0.72f - downThigh) / 0.62f));
        return true;
    };
    float kL = 0.f, hL = 0.f, kR = 0.f, hR = 0.f;
    const bool okL = legMetrics(thighL, calfL, footL, kL, hL);
    const bool okR = legMetrics(thighR, calfR, footR, kR, hR);
    if (okL && okR) {
        // Bilateral min prevents false triggers during running/walking single-leg strides
        pm.kneeBend   = std::min(kL, kR);
        pm.thighHoriz = std::min(hL, hR);
    }
    pm.flex = std::max(pm.kneeBend, pm.thighHoriz);
    if (ducking && pm.flex < 0.75f) pm.flex = 0.75f;
    if (inVehicle) {
        pm.flex = 1.0f;
        pm.seated = true;
    } else if (pm.thighHoriz > 0.55f && pm.kneeBend > 0.45f) {
        pm.seated = true;
    }
    return pm;
}

struct ColliderSample {
    float pos[3] = {};
    float radius = 0.08f;
    float zBand = 0.14f;
    uint8_t zone = 0; // 0=belly/waist, 1=hip/pelvis, 2=butt, 3=thigh/knee, 4=chest/ribs
    bool  valid = false;
};

struct ArmInput {
    float shoulder[3] = {};
    float elbow[3] = {};
    float hand[3] = {};
    float latOut[2] = {};     // unit XY vector pointing outward for this side
    float armRadius = 0.055f; // upper arm / forearm effective radius (metres)
    float gapMeters = 0.0f;   // user's arm_gap / arm_gap_no_muscle (metres, -0.10..+0.15)
    float minOutRad = 0.0f;   // Arms Out minimum angle (radians)
    float autoWidthRad = 0.f; // auto width + manual arm_angle (radians)
    float postureFlex = 0.f;  // 0 = standing, 1 = crouched/seated
    bool  inVehicle   = false;// true when sitting in or entering a vehicle (keep hands on wheel/door)
    bool  interacting = false;// true while the ped interacts with objects/weapons/props/NPCs (release arm abduction)
    bool  enabled = false;    // Arms Avoid Hips geometric check enabled
};

struct ArmSmoothState {
    float collRad = 0.f;
    bool  init = false;
};

inline float armDownFactor(const float shoulder[3], const float elbow[3], const float hand[3]) {
    const float ax = elbow[0] - shoulder[0], ay = elbow[1] - shoulder[1], az = elbow[2] - shoulder[2];
    const float al = std::sqrt(ax * ax + ay * ay + az * az);
    if (!std::isfinite(al) || al < 0.05f) return 0.f;
    const float downUpper = std::min(1.f, std::max(0.f, -az / al));

    const float fx = hand[0] - elbow[0], fy = hand[1] - elbow[1], fz = hand[2] - elbow[2];
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!std::isfinite(fl) || fl < 0.05f) return downUpper;
    const float foreDown = std::min(1.f, std::max(0.f, (-(fz / fl) - 0.10f) / 0.55f));
    return downUpper * foreDown;
}

// Evaluate required outward abduction angle (radians) for one arm against live collider positions.
// Uses 5 sample points along upper-arm and forearm, checks Z-overlap and horizontal penetration,
// and applies temporal slew smoothing so motion never pops or jitters.
inline float solveArmOutRad(const ArmInput& in, const ColliderSample* cols, int nCols,
                            ArmSmoothState& st, float dt, bool ragdoll) {
    if (ragdoll) {
        st.collRad = 0.f;
        st.init = false;
        return 0.f;
    }
    if (in.inVehicle) {
        if (!st.init || dt <= 0.f || dt > 0.25f) {
            st.collRad = 0.f;
            st.init = true;
        } else {
            const float maxDn = 3.5f * dt;
            st.collRad = (st.collRad > maxDn) ? (st.collRad - maxDn) : 0.f;
        }
        return 0.f;
    }
    if (in.interacting) {
        // Interaction safety: smoothly release any arm abduction so arms stay natural while holding/using
        // objects, weapons or props, or contacting another NPC. collRad decays toward 0 so the release
        // and the later re-engagement both smooth instead of popping.
        if (!st.init || dt <= 0.f || dt > 0.25f) {
            st.collRad = 0.f;
            st.init = true;
        } else {
            const float maxDn = 3.5f * dt;
            st.collRad = (st.collRad > maxDn) ? (st.collRad - maxDn) : 0.f;
        }
        return 0.f;
    }
    auto computeDown = [](const float sh[3], const float el[3], const float ha[3], float& outUpper, float& outFore) {
        outUpper = outFore = 0.f;
        const float ax = el[0] - sh[0], ay = el[1] - sh[1], az = el[2] - sh[2];
        const float al = std::sqrt(ax * ax + ay * ay + az * az);
        if (!std::isfinite(al) || al < 0.05f) return;
        outUpper = std::min(1.f, std::max(0.f, -az / al));
        const float fx = ha[0] - el[0], fy = ha[1] - el[1], fz = ha[2] - el[2];
        const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
        if (!std::isfinite(fl) || fl < 0.05f) { outFore = outUpper; return; }
        const float fd = std::min(1.f, std::max(0.f, (-(fz / fl) - 0.10f) / 0.55f));
        outFore = outUpper * fd;
    };
    float downUpper = 0.f, downFore = 0.f;
    computeDown(in.shoulder, in.elbow, in.hand, downUpper, downFore);
    const float flex = std::min(1.f, std::max(0.f, in.postureFlex));
    const float upperGate = (flex > 0.05f) ? std::max(downFore, downUpper * flex) : downFore;
    float rawCollRad = 0.f;

    if (in.enabled && upperGate > 0.05f && cols && nCols > 0) {
        // 6 sample points along arm: 4 upper-arm (rib/chest to elbow), 2 forearm/wrist
        const float pts[6][3] = {
            {in.shoulder[0] + (in.elbow[0] - in.shoulder[0]) * 0.28f,
             in.shoulder[1] + (in.elbow[1] - in.shoulder[1]) * 0.28f,
             in.shoulder[2] + (in.elbow[2] - in.shoulder[2]) * 0.28f},
            {in.shoulder[0] + (in.elbow[0] - in.shoulder[0]) * 0.52f,
             in.shoulder[1] + (in.elbow[1] - in.shoulder[1]) * 0.52f,
             in.shoulder[2] + (in.elbow[2] - in.shoulder[2]) * 0.52f},
            {in.shoulder[0] + (in.elbow[0] - in.shoulder[0]) * 0.76f,
             in.shoulder[1] + (in.elbow[1] - in.shoulder[1]) * 0.76f,
             in.shoulder[2] + (in.elbow[2] - in.shoulder[2]) * 0.76f},
            {in.elbow[0], in.elbow[1], in.elbow[2]},
            {in.elbow[0] + (in.hand[0] - in.elbow[0]) * 0.50f,
             in.elbow[1] + (in.hand[1] - in.elbow[1]) * 0.50f,
             in.elbow[2] + (in.hand[2] - in.elbow[2]) * 0.50f},
            {in.hand[0], in.hand[1], in.hand[2]},
        };
        const float sampleRadii[6] = {
            in.armRadius * 1.02f,
            in.armRadius * 1.00f,
            in.armRadius * 0.94f,
            in.armRadius * 0.88f,
            in.armRadius * 0.78f,
            in.armRadius * 0.70f,
        };

        for (int p = 0; p < 6; ++p) {
            const float ptDown = (p < 3 && flex > 0.05f) ? upperGate : downFore;
            if (ptDown <= 0.05f) continue;
            const float px = pts[p][0], py = pts[p][1], pz = pts[p][2];
            const float lx = px - in.shoulder[0], ly = py - in.shoulder[1], lz = pz - in.shoulder[2];
            const float lever = std::max(0.12f, std::sqrt(lx * lx + ly * ly + lz * lz));
            for (int c = 0; c < nCols; ++c) {
                const ColliderSample& cs = cols[c];
                if (!cs.valid) continue;
                if (std::fabs(pz - cs.pos[2]) > cs.zBand) continue;
                const float dx = px - cs.pos[0];
                const float dy = py - cs.pos[1];
                // Only deflect arms on the outward-lateral hemisphere (avoid pushing backwards through ribs)
                const float outwardProj = dx * in.latOut[0] + dy * in.latOut[1];
                if (outwardProj < -0.04f) continue;
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float need = sampleRadii[p] + cs.radius + in.gapMeters;
                const float pen = need - dist;
                if (pen > 0.001f) {
                    const float zoneWeight = (p >= 3 && flex > 0.05f && cs.zone == 3) ? (1.f - 0.85f * flex) : 1.0f;
                    const float req = std::atan2(pen, lever) * ptDown * zoneWeight;
                    if (req > rawCollRad) rawCollRad = req;
                }
            }
        }
        rawCollRad = std::min(rawCollRad, 0.85f);  // cap geometric deflection at ~48.7 deg
    }

    // Temporal slew smoothing (faster outward to prevent clipping, gentler inward for fluid recovery)
    if (!st.init || dt <= 0.f || dt > 0.25f) {
        st.collRad = rawCollRad;
        st.init = true;
    } else {
        const float maxUp = 3.5f * dt;
        const float maxDn = 2.2f * dt;
        const float diff = rawCollRad - st.collRad;
        if (diff > maxUp) st.collRad += maxUp;
        else if (diff < -maxDn) st.collRad -= maxDn;
        else st.collRad = rawCollRad;
    }

    const float stanceAttn = 1.f - 0.45f * flex;
    const float baseDown = (flex > 0.05f) ? std::max(downFore, downUpper * 0.5f * flex) : downFore;
    const float minOut = in.minOutRad * baseDown * stanceAttn;
    const float autoW  = in.autoWidthRad * baseDown * stanceAttn;
    const float base = std::max(minOut, autoW);
    const float combined = std::max(base, minOut + st.collRad);
    const float withColl = std::max(combined, autoW + st.collRad);
    constexpr float kMaxRad = 55.f * (3.14159265f / 180.f);
    return std::min(kMaxRad, std::max(0.f, withColl));
}

// Natural forearm gravity counter-relaxation when standing with abducted upper arms.
// Keeps forearms and hands hanging straight down instead of stiffly splayed in an A-pose,
// while verifying clearance against colliders so hands never clip back into hips/thighs.
inline float solveForearmRelaxRad(const ArmInput& in, float upperAng,
                                  const ColliderSample* cols, int nCols,
                                  float dt, ArmSmoothState& foreSt, bool ragdoll) {
    if (ragdoll) {
        foreSt.collRad = 0.f;
        foreSt.init = false;
        return 0.f;
    }
    if (in.inVehicle) {
        if (!foreSt.init || dt <= 0.f || dt > 0.25f) {
            foreSt.collRad = 0.f;
            foreSt.init = true;
        } else {
            const float maxDn = 3.5f * dt;
            foreSt.collRad = (foreSt.collRad > maxDn) ? (foreSt.collRad - maxDn) : 0.f;
        }
        return 0.f;
    }
    if (in.interacting) {
        // Interaction safety: release the natural forearm hang while interacting so the hand stays with
        // the held object / weapon / prop instead of swinging back into the body.
        if (!foreSt.init || dt <= 0.f || dt > 0.25f) {
            foreSt.collRad = 0.f;
            foreSt.init = true;
        } else {
            const float maxDn = 3.5f * dt;
            foreSt.collRad = (foreSt.collRad > maxDn) ? (foreSt.collRad - maxDn) : 0.f;
        }
        return 0.f;
    }

    const float flex = std::min(1.f, std::max(0.f, in.postureFlex));
    float rawRelax = 0.f;
    if (upperAng > 0.12f && flex < 0.35f) {
        const float fx = in.hand[0] - in.elbow[0];
        const float fy = in.hand[1] - in.elbow[1];
        const float fz = in.hand[2] - in.elbow[2];
        const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
        const float foreDown = (std::isfinite(fl) && fl >= 0.05f)
            ? std::min(1.f, std::max(0.f, (-(fz / fl) - 0.10f) / 0.55f))
            : 0.f;
        if (foreDown > 0.45f) {
            const float stanceW = 1.f - flex / 0.35f;
            const float foreW = std::min(1.f, (foreDown - 0.45f) / 0.45f);
            rawRelax = std::min(0.28f, (upperAng - 0.10f) * 0.48f) * foreW * stanceW;

            if (rawRelax > 1e-4f && in.enabled && cols && nCols > 0) {
                const float su = std::sin(upperAng), cu = std::cos(upperAng);
                const float sEx = in.elbow[0] - in.shoulder[0];
                const float sEy = in.elbow[1] - in.shoulder[1];
                const float sEz = in.elbow[2] - in.shoulder[2];
                const float eLen = std::sqrt(sEx * sEx + sEy * sEy + sEz * sEz);
                const float sHx = in.hand[0] - in.shoulder[0];
                const float sHy = in.hand[1] - in.shoulder[1];
                const float sHz = in.hand[2] - in.shoulder[2];
                const float hLen = std::sqrt(sHx * sHx + sHy * sHy + sHz * sHz);
                const float eP[3] = {
                    in.elbow[0] + in.latOut[0] * (su * eLen),
                    in.elbow[1] + in.latOut[1] * (su * eLen),
                    in.elbow[2] + (cu - 1.f) * sEz,
                };
                const float hP[3] = {
                    in.hand[0] + in.latOut[0] * (su * hLen),
                    in.hand[1] + in.latOut[1] * (su * hLen),
                    in.hand[2] + (cu - 1.f) * sHz,
                };
                const float testPts[2][3] = {
                    {0.5f * (eP[0] + hP[0]), 0.5f * (eP[1] + hP[1]), 0.5f * (eP[2] + hP[2])},
                    {hP[0], hP[1], hP[2]},
                };
                const float testR[2] = {in.armRadius * 0.78f, in.armRadius * 0.70f};
                const float testLever[2] = {0.5f * fl, fl};

                for (int p = 0; p < 2 && rawRelax > 1e-4f; ++p) {
                    const float lever = testLever[p];
                    const float invShift = std::sin(rawRelax) * lever;
                    const float px = testPts[p][0] - in.latOut[0] * invShift;
                    const float py = testPts[p][1] - in.latOut[1] * invShift;
                    const float pz = testPts[p][2];
                    for (int c = 0; c < nCols; ++c) {
                        const ColliderSample& cs = cols[c];
                        if (!cs.valid) continue;
                        if (std::fabs(pz - cs.pos[2]) > cs.zBand) continue;
                        const float dx = px - cs.pos[0];
                        const float dy = py - cs.pos[1];
                        const float outwardProj = dx * in.latOut[0] + dy * in.latOut[1];
                        if (outwardProj < -0.04f) continue;
                        const float dist = std::sqrt(dx * dx + dy * dy);
                        const float pen = (testR[p] + cs.radius + in.gapMeters) - dist;
                        if (pen > 0.001f) {
                            const float back = std::atan2(pen, std::max(0.12f, lever));
                            rawRelax = std::max(0.f, rawRelax - back);
                            if (rawRelax <= 1e-4f) break;
                        }
                    }
                }
            }
        }
    }

    if (!foreSt.init || dt <= 0.f || dt > 0.25f) {
        foreSt.collRad = rawRelax;
        foreSt.init = true;
    } else {
        const float maxUp = 2.8f * dt;
        const float maxDn = 3.5f * dt;
        const float diff = rawRelax - foreSt.collRad;
        if (diff > maxUp) foreSt.collRad += maxUp;
        else if (diff < -maxDn) foreSt.collRad -= maxDn;
        else foreSt.collRad = rawRelax;
    }
    return std::max(0.f, foreSt.collRad);
}

}  // namespace bs_arms
