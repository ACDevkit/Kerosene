// Standalone unit test for Kerosene Body Shape pure-C++17 modules:
//   - bodyshape_garments.h
//   - bodyshape_physics.h
//   - bodyshape_arms.h
//   - Slot-cache blend-guard idempotency check
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "../src/bodyshape_garments.h"
#include "../src/bodyshape_physics.h"
#include "../src/bodyshape_arms.h"

static int g_fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s (line %d)\n", msg, __LINE__); ++g_fails; } } while (0)

static void testGarments() {
    bs_garments::GarmentDB db;
    // Self-contained temporary garments.ini fixture so the test runs on any machine without local mod files.
    const std::string tmpNarrow = "kerosene_bodyshape_selftest_garments.ini";
    const std::wstring basePath(tmpNarrow.begin(), tmpNarrow.end());
    {
        std::ofstream fp(tmpNarrow, std::ios::binary);
        CHECK(fp.is_open(), "create temp garments.ini fixture");
        if (fp) {
            fp << "size.dressmini_fr1_004=115\n"
                  "belly.dressmini_fr1_004=10\n"
                  "under.dressmini_fr1_004=15\n"
                  "size.hoodiepullover_fr1_004=120\n"
                  "belly.hoodiepullover_fr1_004=12\n"
                  "arms.hoodiepullover_fr1_004=10\n"
                  "size.tshirtcrewneck_mr1_012=110\n"
                  "belly.tshirtcrewneck_mr1_012=8\n"
                  "arms.tshirtcrewneck_mr1_012=8\n";
        }
    }
    const bool loaded = db.loadFile(basePath, false);
    std::remove(tmpNarrow.c_str());
    CHECK(loaded, "load temp garments.ini fixture");
    std::printf("INFO: loaded %zu garment entries from temp garments.ini fixture\n", db.baseCount());
    CHECK(db.baseCount() == 3, "temp garments.ini fixture loaded 3 entries");

    // Verify known overrides (explicit 0 must be preserved as present!)
    bs_garments::GarmentTuning ov;
    if (db.lookup("dressmini_fr1_004", ov)) {
        std::printf("INFO: dressmini_fr1_004 mask=0x%X size=%.1f belly=%.1f under=%.1f chest=%.1f butt=%.1f hips=%.1f love=%.1f\n",
                    ov.mask, ov.size, ov.belly, ov.under, ov.chest, ov.butt, ov.hips, ov.love);
    }
    if (db.lookup("hoodiepullover_fr1_004", ov)) {
        std::printf("INFO: hoodiepullover_fr1_004 mask=0x%X size=%.1f belly=%.1f under=%.1f arms=%.1f\n",
                    ov.mask, ov.size, ov.belly, ov.under, ov.arms);
    }
    if (db.lookup("tshirtcrewneck_mr1_012", ov)) {
        std::printf("INFO: tshirtcrewneck_mr1_012 mask=0x%X size=%.1f belly=%.1f under=%.1f arms=%.1f\n",
                    ov.mask, ov.size, ov.belly, ov.under, ov.arms);
    }

    // Explicit =0 override test via parseText
    bs_garments::GarmentDB db0;
    db0.parseText("size.tshirtcrewneck_mr1_012=0\nbelly.hoodiepullover_fr1_004=0\n", true);
    bs_garments::WornGarment wgT;
    wgT.name = "tshirtcrewneck_mr1_012";
    wgT.cls = bs_garments::classifyGarmentName(wgT.name);
    bs_garments::ZoneFatLevels fat250{2.5f, 2.5f, 2.5f, 2.5f, 0.5f};
    const auto ef0 = bs_garments::computeEffectiveFit({wgT}, false, false, false, false, false, false, false, false, fat250, db0, true);
    CHECK(ef0.sizeUpperPct == 0.f, "explicit size=0 override must not fall back to auto size");

    // Verify belly & hip-puff weight rules
    CHECK(std::fabs(bs_garments::bellyWeightOf("gm_u01_c_spine1_cf") - 1.0f) < 1e-4f, "spine1_cf belly weight 1.0");
    CHECK(std::fabs(bs_garments::bellyWeightOf("gm_u01_c_spine0_l") - 0.4f) < 1e-4f, "spine0_l belly weight 0.4");
    CHECK(std::fabs(bs_garments::bellyWeightOf("gm_u01_c_pelvis_rf") - 0.7f) < 1e-4f, "pelvis_rf belly weight 0.7");
    CHECK(std::fabs(bs_garments::bellyWeightOf("gm_u01_c_spine3_cf") - 0.4f) < 1e-4f, "spine3_cf belly weight 0.4");
    CHECK(std::fabs(bs_garments::hipPuffWeightOf("gm_l01_c_pelvis_lb") - 1.0f) < 1e-4f, "pelvis_lb hip puff 1.0");
    CHECK(std::fabs(bs_garments::hipPuffWeightOf("gm_l01_l_thighbutt_cb") - 0.7f) < 1e-4f, "thighbutt_cb hip puff 0.7");

    // Verify MetaPed category hashes match metaped.cpp kCovering
    CHECK((bs_garments::slotMaskFromMetaPedCat(0xB7174333u) & bs_garments::SLOT_UPPER) != 0, "tshirts hash");
    CHECK((bs_garments::slotMaskFromMetaPedCat(0x1D4C528Au) & bs_garments::SLOT_LOWER) != 0, "pants hash");
    CHECK((bs_garments::slotMaskFromMetaPedCat(0xE067789Fu) & bs_garments::SLOT_DRESS) != 0, "dress hash");
    CHECK((bs_garments::slotMaskFromMetaPedCat(0xA997270Cu) & bs_garments::SLOT_BRA) != 0, "bras hash");
    CHECK((bs_garments::slotMaskFromMetaPedCat(0xB82D0DBAu) & bs_garments::SLOT_OUTER) != 0, "jackets hash");
    CHECK((bs_garments::slotMaskFromMetaPedCat(0x9925C067u)) == bs_garments::SLOT_NONE, "hats is accessory, not covering");

    // Strict uncovered-skin rule: naked = 0% tuck across all 4 zones
    std::vector<bs_garments::WornGarment> empty;
    const auto efNaked = bs_garments::computeEffectiveFit(empty, false, false, false, false, false, false, false, false, fat250, db, true);
    for (int z = 0; z < bs_garments::TZ_COUNT; ++z)
        CHECK(efNaked.tuck[z] == 0.f, "naked tuck must be 0");
    CHECK(efNaked.loveTrimPct == 0.f, "naked loveTrim must be 0");

    // Pants-only at 165% fat: butt & belly covered, chest & arms MUST be 0% tucked
    bs_garments::WornGarment wgPants;
    wgPants.name = "pants_fr1_001";
    wgPants.cls = bs_garments::classifyGarmentName(wgPants.name);
    bs_garments::ZoneFatLevels fat165{1.65f, 1.65f, 1.65f, 1.65f, 0.2f};
    const auto efPants = bs_garments::computeEffectiveFit({wgPants}, false, false, false, false, false, false, false, false, fat165, db, true);
    CHECK(efPants.tuck[bs_garments::TZ_BUTT] > 0.05f, "pants must tuck butt");
    CHECK(efPants.tuck[bs_garments::TZ_CHEST] == 0.f, "pants must NOT tuck chest");
    CHECK(efPants.tuck[bs_garments::TZ_ARMS] == 0.f, "pants must NOT tuck arms");

    // Layered top + jacket at 250%: outer size >= upper size
    bs_garments::WornGarment wgTop, wgJkt;
    wgTop.name = "tshirt_fr1_001"; wgTop.cls = bs_garments::classifyGarmentName(wgTop.name);
    wgJkt.name = "jacket_fr1_001"; wgJkt.cls = bs_garments::classifyGarmentName(wgJkt.name);
    const auto efLayer = bs_garments::computeEffectiveFit({wgTop, wgJkt}, false, false, false, false, false, false, false, false, fat250, db, true);
    CHECK(efLayer.sizeOuterPct >= efLayer.sizeUpperPct, "outer layer size >= inner upper size");
    CHECK(efLayer.tuck[bs_garments::TZ_UNDER] > 0.f && efLayer.tuck[bs_garments::TZ_CHEST] > 0.f && efLayer.tuck[bs_garments::TZ_ARMS] > 0.f, "top+jacket tucks covered zones");
}

static void testPhysics() {
    auto runScenario = [](bool withBra) {
        bs_physics::PhysicsRuntime rt;
        bs_physics::PhysicsParams p;
        p.breastAmt = 3.0f; p.buttAmt = 3.0f; p.bellyAmt = 2.0f; p.thighAmt = 2.0f;
        p.bodySoft = 0.7f; p.bodySettle = 0.8f; p.bellySoft = 0.6f; p.bellySettle = 0.7f;
        p.worldImpulse = 1.0f; p.braSupport = 0.6f; p.garmentFollow = 1.0f;
        p.hasBra = withBra; p.ragdoll = false;

        double t = 10.0;
        float maxBreast = 0.f, maxButt = 0.f, maxBelly = 0.f, maxThigh = 0.f;
        bool allFinite = true;
        for (int f = 0; f < 1000; ++f) {
            double step = 1.0 / 60.0;
            if (f == 50) step = 0.0005;   // sub-2ms duplicate pass skip
            if (f == 120) step = 0.5;     // hitch > 0.25s reset
            t += step;
            float dt = 0.f; bool fresh = false;
            if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;

            bs_physics::PedMotion m;
            m.valid = true;
            if (f >= 200 && f < 220) { m.aLocal[2] = -30.f; m.yawRate = 15.f; }  // landing shock + spin
            if (f >= 400 && f < 460) { m.aLocal[1] = 12.f * std::sin(float(f) * 0.4f); }

            float pt[3] = {0.f, 0.1f, 0.4f};
            if (f == 300) pt[2] += 1.5f;  // teleport > 0.3m
            for (int s = 0; s < bs_physics::SP_COUNT; ++s) {
                bs_physics::stepSpring(rt.sp[s], s, pt, dt, fresh, p, m, 1.0f);
                const float* o = rt.sp[s].out;
                if (!std::isfinite(o[0] + o[1] + o[2])) allFinite = false;
                const float len = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
                const int grp = bs_physics::groupOfSpring(s);
                const float cap = bs_physics::maxDispOf(grp);
                if (len > cap + 1e-4f) allFinite = false;
                if (grp == bs_physics::SG_BREAST) maxBreast = std::max(maxBreast, len);
                if (grp == bs_physics::SG_BUTT)   maxButt   = std::max(maxButt, len);
                if (grp == bs_physics::SG_BELLY)  maxBelly  = std::max(maxBelly, len);
                if (grp == bs_physics::SG_THIGH)  maxThigh  = std::max(maxThigh, len);
            }
        }
        CHECK(allFinite, "physics run finite and within tanhf ceiling");
        CHECK(maxBreast > 0.005f && maxButt > 0.005f && maxBelly > 0.005f && maxThigh > 0.001f, "all spring groups animate");
        return maxBreast;
    };

    const float breastNoBra = runScenario(false);
    const float breastBra   = runScenario(true);
    std::printf("INFO: max shock breast swing noBra=%.4fm withBra=%.4fm\n", breastNoBra, breastBra);

    // Compare bra support under moderate walking/jogging motion (unsaturated regime)
    auto runJog = [](bool withBra) {
        bs_physics::PhysicsRuntime rt;
        bs_physics::PhysicsParams p;
        p.breastAmt = 1.5f; p.buttAmt = 1.5f; p.bellyAmt = 1.0f; p.thighAmt = 1.0f;
        p.bodySoft = 0.5f; p.bodySettle = 0.5f; p.bellySoft = 0.5f; p.bellySettle = 0.5f;
        p.worldImpulse = 1.0f; p.braSupport = 0.8f; p.garmentFollow = 1.0f;
        p.hasBra = withBra; p.ragdoll = false;
        double t = 1.0;
        float peak = 0.f;
        for (int f = 0; f < 300; ++f) {
            t += 1.0 / 60.0;
            float dt = 0.f; bool fresh = false;
            if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;
            bs_physics::PedMotion m; m.valid = true;
            m.aLocal[2] = 3.5f * std::sin(float(f) * 0.25f);
            float pt[3] = {0.f, 0.1f, 0.4f};
            bs_physics::stepSpring(rt.sp[bs_physics::SP_BREAST_L], bs_physics::SP_BREAST_L, pt, dt, fresh, p, m, 1.0f);
            const float* o = rt.sp[bs_physics::SP_BREAST_L].out;
            peak = std::max(peak, std::sqrt(o[0]*o[0] + o[1]*o[1] + o[2]*o[2]));
        }
        return peak;
    };
    const float jogNoBra = runJog(false), jogBra = runJog(true);
    std::printf("INFO: jog breast swing noBra=%.4fm withBra=%.4fm\n", jogNoBra, jogBra);
    CHECK(jogBra < jogNoBra * 0.85f, "bra support must attenuate breast bounce");

    int spA = -1, spB = -1; float w = 0.f;
    CHECK(bs_physics::garmentFollowOf("gm_u01_c_spine1_cf", spA, spB, w) && spA == bs_physics::SP_BELLY_LO && w > 0.5f, "garment follow belly");
    CHECK(bs_physics::garmentFollowOf("gm_bra_l_breast02_c", spA, spB, w) && spA == bs_physics::SP_BREAST_L && w > 0.8f, "garment follow bra");
    CHECK(bs_physics::garmentFollowOf("gm_l01_l_thighbutt_cb", spA, spB, w) && spA == bs_physics::SP_BUTT_L && w > 0.8f, "garment follow butt");
}

static void testArms() {
    bs_arms::ArmSmoothState st;
    bs_arms::ArmInput in;
    in.shoulder[0] = 0.18f; in.shoulder[1] = 0.0f; in.shoulder[2] = 1.40f;
    in.elbow[0]    = 0.19f; in.elbow[1]    = 0.0f; in.elbow[2]    = 1.10f;
    in.hand[0]     = 0.20f; in.hand[1]     = 0.0f; in.hand[2]     = 0.82f;
    in.latOut[0]   = 1.0f;  in.latOut[1]   = 0.0f;
    in.armRadius   = 0.055f;
    in.gapMeters   = 0.01f;
    in.enabled     = true;

    bs_arms::ColliderSample narrow{{0.08f, 0.0f, 0.98f}, 0.04f, 0.15f, 1, true};
    const float angNarrow = bs_arms::solveArmOutRad(in, &narrow, 1, st, 1.f / 60.f, false);
    CHECK(angNarrow < 1e-4f, "narrow hip produces 0 deg deflection");

    bs_arms::ColliderSample wide{{0.12f, 0.0f, 0.98f}, 0.20f, 0.20f, 1, true};
    float angWide = 0.f;
    for (int i = 0; i < 60; ++i) angWide = bs_arms::solveArmOutRad(in, &wide, 1, st, 1.f / 60.f, false);
    std::printf("INFO: wide hip arm deflection = %.2f deg\n", angWide * 57.29578f);
    CHECK(angWide > 0.15f && angWide <= 0.86f, "wide hip pushes arm outward cleanly");

    // Raised arm -> 0 deg
    bs_arms::ArmInput raised = in;
    raised.elbow[0] = 0.48f; raised.elbow[2] = 1.42f;
    raised.hand[0]  = 0.72f; raised.hand[2]  = 1.50f;
    const float angRaised = bs_arms::solveArmOutRad(raised, &wide, 1, st, 0.5f, false);
    CHECK(angRaised < 1e-4f, "raised arm produces 0 deg deflection");
}

static void testBlendGuardIdempotency() {
    auto guard = [](const float* d, const float* off, const float* last, float* base, bool& seen) {
        if (!seen) { base[0] = d[0]; base[1] = d[1]; base[2] = d[2]; return; }
        if (d[0] == last[0] && d[1] == last[1] && d[2] == last[2]) return;
        const float t2 = off[0] * off[0] + off[1] * off[1] + off[2] * off[2];
        bool blended = false;
        if (t2 > 1e-8f) {
            const float dx = d[0] - base[0], dy = d[1] - base[1], dz = d[2] - base[2];
            const float tp = (dx * off[0] + dy * off[1] + dz * off[2]) / t2;
            if (tp > 0.02f && tp < 0.98f) {
                const float px = dx - tp * off[0], py = dy - tp * off[1], pz = dz - tp * off[2];
                if ((px * px + py * py + pz * pz) < 0.008f * 0.008f) blended = true;
            }
        }
        if (!blended) { base[0] = d[0]; base[1] = d[1]; base[2] = d[2]; }
    };
    const float origBase[3] = {0.0f, 0.12f, 0.05f};
    const float off[3] = {0.04f, 0.0f, 0.0f};
    float base[3] = {}, last[3] = {}, buf[3] = {origBase[0], origBase[1], origBase[2]};
    bool seen = false;
    for (int f = 0; f < 20; ++f) {
        if (f > 0 && (f % 2) == 1) {
            // Simulate 50% pose-blend interpolation between origBase and last
            buf[0] = 0.5f * (origBase[0] + last[0]);
            buf[1] = 0.5f * (origBase[1] + last[1]);
            buf[2] = 0.5f * (origBase[2] + last[2]);
        }
        guard(buf, off, last, base, seen);
        buf[0] = base[0] + off[0]; buf[1] = base[1] + off[1]; buf[2] = base[2] + off[2];
        last[0] = buf[0]; last[1] = buf[1]; last[2] = buf[2];
        seen = true;
        CHECK(std::fabs(buf[0] - (origBase[0] + off[0])) < 1e-5f, "no blend drift on X");
        CHECK(std::fabs(buf[1] - (origBase[1] + off[1])) < 1e-5f, "no blend drift on Y");
        CHECK(std::fabs(buf[2] - (origBase[2] + off[2])) < 1e-5f, "no blend drift on Z");
    }
}

static void testRestMorphVector() {
    auto applyMorph = [](const float bt[3], const float restT[3], const float bs[3], const float restS[3],
                         float factor, float capT, float capS, float outT[3], float outS[3]) {
        float offT[3] = {
            (bt[0] - restT[0]) * factor,
            (bt[1] - restT[1]) * factor,
            (bt[2] - restT[2]) * factor,
        };
        const float len = std::sqrt(offT[0] * offT[0] + offT[1] * offT[1] + offT[2] * offT[2]);
        if (len > capT) {
            const float sc = capT / len;
            offT[0] *= sc; offT[1] *= sc; offT[2] *= sc;
        }
        for (int a = 0; a < 3; ++a) {
            outT[a] = bt[a] + offT[a];
            float ds = (bs[a] - restS[a]) * factor;
            ds = std::min(capS, std::max(-capS, ds));
            outS[a] = (bs[a] + ds > 0.25f) ? (bs[a] + ds) : bs[a];
        }
    };

    const float restT[3] = {0.02f, 0.10f, 0.05f};
    const float restS[3] = {1.0f, 1.0f, 1.0f};
    float outT[3], outS[3];

    // 1) bt == restT -> 0.0 mm change even at 60% tuck or 40% expansion
    applyMorph(restT, restT, restS, restS, -0.60f, 0.10f, 0.10f, outT, outS);
    CHECK(std::fabs(outT[0] - restT[0]) < 1e-6f && std::fabs(outT[1] - restT[1]) < 1e-6f && std::fabs(outT[2] - restT[2]) < 1e-6f,
          "restT == bt must produce 0.0 mm tuck");
    CHECK(std::fabs(outS[0] - 1.0f) < 1e-6f, "restS == bs must produce 0.0 scale change");
    applyMorph(restT, restT, restS, restS, 0.40f, 0.05f, 0.10f, outT, outS);
    CHECK(std::fabs(outT[1] - restT[1]) < 1e-6f && std::fabs(outS[1] - 1.0f) < 1e-6f,
          "restT == bt must produce 0.0 mm garment expansion");

    // 2) Extreme 250% fat (huge delta from rest): verify strict clamps
    const float fatT[3] = {0.02f, 0.45f, 0.05f};
    const float fatS[3] = {1.0f, 2.20f, 1.0f};
    // Body tuck: |offT| <= 0.10m, |offS| <= 0.10
    applyMorph(fatT, restT, fatS, restS, -0.60f, 0.10f, 0.10f, outT, outS);
    CHECK(outT[1] < fatT[1], "tuck pulls inward");
    CHECK(std::fabs((outT[1] - fatT[1]) - (-0.10f)) < 1e-5f, "tuck clamped at 0.10m");
    CHECK(std::fabs((outS[1] - fatS[1]) - (-0.10f)) < 1e-5f, "body scale tuck clamped at 0.10");

    // Arm tuck: |offS| <= 0.35
    applyMorph(fatT, restT, fatS, restS, -0.60f, 0.10f, 0.35f, outT, outS);
    CHECK(std::fabs((outS[1] - fatS[1]) - (-0.35f)) < 1e-5f, "arm scale tuck clamped at 0.35");

    // Garment expansion: |offT| <= 0.05m
    applyMorph(fatT, restT, fatS, restS, 0.40f, 0.05f, 0.10f, outT, outS);
    CHECK(outT[1] > fatT[1], "expansion pushes outward");
    CHECK(std::fabs((outT[1] - fatT[1]) - 0.05f) < 1e-5f, "expansion clamped at 0.05m");
    CHECK(std::fabs((outS[1] - fatS[1]) - 0.10f) < 1e-5f, "garment scale expansion clamped at 0.10");
}

static void testUnifiedSkinIdempotency() {
    auto guard = [](const float* d, const float* off, const float* last, float* base, bool& seen) {
        if (!seen) { base[0] = d[0]; base[1] = d[1]; base[2] = d[2]; return; }
        if (d[0] == last[0] && d[1] == last[1] && d[2] == last[2]) return;
        const float t2 = off[0] * off[0] + off[1] * off[1] + off[2] * off[2];
        bool blended = false;
        if (t2 > 1e-8f) {
            const float dx = d[0] - base[0], dy = d[1] - base[1], dz = d[2] - base[2];
            const float tp = (dx * off[0] + dy * off[1] + dz * off[2]) / t2;
            if (tp > 0.02f && tp < 0.98f) {
                const float px = dx - tp * off[0], py = dy - tp * off[1], pz = dz - tp * off[2];
                if ((px * px + py * py + pz * pz) < 0.008f * 0.008f) blended = true;
            }
        }
        if (!blended) { base[0] = d[0]; base[1] = d[1]; base[2] = d[2]; }
    };

    const float origT[3] = {0.0f, 0.22f, 0.05f};
    const float restT[3] = {0.0f, 0.10f, 0.05f};
    const float sculpt[3] = {0.01f, -0.005f, 0.0f};
    const float tuckFactor = -0.25f;
    const float swing[3] = {0.003f, 0.012f, -0.004f};
    const float expectedOffT[3] = {
        sculpt[0] + (origT[0] - restT[0]) * tuckFactor,
        sculpt[1] + (origT[1] - restT[1]) * tuckFactor,
        sculpt[2] + (origT[2] - restT[2]) * tuckFactor,
    };

    float buf[3] = {origT[0], origT[1], origT[2]};
    float bt[3] = {}, lt[3] = {};
    bool seen = false;
    for (int f = 0; f < 50; ++f) {
        // Stage 0: restore if still bit-matching last write
        if (seen && buf[0] == lt[0] && buf[1] == lt[1] && buf[2] == lt[2]) {
            buf[0] = bt[0]; buf[1] = bt[1]; buf[2] = bt[2];
        } else if (seen && (f % 3) == 1) {
            // Simulate 50% pose-blend between origT and lt
            buf[0] = 0.5f * (origT[0] + lt[0]);
            buf[1] = 0.5f * (origT[1] + lt[1]);
            buf[2] = 0.5f * (origT[2] + lt[2]);
        }
        // Stage 4a: guard + sculpt + morph-vector tuck
        const float estOff[3] = {lt[0] - bt[0], lt[1] - bt[1], lt[2] - bt[2]};
        guard(buf, estOff, lt, bt, seen);
        const float postT[3] = {
            bt[0] + sculpt[0] + (bt[0] - restT[0]) * tuckFactor,
            bt[1] + sculpt[1] + (bt[1] - restT[1]) * tuckFactor,
            bt[2] + sculpt[2] + (bt[2] - restT[2]) * tuckFactor,
        };
        // Stage 5: single write finalT = postT + swing
        const float finalT[3] = {postT[0] + swing[0], postT[1] + swing[1], postT[2] + swing[2]};
        buf[0] = finalT[0]; buf[1] = finalT[1]; buf[2] = finalT[2];
        lt[0] = finalT[0]; lt[1] = finalT[1]; lt[2] = finalT[2];
        seen = true;

        CHECK(std::fabs(buf[0] - (origT[0] + expectedOffT[0] + swing[0])) < 1e-5f, "unified skin X drift < 1e-5");
        CHECK(std::fabs(buf[1] - (origT[1] + expectedOffT[1] + swing[1])) < 1e-5f, "unified skin Y drift < 1e-5");
        CHECK(std::fabs(buf[2] - (origT[2] + expectedOffT[2] + swing[2])) < 1e-5f, "unified skin Z drift < 1e-5");
    }
}

void testPerDrawableIsolation() {
    using namespace bs_garments;
    GarmentDB db;
    // Jacket A explicitly sets size=0, belly=0, hips=0; Shirt B has no override
    db.setUserOverride("jacket_a", [] {
        GarmentTuning t;
        t.mask = OV_SIZE | OV_BELLY | OV_HIPS;
        t.size = 0.f;
        t.belly = 0.f;
        t.hips = 0.f;
        return t;
    }());
    ZoneFatLevels fat;
    fat.belly = 1.6f; fat.chest = 1.5f; fat.butt = 1.8f; fat.arms = 1.4f; fat.vol = 0.5f;

    const BoneGarmentTuning tJacket = computeGarmentBoneTuning("jacket_a", SLOT_OUTER | SLOT_UPPER, fat, db, true);
    const BoneGarmentTuning tShirt  = computeGarmentBoneTuning("shirt_b",  SLOT_UPPER, fat, db, true);
    const BoneGarmentTuning tBra    = computeGarmentBoneTuning("bra_c",    SLOT_BRA, fat, db, true);
    const BoneGarmentTuning tSkirt  = computeGarmentBoneTuning("skirt_minidress", SLOT_DRESS | SLOT_LOWER, fat, db, true);

    CHECK(tJacket.sizeFrac == 0.f,  "explicit override size=0 isolated on jacket_a");
    CHECK(tJacket.bellyFrac == 0.f, "explicit override belly=0 isolated on jacket_a");
    CHECK(tJacket.hipFrac == 0.f,   "explicit override hips=0 isolated on jacket_a");
    CHECK(tShirt.sizeFrac > 0.05f,  "shirt_b still receives auto size ramp");
    CHECK(tShirt.bellyFrac > 0.05f, "shirt_b still receives auto belly ramp");
    CHECK(tBra.sizeFrac > 0.f && tBra.sizeFrac < tShirt.sizeFrac, "bra_c scaled below shirt_b (0.35x)");
    CHECK(tBra.bellyFrac == 0.f,    "bra-only gets 0 belly ramp");
    CHECK(tSkirt.hipFrac > 0.15f,   "tight dress/skirt receives auto hip puff tame");
    CHECK(computeGarmentBoneTuning("jacket_a", SLOT_OUTER | SLOT_UPPER, fat, db, false).sizeFrac == 0.f,
          "explicit 0 respected with autoFit=false");
}

void testSecondaryClothPhysics() {
    using namespace bs_physics;
    int sp = -1; float w = 0.f;
    CHECK(clothDragOf("gm_l01_l_knee_01", sp, w) && sp == SP_CLOTH_LOWER && std::fabs(w - 0.85f) < 1e-4f,
          "knee hem maps to SP_CLOTH_LOWER 0.85");
    CHECK(clothDragOf("gm_srfl_hem_00", sp, w) && sp == SP_CLOTH_LOWER && std::fabs(w - 0.85f) < 1e-4f,
          "srfl hem maps to SP_CLOTH_LOWER 0.85");
    CHECK(clothDragOf("gm_u02_pelvis_00", sp, w) && sp == SP_CLOTH_LOWER && std::fabs(w - 0.60f) < 1e-4f,
          "u02 pelvis tail maps to SP_CLOTH_LOWER 0.60");
    CHECK(clothDragOf("gm_u02_spine2_01", sp, w) && sp == SP_CLOTH_UPPER && std::fabs(w - 0.55f) < 1e-4f,
          "u02 spine2 maps to SP_CLOTH_UPPER 0.55");
    CHECK(!clothDragOf("gm_u02_neck_00", sp, w), "neck rejected from cloth drag");
    CHECK(!clothDragOf("gm_u01_l_clavicle", sp, w), "clavicle rejected from cloth drag");
    CHECK(!clothDragOf("gm_u01_trap_01", sp, w), "trap rejected from cloth drag");
    CHECK(!clothDragOf("gm_u02_l_armpit", sp, w), "armpit rejected from cloth drag");

    CHECK(groupOfSpring(SP_CLOTH_UPPER) == SG_CLOTH && groupOfSpring(SP_CLOTH_LOWER) == SG_CLOTH,
          "cloth springs map to SG_CLOTH");
    CHECK(std::fabs(maxDispOf(SG_CLOTH) - 0.055f) < 1e-5f, "SG_CLOTH maxDisp is 0.055m");

    // Verify no gravity sag at rest, and strong yaw whip response under turn
    PhysicsParams p;
    p.clothSway = 1.0f;
    p.worldImpulse = 1.0f;
    p.bodySoft = 0.5f;
    p.bodySettle = 0.5f;
    SpringState sLo, sHi;
    PedMotion rest{}; rest.valid = true;
    float pt[3] = {0.f, 0.f, 0.f};
    stepSpring(sLo, SP_CLOTH_LOWER, pt, 1.f / 60.f, true, p, rest, 1.0f);
    for (int f = 0; f < 30; ++f) stepSpring(sLo, SP_CLOTH_LOWER, pt, 1.f / 60.f, false, p, rest, 1.0f);
    CHECK(std::fabs(sLo.out[2]) < 1e-5f, "SG_CLOTH has zero static gravity sag");

    PedMotion turn{}; turn.valid = true; turn.yawRate = 8.0f;
    stepSpring(sHi, SP_CLOTH_UPPER, pt, 1.f / 60.f, true, p, turn, 1.0f);
    for (int f = 0; f < 10; ++f) {
        stepSpring(sLo, SP_CLOTH_LOWER, pt, 1.f / 60.f, false, p, turn, 1.0f);
        stepSpring(sHi, SP_CLOTH_UPPER, pt, 1.f / 60.f, false, p, turn, 1.0f);
    }
    CHECK(std::fabs(sLo.out[0]) > std::fabs(sHi.out[0]) && std::fabs(sLo.out[0]) > 0.005f,
          "lower cloth hem whips harder than upper cloth on yaw turn");
    CHECK(std::fabs(sLo.out[0]) <= 0.055f + 1e-5f, "cloth sway strictly bounded by tanhf ceiling 0.055m");
}

void testFatTierMapping() {
    using namespace bs_garments;
    CHECK(fatTierFromAvgPct(0.f) == 0 && std::string(kFatTierLabels[0]) == "Low", "tier 0 Low");
    CHECK(fatTierFromAvgPct(4.9f) == 0, "tier 0 boundary");
    CHECK(fatTierFromAvgPct(5.f) == 1 && std::string(kFatTierLabels[1]) == "Medium 1", "tier 1 Medium 1");
    CHECK(fatTierFromAvgPct(40.f) == 2, "tier 2 Medium 2");
    CHECK(fatTierFromAvgPct(60.f) == 3, "tier 3 Medium 3");
    CHECK(fatTierFromAvgPct(80.f) == 4 && std::string(kFatTierLabels[4]) == "Chubby 1", "tier 4 Chubby 1");
    CHECK(fatTierFromAvgPct(100.f) == 5, "tier 5 Chubby 2");
    CHECK(fatTierFromAvgPct(120.f) == 6, "tier 6 Chubby 3");
    CHECK(fatTierFromAvgPct(140.f) == 7, "tier 7 Chubby 4");
    CHECK(fatTierFromAvgPct(160.f) == 8 && std::string(kFatTierLabels[8]) == "High 1", "tier 8 High 1");
    CHECK(fatTierFromAvgPct(180.f) == 9, "tier 9 High 2");
    CHECK(fatTierFromAvgPct(200.f) == 10, "tier 10 High 3");
    CHECK(fatTierFromAvgPct(215.f) == 11, "tier 11 High 4");
    CHECK(fatTierFromAvgPct(235.f) == 12, "tier 12 High 5");
    CHECK(fatTierFromAvgPct(240.f) == 13 && std::string(kFatTierLabels[13]) == "Max", "tier 13 Max");
    CHECK(fatTierFromAvgPct(300.f) == 13, "tier 13 clamped at Max");
}

void testClosedLoopAntiClip() {
    using namespace bs_garments;
    // skinRefOfGarmentBone mapping & rejections
    CHECK(skinRefOfGarmentBone("gm_bra_l_01") == SR_BREAST_L, "bra L maps to SR_BREAST_L");
    CHECK(skinRefOfGarmentBone("gm_u01_r_bust_cf") == SR_BREAST_R, "bust R maps to SR_BREAST_R");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine0_cf") == SR_BELLY_LO, "spine0_cf maps to SR_BELLY_LO");
    CHECK(skinRefOfGarmentBone("gm_u02_c_spine2_l") == SR_BELLY_HI, "spine2_l maps to SR_BELLY_HI");
    CHECK(skinRefOfGarmentBone("gm_l01_c_pelvis_lb") == SR_BUTT_L, "pelvis_lb maps to SR_BUTT_L");
    CHECK(skinRefOfGarmentBone("gm_l01_r_thighbutt_01") == SR_BUTT_R, "thighbutt R maps to SR_BUTT_R");
    CHECK(skinRefOfGarmentBone("gm_l01_c_pelvis_cb") == SR_BACK_LO, "pelvis_cb maps to SR_BACK_LO");
    CHECK(skinRefOfGarmentBone("gm_u02_c_spine3_cb") == SR_BACK_HI, "spine3_cb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_l01_l_thigh01_o") == SR_THIGH_L, "thigh L maps to SR_THIGH_L");
    CHECK(skinRefOfGarmentBone("gm_l01_r_thigh02_o") == SR_THIGH_R, "thigh R maps to SR_THIGH_R");
    CHECK(skinRefOfGarmentBone("gm_u01_l_upperarm_o") == SR_ARM_L, "upperarm L maps to SR_ARM_L");
    CHECK(skinRefOfGarmentBone("gm_u02_r_shoulder_o") == SR_DELT_R, "shoulder R maps to SR_DELT_R");
    CHECK(skinRefOfGarmentBone("gm_u01_c_neck1_cf") == -1, "neck rejected from closed-loop ref");
    CHECK(skinRefOfGarmentBone("gm_u01_l_trap") == -1, "trap rejected from closed-loop ref");
    CHECK(skinRefOfGarmentBone("gm_u02_r_clavicle_t") == -1, "clavicle rejected from closed-loop ref");
    CHECK(skinRefOfGarmentBone("gm_u01_l_armpit") == -1, "armpit rejected from closed-loop ref");
    // Expanded back, hip-side, and knee closed-loop mappings
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine0_lb") == SR_BACK_LO, "spine0_lb maps to SR_BACK_LO");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine1_lb") == SR_BACK_HI, "spine1_lb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine2_rb") == SR_BACK_HI, "spine2_rb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine4_lb") == SR_BACK_HI, "spine4_lb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine5_cb") == SR_BACK_HI, "spine5_cb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_u01_c_spine6_rb") == SR_BACK_HI, "spine6_rb maps to SR_BACK_HI");
    CHECK(skinRefOfGarmentBone("gm_u01_c_pelvis_l") == SR_BUTT_L, "pelvis_l maps to SR_BUTT_L");
    CHECK(skinRefOfGarmentBone("gm_u01_c_pelvis_r") == SR_BUTT_R, "pelvis_r maps to SR_BUTT_R");
    CHECK(skinRefOfGarmentBone("gm_l01_l_knee_cf") == SR_THIGH_L, "l_knee_cf maps to SR_THIGH_L");

    // Monotonic smooth progression of tuck and sizeUpperPct across 5%..250% fat
    {
        GarmentDB dbMono;
        WornGarment shMono;
        shMono.name = "shirtcasual_mr1_001";
        shMono.slots = SLOT_UPPER;
        shMono.cls = classifyGarmentName(shMono.name, shMono.slots);
        auto evalAt = [&](float pct) {
            ZoneFatLevels z{pct, pct, pct, pct, 0.f};
            return computeEffectiveFit({shMono}, false, false, false, false, false, false, false, false, z, dbMono, true);
        };
        const EffectiveFit e5   = evalAt(0.05f);
        const EffectiveFit e50  = evalAt(0.50f);
        const EffectiveFit e100 = evalAt(1.00f);
        const EffectiveFit e150 = evalAt(1.50f);
        const EffectiveFit e200 = evalAt(2.00f);
        const EffectiveFit e250 = evalAt(2.50f);
        CHECK(e5.tuck[TZ_UNDER] == 0.f && e5.sizeUpperPct == 0.f, "5% slim gets zero tuck/size");
        CHECK(e5.tuck[TZ_UNDER] < e50.tuck[TZ_UNDER] && e50.tuck[TZ_UNDER] < e100.tuck[TZ_UNDER] &&
              e100.tuck[TZ_UNDER] < e150.tuck[TZ_UNDER] && e150.tuck[TZ_UNDER] < e200.tuck[TZ_UNDER] &&
              e200.tuck[TZ_UNDER] < e250.tuck[TZ_UNDER], "tuck monotonically rises 5%->250%");
        CHECK(e5.sizeUpperPct < e50.sizeUpperPct && e50.sizeUpperPct < e100.sizeUpperPct &&
              e100.sizeUpperPct < e150.sizeUpperPct && e150.sizeUpperPct < e200.sizeUpperPct &&
              e200.sizeUpperPct < e250.sizeUpperPct, "sizeUpperPct monotonically rises 5%->250%");
    }

    // computeClosedLoopDeficitPush behavior
    CHECK(computeClosedLoopDeficitPush(0.0f, 0.0f) == 0.f, "0% fat -> 0 closed-loop push");
    CHECK(computeClosedLoopDeficitPush(0.010f, 0.0f) == 0.f, "below 12mm skin exp -> 0 push");
    CHECK(computeClosedLoopDeficitPush(0.050f, 0.050f) == 0.f, "garment already expanded -> 0 bloat");
    CHECK(computeClosedLoopDeficitPush(0.050f, 0.045f) == 0.f, "garment at 90% target -> 0 push");
    const float pMid = computeClosedLoopDeficitPush(0.050f, 0.010f);
    CHECK(pMid > 0.025f && pMid < 0.035f, "lagging garment gets proportional push");
    const float pCap = computeClosedLoopDeficitPush(0.140f, 0.0f);
    CHECK(std::fabs(pCap - 0.050f) < 1e-5f, "closed-loop push strictly capped at 0.050m");

    // explicitSizeZero flag
    GarmentDB db;
    GarmentTuning tZero;
    tZero.mask = OV_SIZE; tZero.size = 0.f;
    db.setUserOverride("tight_zero", tZero);
    ZoneFatLevels fat; fat.belly = 1.8f; fat.chest = 1.5f; fat.butt = 1.9f; fat.arms = 1.6f; fat.vol = 0.f;
    CHECK(computeGarmentBoneTuning("tight_zero", SLOT_UPPER, fat, db, true).explicitSizeZero,
          "explicit size=0 sets explicitSizeZero=true");
    CHECK(!computeGarmentBoneTuning("normal_shirt", SLOT_UPPER, fat, db, true).explicitSizeZero,
          "normal garment sets explicitSizeZero=false");

    // Automatic loveTrim on pants/jeans at high belly fat (>0.70f), and 0 when naked
    WornGarment jeans;
    jeans.name = "pantsjeans_fr1_001";
    jeans.slots = SLOT_LOWER;
    jeans.cls = classifyGarmentName(jeans.name, jeans.slots);
    const EffectiveFit efJeans = computeEffectiveFit({jeans}, false, false, false, false, false, false, false, false, fat, db, true);
    CHECK(efJeans.loveTrimPct > 10.f && efJeans.loveTrimPct <= 24.f, "auto loveTrim kicks in on jeans at high belly fat");
    const EffectiveFit efNaked = computeEffectiveFit({}, false, false, false, false, false, false, false, false, fat, db, true);
    CHECK(efNaked.loveTrimPct == 0.f && efNaked.tuck[TZ_UNDER] == 0.f && efNaked.tuck[TZ_BUTT] == 0.f,
          "naked ped gets zero loveTrim and zero skin tuck");

    // Expanded kTuckBones coverage (chest, back, hips, quads, deltoid)
    auto hasTuckBone = [](const char* name) {
        for (int i = 0; i < kTuckBoneCount; ++i)
            if (std::strcmp(kTuckBones[i].name, name) == 0) return true;
        return false;
    };
    CHECK(kTuckBoneCount == 62, "expanded kTuckBones has 62 bones");
    CHECK(hasTuckBone("sec_l_full_breast") && hasTuckBone("bm_l_pectoralis"), "chest tuck includes full breast & pec");
    CHECK(hasTuckBone("bm_rearspine2") && hasTuckBone("bm_l_rearspine0"), "torso tuck includes rearspine");
    CHECK(hasTuckBone("mh_l_hipside") && hasTuckBone("bm_l_quadriceps") && hasTuckBone("bm_l_hamstrings"),
          "lower tuck includes hipside/quads/hamstrings");
    CHECK(hasTuckBone("bm_l_deltoid") && hasTuckBone("bm_r_deltoid"), "arm tuck includes deltoid");

    // Armor MetaPed categories
    CHECK(slotMaskFromMetaPedCat(0xF8BB65BEu) == (SLOT_OUTER | SLOT_UPPER), "armortorso maps to OUTER|UPPER");
    CHECK(slotMaskFromMetaPedCat(0x23858DCEu) == (SLOT_OUTER | SLOT_UPPER), "armorarm maps to OUTER|UPPER");
    CHECK(slotMaskFromMetaPedCat(0x8E88BCDEu) == SLOT_LOWER, "armorleg maps to LOWER");

    // Scale-invariant closed-loop deficit push
    CHECK(computeClosedLoopDeficitPushRel(0.10f, 0.0f, 0.15f, 1.65f) == 0.f, "rel push 0 below 0.12 skinRel");
    CHECK(computeClosedLoopDeficitPushRel(0.80f, 0.74f, 0.15f, 1.65f) == 0.f, "rel push 0 when gmRel >= 0.92*skinRel at scale 1.65");
    const float rpMid = computeClosedLoopDeficitPushRel(0.60f, 0.20f, 0.10f, 1.0f);
    CHECK(rpMid > 0.020f && rpMid < 0.040f, "rel push proportional when garment lags skin");
    const float rpCap = computeClosedLoopDeficitPushRel(1.20f, 0.30f, 0.20f, 1.65f);
    CHECK(std::fabs(rpCap - 0.075f) < 1e-5f, "rel push strictly capped at 0.075m");

    // Progressive 250% fat tuck (>40% under covered top+pants) and 0% when naked
    ZoneFatLevels fat250; fat250.belly = 2.5f; fat250.chest = 2.5f; fat250.butt = 2.5f; fat250.arms = 2.5f; fat250.vol = 0.f;
    WornGarment shirt;
    shirt.name = "shirtcasual_mr1_001";
    shirt.slots = SLOT_UPPER;
    shirt.cls = classifyGarmentName(shirt.name, shirt.slots);
    const EffectiveFit ef250 = computeEffectiveFit({shirt, jeans}, false, false, false, false, false, false, false, false, fat250, db, true);
    CHECK(ef250.tuck[TZ_UNDER] > 0.40f && ef250.tuck[TZ_CHEST] > 0.40f && ef250.tuck[TZ_BUTT] > 0.40f && ef250.tuck[TZ_ARMS] > 0.40f,
          "250% fat covered tuck exceeds 40% across all covered zones");
    const EffectiveFit efNaked250 = computeEffectiveFit({}, false, false, false, false, false, false, false, false, fat250, db, true);
    CHECK(efNaked250.tuck[TZ_UNDER] == 0.f && efNaked250.tuck[TZ_CHEST] == 0.f && efNaked250.tuck[TZ_BUTT] == 0.f && efNaked250.tuck[TZ_ARMS] == 0.f,
          "250% fat naked tuck stays strictly 0%");
}

static void testFinalPushFeatures() {
    using namespace bs_garments;
    // 1) Real GTA VI drawable classification from ViceHook.log
    const auto ciComp = classifyGarmentName("tshirtpolo_mr1_008_compression_oc_un_short_full");
    CHECK(ciComp.fitCut == FIT_COMPRESSION && (ciComp.slots & SLOT_UPPER) && ciComp.covArms,
          "compression polo classified as FIT_COMPRESSION|SLOT_UPPER with covArms");
    const auto ciCull = classifyGarmentName("tshirtcrewneck_mr1_000_slim_cc_un_long_cull_00");
    CHECK(ciCull.fitCut == FIT_SLIM && ciCull.isCulledInner && (ciCull.slots & SLOT_UPPER),
          "culled slim crewneck classified as FIT_SLIM + isCulledInner");
    const auto ciOpenJkt = classifyGarmentName("jacketbomber_mr1_002_regular_o_hl_long_full");
    CHECK(ciOpenJkt.fitCut == FIT_REGULAR && (ciOpenJkt.slots & SLOT_OUTER) && ciOpenJkt.isOpenFront,
          "open bomber jacket classified as FIT_REGULAR|SLOT_OUTER + isOpenFront");
    const auto ciLooseTop = classifyGarmentName("shirtcasual_mr1_038_loose_c_oc_un_short_full");
    CHECK(ciLooseTop.fitCut == FIT_LOOSE && (ciLooseTop.slots & SLOT_UPPER),
          "loose casual shirt classified as FIT_LOOSE|SLOT_UPPER");
    const auto ciSlimJeans = classifyGarmentName("pantsjeans_mr1_014_slim_mw_long_full");
    CHECK(ciSlimJeans.fitCut == FIT_SLIM && (ciSlimJeans.slots & SLOT_LOWER) && ciSlimJeans.isTightBottom,
          "slim jeans classified as FIT_SLIM|SLOT_LOWER + isTightBottom");
    const auto ciLooseJeans = classifyGarmentName("pantsjeans_mr1_006_loose_mw_long_full");
    CHECK(ciLooseJeans.fitCut == FIT_LOOSE && (ciLooseJeans.slots & SLOT_LOWER) && !ciLooseJeans.isTightBottom,
          "loose jeans classified as FIT_LOOSE|SLOT_LOWER + !isTightBottom");
    const auto ciChain = classifyGarmentName("necklacechain_mr1_002_large_ws04_full");
    const auto ciPend  = classifyGarmentName("u_m_m_tower_able_necklacependant_mo1_000_large_ws04_full");
    CHECK((ciChain.slots & SLOT_ACCESSORY) && ciChain.isAccessory &&
          !ciChain.covBelly && !ciChain.covChest && !ciChain.covButt && !ciChain.covArms,
          "necklacechain classified as pure accessory with zero skin coverage");
    CHECK((ciPend.slots & SLOT_ACCESSORY) && ciPend.isAccessory &&
          !ciPend.covBelly && !ciPend.covChest && !ciPend.covButt && !ciPend.covArms,
          "necklacependant classified as pure accessory with zero skin coverage");

    // 2) Accessory-on-naked invariant: wearing ONLY a necklace at 250% fat yields 0% tuck & 0 loveTrim
    GarmentDB db;
    ZoneFatLevels fat250{2.5f, 2.5f, 2.5f, 2.5f, 0.f};
    WornGarment wgChain; wgChain.name = "necklacechain_mr1_002_large_ws04_full"; wgChain.cls = ciChain;
    const EffectiveFit efAccNaked = computeEffectiveFit({wgChain}, false, false, false, false, false, false, false, false, fat250, db, true);
    CHECK(efAccNaked.hasAccessory && efAccNaked.tuck[TZ_UNDER] == 0.f && efAccNaked.tuck[TZ_CHEST] == 0.f &&
          efAccNaked.tuck[TZ_BUTT] == 0.f && efAccNaked.tuck[TZ_ARMS] == 0.f && efAccNaked.loveTrimPct == 0.f,
          "necklace alone on naked ped yields 0% tuck and 0 loveTrim");

    // 3) Inner-layer compression (GarmentSupport) when worn under an outer jacket
    const auto tCullAlone = computeGarmentBoneTuning("tshirtcrewneck_mr1_000_slim_cc_un_long_cull_00", SLOT_UPPER, fat250, db, true, false);
    const auto tCullUnder = computeGarmentBoneTuning("tshirtcrewneck_mr1_000_slim_cc_un_long_cull_00", SLOT_UPPER, fat250, db, true, true);
    const auto tOpenJkt   = computeGarmentBoneTuning("jacketbomber_mr1_002_regular_o_hl_long_full", SLOT_OUTER | SLOT_UPPER, fat250, db, true, true);
    CHECK(tCullUnder.sizeFrac < tCullAlone.sizeFrac && tCullUnder.fitClearanceM < tCullAlone.fitClearanceM,
          "culled inner shirt compresses snugly when hasOuterContext=true");
    CHECK(tCullUnder.sizeFrac < tOpenJkt.sizeFrac,
          "compressed inner shirt sizeFrac stays strictly below outer jacket sizeFrac");

    // 4) Fit-cut ordering at 200% fat: compression > slim > regular > loose
    ZoneFatLevels fat200{2.0f, 2.0f, 2.0f, 2.0f, 0.f};
    const auto tComp = computeGarmentBoneTuning("tshirtpolo_mr1_008_compression_oc_un_short_full", SLOT_UPPER, fat200, db, true);
    const auto tSlim = computeGarmentBoneTuning("tshirtcrewneck_mr1_000_slim_cc_un_mid_full", SLOT_UPPER, fat200, db, true);
    const auto tReg  = computeGarmentBoneTuning("tshirtcrewneck_mr1_012_regular_cc_un_short_full", SLOT_UPPER, fat200, db, true);
    const auto tLos  = computeGarmentBoneTuning("shirtcasual_mr1_038_loose_c_oc_un_short_full", SLOT_UPPER, fat200, db, true);
    CHECK(tComp.sizeFrac > tSlim.sizeFrac && tSlim.sizeFrac > tReg.sizeFrac && tReg.sizeFrac > tLos.sizeFrac,
          "fit-cut ordering compression > slim > regular > loose");

    // 5) Scale-aware skinRel catches pure local-scale bone expansion (translation unchanged)
    const float restT[3] = {0.0f, 0.10f, 0.0f}, curT[3] = {0.0f, 0.10f, 0.0f};
    const float restS[3] = {1.0f, 1.0f, 1.0f}, curS[3] = {1.0f, 1.8f, 1.8f};
    const float sRel = computeSkinRelWithScale(curT, restT, curS, restS);
    CHECK(sRel > 0.65f, "computeSkinRelWithScale detects pure scale expansion > 0.65");
    const float sPush = computeClosedLoopDeficitPushRel(sRel, 0.10f, 0.12f, 1.2f, 0.96f);
    CHECK(sPush > 0.02f, "pure scale skin expansion triggers closed-loop deficit push > 0.02m");

    // 6) Mass-scaled heavy-tissue physics & tight-bottom damping
    {
        auto peakFor = [](float massNorm, bool tightBottom, int spId) {
            bs_physics::PhysicsRuntime rt;
            bs_physics::PhysicsParams p;
            p.breastAmt = 1.5f; p.buttAmt = 1.5f; p.bellyAmt = 1.5f; p.thighAmt = 1.5f;
            p.bodySoft = 0.5f; p.bodySettle = 0.5f; p.bellySoft = 0.5f; p.bellySettle = 0.5f;
            p.worldImpulse = 1.0f; p.fatMassNorm = massNorm; p.hasTightBottom = tightBottom;
            double t = 1.0; float pt[3] = {0.f, 0.1f, 0.4f};
            int zeroCross = 0; float prevY = 0.f; float peak = 0.f;
            for (int f = 0; f < 300; ++f) {
                t += 1.0 / 60.0; float dt = 0.f; bool fresh = false;
                if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;
                bs_physics::PedMotion m; m.valid = true;
                if (f < 10) m.aLocal[1] = 12.f;
                bs_physics::stepSpring(rt.sp[spId], spId, pt, dt, fresh, p, m, 0.0f);
                const float y = rt.sp[spId].out[1];
                if (f > 15 && ((prevY < 0.f && y >= 0.f) || (prevY > 0.f && y <= 0.f))) ++zeroCross;
                prevY = y;
                const float* o = rt.sp[spId].out;
                peak = std::max(peak, std::sqrt(o[0]*o[0] + o[1]*o[1] + o[2]*o[2]));
            }
            return std::pair<float, int>(peak, zeroCross);
        };
        const auto leanBelly  = peakFor(0.0f, false, bs_physics::SP_BELLY_LO);
        const auto heavyBelly = peakFor(2.5f, false, bs_physics::SP_BELLY_LO);
        CHECK(heavyBelly.first > 0.002f && heavyBelly.first <= bs_physics::maxDispOf(bs_physics::SG_BELLY) + 1e-4f,
              "heavy belly spring stays finite and within tanhf ceiling");
        CHECK(heavyBelly.second <= leanBelly.second,
              "mass-scaled heavy belly oscillates at equal or lower frequency than lean");
        const auto looseButt = peakFor(1.0f, false, bs_physics::SP_BUTT_L);
        const auto tightButt = peakFor(1.0f, true,  bs_physics::SP_BUTT_L);
        std::printf("INFO: butt impulse peak loose=%.4fm tight=%.4fm ratio=%.3f\n",
                    looseButt.first, tightButt.first, tightButt.first / std::max(1e-6f, looseButt.first));
        // Measure unsaturated tight-bottom damping (just like jogNoBra/jogBra)
        auto jogButt = [](bool tightBottom) {
            bs_physics::PhysicsRuntime rt;
            bs_physics::PhysicsParams p;
            p.buttAmt = 1.0f; p.bodySoft = 0.5f; p.bodySettle = 0.5f;
            p.worldImpulse = 1.0f; p.fatMassNorm = 1.0f; p.hasTightBottom = tightBottom;
            double t = 1.0; float pt[3] = {0.f, 0.1f, 0.4f}; float peak = 0.f;
            for (int f = 0; f < 300; ++f) {
                t += 1.0 / 60.0; float dt = 0.f; bool fresh = false;
                if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;
                bs_physics::PedMotion m; m.valid = true;
                m.aLocal[1] = 3.5f * std::sin(float(f) * 0.25f);
                bs_physics::stepSpring(rt.sp[bs_physics::SP_BUTT_L], bs_physics::SP_BUTT_L, pt, dt, fresh, p, m, 0.0f);
                const float* o = rt.sp[bs_physics::SP_BUTT_L].out;
                peak = std::max(peak, std::sqrt(o[0]*o[0] + o[1]*o[1] + o[2]*o[2]));
            }
            return peak;
        };
        const float jbLoose = jogButt(false), jbTight = jogButt(true);
        std::printf("INFO: jog butt swing loose=%.4fm tight=%.4fm ratio=%.3f\n",
                    jbLoose, jbTight, jbTight / std::max(1e-6f, jbLoose));
        CHECK(jbTight < jbLoose * 0.85f,
              "tight bottom damps butt bounce compared to loose/naked");
        CHECK(bs_physics::amountOf([]{ bs_physics::PhysicsParams p; p.buttAmt = 1.f; p.thighAmt = 1.f; p.hasTightBottom = true; return p; }(), bs_physics::SG_BUTT) < 0.81f,
              "amountOf tight bottom butt multiplier is ~0.80");
    }

    // 7) Outward-only cloth sway projection
    {
        float inSway[3] = {0.01f, -0.02f, -0.03f}, outSway[3] = {};
        bs_physics::projectOutwardClothSway(inSway, 0.f, 0.2f, outSway);
        CHECK(std::fabs(outSway[2]) < 1e-5f && std::fabs(outSway[0] - 0.01f) < 1e-5f && std::fabs(outSway[1] + 0.02f) < 1e-5f,
              "projectOutwardClothSway zeroes inward radial component while keeping tangential/axial");
        float posSway[3] = {0.01f, 0.02f, 0.03f};
        bs_physics::projectOutwardClothSway(posSway, 0.f, 0.2f, outSway);
        CHECK(std::fabs(outSway[2] - 0.03f) < 1e-5f,
              "projectOutwardClothSway preserves outward radial sway");
    }

    // 8) 26-bone arm collision including chest/rib side collider
    {
        CHECK(bs_arms::kColliderCount == 26, "arm collision table expanded to 26 bones per side");
        bs_arms::ArmSmoothState st;
        bs_arms::ArmInput in;
        in.shoulder[0] = 0.18f; in.shoulder[1] = 0.0f; in.shoulder[2] = 1.40f;
        in.elbow[0]    = 0.19f; in.elbow[1]    = 0.0f; in.elbow[2]    = 1.10f;
        in.hand[0]     = 0.20f; in.hand[1]     = 0.0f; in.hand[2]     = 0.82f;
        in.latOut[0]   = 1.0f;  in.latOut[1]   = 0.0f;
        in.armRadius   = 0.075f; in.gapMeters = 0.01f; in.enabled = true;
        bs_arms::ColliderSample chestCol{{0.10f, 0.0f, 1.30f}, 0.16f, 0.13f, 4, true};
        float ang = 0.f;
        for (int i = 0; i < 60; ++i) ang = bs_arms::solveArmOutRad(in, &chestCol, 1, st, 1.f / 60.f, false);
        CHECK(ang > 0.10f && ang <= 0.86f, "upper-chest/rib collider pushes arm outward cleanly");
    }
}

static void testCrouchAndSeatedPostures() {
    // 1) Standing pose -> flex < 0.05, seated == false
    const float stTL[3] = {-0.10f, 0.f, 0.90f}, stKL[3] = {-0.10f, 0.f, 0.48f}, stFL[3] = {-0.10f, 0.f, 0.06f};
    const float stTR[3] = { 0.10f, 0.f, 0.90f}, stKR[3] = { 0.10f, 0.f, 0.48f}, stFR[3] = { 0.10f, 0.f, 0.06f};
    const auto pmStand = bs_arms::computePostureMetrics(stTL, stKL, stFL, stTR, stKR, stFR, false, false);
    CHECK(pmStand.flex < 0.05f && !pmStand.seated, "standing pose has flex < 0.05 and seated=false");

    // 2) Running single-leg stride (left knee bent 65 deg, right leg straight) -> ZERO false trigger
    const float runKL[3] = {-0.10f, 0.20f, 0.54f}, runFL[3] = {-0.10f, -0.18f, 0.36f};
    const auto pmRun = bs_arms::computePostureMetrics(stTL, runKL, runFL, stTR, stKR, stFR, false, false);
    CHECK(pmRun.flex < 0.05f && !pmRun.seated, "single-leg running stride does NOT false-trigger crouch/sit");

    // 3) Deep crouch (both knees bent ~105 deg) -> flex > 0.80, seated == false
    const float crTL[3] = {-0.10f, 0.0f, 0.65f}, crKL[3] = {-0.10f, 0.32f, 0.38f}, crFL[3] = {-0.10f, 0.02f, 0.08f};
    const float crTR[3] = { 0.10f, 0.0f, 0.65f}, crKR[3] = { 0.10f, 0.32f, 0.38f}, crFR[3] = { 0.10f, 0.02f, 0.08f};
    const auto pmCrouch = bs_arms::computePostureMetrics(crTL, crKL, crFL, crTR, crKR, crFR, false, false);
    CHECK(pmCrouch.flex > 0.80f && !pmCrouch.seated, "deep crouch triggers flex > 0.80 and seated=false");

    // 4) Chair sitting (both thighs horizontal, both knees ~90 deg) -> flex > 0.85, seated == true
    const float siTL[3] = {-0.10f, 0.0f, 0.50f}, siKL[3] = {-0.10f, 0.42f, 0.48f}, siFL[3] = {-0.10f, 0.42f, 0.06f};
    const float siTR[3] = { 0.10f, 0.0f, 0.50f}, siKR[3] = { 0.10f, 0.42f, 0.48f}, siFR[3] = { 0.10f, 0.42f, 0.06f};
    const auto pmSit = bs_arms::computePostureMetrics(siTL, siKL, siFL, siTR, siKR, siFR, false, false);
    CHECK(pmSit.flex > 0.85f && pmSit.seated, "chair sitting triggers flex > 0.85 and seated=true");

    // 5) In-vehicle arm solver returns 0.0 (hands stay on wheel!)
    {
        bs_arms::ArmSmoothState st;
        bs_arms::ArmInput in;
        in.shoulder[0] = 0.18f; in.shoulder[1] = 0.f; in.shoulder[2] = 1.40f;
        in.elbow[0]    = 0.19f; in.elbow[1]    = 0.f; in.elbow[2]    = 1.10f;
        in.hand[0]     = 0.20f; in.hand[1]     = 0.f; in.hand[2]     = 0.82f;
        in.latOut[0] = 1.f; in.latOut[1] = 0.f;
        in.armRadius = 0.075f; in.gapMeters = 0.01f; in.enabled = true; in.inVehicle = true;
        bs_arms::ColliderSample col{{0.10f, 0.f, 1.25f}, 0.20f, 0.20f, 4, true};
        CHECK(bs_arms::solveArmOutRad(in, &col, 1, st, 1.f / 60.f, false) == 0.f,
              "in-vehicle arm solver returns 0.0 rad");
    }

    // 6) Chair sitting arm solver: rib/belly deflects upper arm, thigh does NOT yank hand off lap
    {
        bs_arms::ArmSmoothState stRib, stThigh;
        bs_arms::ArmInput in;
        in.shoulder[0] = 0.18f; in.shoulder[1] = 0.0f;  in.shoulder[2] = 1.20f;
        in.elbow[0]    = 0.19f; in.elbow[1]    = 0.02f; in.elbow[2]    = 0.90f; // downUpper ~ 0.99
        in.hand[0]     = 0.16f; in.hand[1]     = 0.30f; in.hand[2]     = 0.89f; // forearm horizontal on lap -> foreDown == 0!
        in.latOut[0] = 1.f; in.latOut[1] = 0.f;
        in.armRadius = 0.075f; in.gapMeters = 0.01f; in.enabled = true; in.postureFlex = 1.0f;

        bs_arms::ColliderSample ribCol{{0.10f, 0.0f, 1.10f}, 0.16f, 0.15f, 4, true};
        float angRib = 0.f;
        for (int i = 0; i < 60; ++i) angRib = bs_arms::solveArmOutRad(in, &ribCol, 1, stRib, 1.f / 60.f, false);
        CHECK(angRib > 0.10f, "seated rib/chest collider still deflects upper arm outward");

        bs_arms::ColliderSample thighCol{{0.14f, 0.28f, 0.88f}, 0.14f, 0.15f, 3, true};
        float angThigh = 0.f;
        for (int i = 0; i < 60; ++i) angThigh = bs_arms::solveArmOutRad(in, &thighCol, 1, stThigh, 1.f / 60.f, false);
        CHECK(angThigh < 0.05f, "seated thigh collider does NOT yank forearm/hand off lap");
    }

    // 7) Seated/vehicle physics damping & crouched belly -Z clamp
    {
        bs_physics::PhysicsParams pStand, pSit;
        pStand.buttAmt = 1.0f; pStand.thighAmt = 1.0f; pStand.clothSway = 1.0f;
        pSit = pStand; pSit.seated = true; pSit.postureFlex = 1.0f;
        CHECK(bs_physics::amountOf(pSit, bs_physics::SG_BUTT)  < bs_physics::amountOf(pStand, bs_physics::SG_BUTT) * 0.25f, "seated damps SG_BUTT <= 25%");
        CHECK(bs_physics::amountOf(pSit, bs_physics::SG_THIGH) < bs_physics::amountOf(pStand, bs_physics::SG_THIGH) * 0.25f, "seated damps SG_THIGH <= 25%");
        CHECK(bs_physics::amountOf(pSit, bs_physics::SG_CLOTH) < bs_physics::amountOf(pStand, bs_physics::SG_CLOTH) * 0.30f, "seated damps SG_CLOTH <= 30%");

        bs_physics::PhysicsRuntime rt;
        bs_physics::PhysicsParams pBelly;
        pBelly.bellyAmt = 2.0f; pBelly.bellySoft = 1.0f; pBelly.worldImpulse = 2.0f; pBelly.postureFlex = 1.0f;
        float pt[3] = {0.f, 0.1f, 0.4f};
        bs_physics::PedMotion m; m.valid = true; m.aLocal[2] = 25.f; // strong upward accel -> strong -Z belly sag!
        double t = 1.0;
        float minZ = 0.f;
        for (int f = 0; f < 60; ++f) {
            t += 1.0 / 60.0; float dt = 0.f; bool fresh = false;
            if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;
            bs_physics::stepSpring(rt.sp[bs_physics::SP_BELLY_LO], bs_physics::SP_BELLY_LO, pt, dt, fresh, pBelly, m, 1.0f);
            minZ = std::min(minZ, rt.sp[bs_physics::SP_BELLY_LO].out[2]);
        }
        CHECK(minZ >= -0.0101f, "crouched/seated belly -Z droop strictly clamped above folded thighs");
    }
}

static void testArmsAndChestRevamp() {
    // 1) solveForearmRelaxRad natural forearm hang & collider guard
    {
        bs_arms::ArmSmoothState stFree, stHip, stVeh, stFlex, stRaised;
        bs_arms::ArmInput in;
        in.shoulder[0] = 0.20f; in.shoulder[1] = 0.0f; in.shoulder[2] = 1.40f;
        in.elbow[0]    = 0.22f; in.elbow[1]    = 0.0f; in.elbow[2]    = 1.10f;
        in.hand[0]     = 0.23f; in.hand[1]     = 0.0f; in.hand[2]     = 0.80f;
        in.latOut[0]   = 1.0f;  in.latOut[1]   = 0.0f;
        in.armRadius   = 0.065f; in.gapMeters = 0.01f; in.enabled = true;
        const float upperAng = 30.f * (3.14159265f / 180.f);

        float relFree = 0.f;
        for (int i = 0; i < 60; ++i)
            relFree = bs_arms::solveForearmRelaxRad(in, upperAng, nullptr, 0, 1.f / 60.f, stFree, false);
        CHECK(relFree > 0.12f && relFree <= 0.28f + 1e-5f,
              "standing abducted arm relaxes forearm naturally (>0.12 and <=0.28 rad)");

        // Wide hip collider right beside the abducted hand -> clamps relax downward to avoid hand-into-hip clipping
        bs_arms::ColliderSample hipCol{{0.24f, 0.0f, 0.84f}, 0.15f, 0.18f, 1, true};
        float relHip = 0.f;
        for (int i = 0; i < 60; ++i)
            relHip = bs_arms::solveForearmRelaxRad(in, upperAng, &hipCol, 1, 1.f / 60.f, stHip, false);
        CHECK(relHip < relFree, "wide hip collider clamps forearm relax downward");

        bs_arms::ArmInput inVeh = in; inVeh.inVehicle = true;
        CHECK(bs_arms::solveForearmRelaxRad(inVeh, upperAng, nullptr, 0, 1.f / 60.f, stVeh, false) == 0.f,
              "inVehicle forearm relax is 0");

        bs_arms::ArmInput inFlex = in; inFlex.postureFlex = 0.35f;
        CHECK(bs_arms::solveForearmRelaxRad(inFlex, upperAng, nullptr, 0, 1.f / 60.f, stFlex, false) == 0.f,
              "crouched/seated forearm relax (flex >= 0.35) is 0");

        bs_arms::ArmInput inRaised = in;
        inRaised.hand[0] = 0.22f; inRaised.hand[1] = 0.30f; inRaised.hand[2] = 1.10f; // horizontal forearm
        CHECK(bs_arms::solveForearmRelaxRad(inRaised, upperAng, nullptr, 0, 1.f / 60.f, stRaised, false) == 0.f,
              "raised/horizontal forearm relax is 0");
    }

    // 2) Whole-chest pectoral & heavy upper-arm physics
    {
        using namespace bs_physics;
        CHECK(SP_COUNT == 12 && SG_COUNT == 6 && kSkinSpringBoneCount == 29,
              "physics expanded to 12 springs, 6 groups, 29 skin spring bones");
        auto findSkinSp = [](const char* nm) -> int {
            for (int i = 0; i < kSkinSpringBoneCount; ++i)
                if (std::strcmp(kSkinSpringBones[i].name, nm) == 0) return kSkinSpringBones[i].spA;
            return -1;
        };
        CHECK(findSkinSp("bm_l_pectoralis") == SP_BREAST_L && findSkinSp("bm_r_pectoralis") == SP_BREAST_R,
              "pectoralis bones driven by SP_BREAST_L/R");
        CHECK(findSkinSp("bm_l_pectoralislo") == SP_BREAST_L && findSkinSp("bm_r_pectoralislo") == SP_BREAST_R,
              "pectoralislo bones driven by SP_BREAST_L/R");
        CHECK(findSkinSp("bm_l_tricep") == SP_ARM_L && findSkinSp("bm_r_tricep") == SP_ARM_R &&
              findSkinSp("bm_l_upperarmlo") == SP_ARM_L && findSkinSp("bm_r_upperarmlo") == SP_ARM_R &&
              findSkinSp("bm_l_upperarm") == SP_ARM_L && findSkinSp("bm_r_upperarm") == SP_ARM_R,
              "upper arm & tricep bones driven by SP_ARM_L/R");

        CHECK(std::fabs(maxDispOf(SG_ARM) - 0.018f) < 1e-5f, "SG_ARM maxDisp is 0.018m");
        PhysicsParams pBare, pSlv, pSit;
        pBare.armAmt = 1.0f;
        pSlv = pBare; pSlv.hasSleeves = true;
        pSit = pBare; pSit.seated = true;
        CHECK(amountOf(pSlv, SG_ARM) < amountOf(pBare, SG_ARM) * 0.75f, "sleeves damp SG_ARM");
        CHECK(amountOf(pSit, SG_ARM) < amountOf(pBare, SG_ARM) * 0.45f, "seated damps SG_ARM");

        int spA = -1, spB = -1; float w = 0.f;
        CHECK(garmentFollowOf("gm_u01_l_upperarm_o", spA, spB, w) && spA == SP_ARM_L && w > 0.5f,
              "upperarm sleeve follows SP_ARM_L");
        CHECK(garmentFollowOf("gm_u01_c_spine4_l", spA, spB, w) && spA == SP_BREAST_L && w > 0.3f,
              "spine4_l follows SP_BREAST_L");
        CHECK(garmentFollowOf("gm_u01_c_spine3_cf", spA, spB, w) && spA == SP_BREAST_L && spB == SP_BREAST_R,
              "spine3_cf follows SP_BREAST_L/R");
        const bool lbFollow = garmentFollowOf("gm_u01_c_spine4_lb", spA, spB, w);
        CHECK(!lbFollow || (spA != SP_BREAST_L && spA != SP_BREAST_R),
              "spine4_lb back bone does NOT follow breast");
    }

    // 3) Center-chest SR_CHEST_C, chest/sleeve ref mapping, and chest-driven bra sizing
    {
        using namespace bs_garments;
        CHECK(SR_COUNT == 15, "SkinRefId expanded to 15 (incl. SR_CHEST_C)");
        CHECK(skinRefOfGarmentBone("gm_bra_c_spine4_c") == SR_CHEST_C, "bra_c maps to SR_CHEST_C");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine4_cf") == SR_CHEST_C, "u01 spine4_cf maps to SR_CHEST_C");
        CHECK(skinRefOfGarmentBone("gm_u02_c_spine5_cf") == SR_CHEST_C, "u02 spine5_cf maps to SR_CHEST_C");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine3_cf") == SR_CHEST_C, "u01 spine3_cf maps to SR_CHEST_C");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine4_l") == SR_BREAST_L, "spine4_l maps to SR_BREAST_L");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine3_lf") == SR_BREAST_L, "spine3_lf maps to SR_BREAST_L");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine4_r") == SR_BREAST_R, "spine4_r maps to SR_BREAST_R");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine3_rf") == SR_BREAST_R, "spine3_rf maps to SR_BREAST_R");
        CHECK(skinRefOfGarmentBone("gm_u01_c_spine4_lb") == SR_BACK_HI, "spine4_lb still maps to SR_BACK_HI");
        CHECK(skinRefOfGarmentBone("gm_u01_l_forearm_o") == SR_ARM_L, "l_forearm maps to SR_ARM_L");
        CHECK(skinRefOfGarmentBone("gm_u02_r_elbow_cf") == SR_ARM_R, "r_elbow maps to SR_ARM_R");
        CHECK(skinRefOfGarmentBone("gm_u01_l_sleeve_o") == SR_ARM_L, "l_sleeve maps to SR_ARM_L");

        GarmentDB db;
        WornGarment bra;
        bra.name = "bra_fr1_001";
        bra.slots = SLOT_BRA;
        bra.cls = classifyGarmentName(bra.name, bra.slots);
        ZoneFatLevels bigBelly{2.5f, 0.0f, 0.0f, 0.0f, 0.0f};
        ZoneFatLevels bigChest{0.0f, 2.0f, 0.0f, 0.0f, 0.0f};
        const auto efBelly = computeEffectiveFit({bra}, false, false, false, false, false, false, false, false, bigBelly, db, true);
        const auto efChest = computeEffectiveFit({bra}, false, false, false, false, false, false, false, false, bigChest, db, true);
        CHECK(efBelly.sizeBraPct == 0.f, "big belly + 0% chest yields sizeBraPct == 0");
        CHECK(efChest.sizeBraPct > 20.f, "200% chest + 0% belly yields sizeBraPct > 20%");
    }
}

	static void testInteractionsAndBackpacks() {
	    using namespace bs_garments;

	    // 1) Garment classification: back / waist gear; baggy must never be an accessory
	    CHECK(classifyGarmentName("backpack_mr1_001_full").isBackGear, "backpack is back gear");
	    CHECK(classifyGarmentName("duffelbag_mr1_001_full").isBackGear, "duffelbag is back gear");
	    CHECK(classifyGarmentName("parachute_mr1_001_full").isBackGear, "parachute is back gear");
	    CHECK(classifyGarmentName("satchel_mr1_001_full").isBackGear, "satchel is back gear");
	    CHECK(classifyGarmentName("harness_mr1_001_full").isBackGear, "harness is back gear");
	    CHECK(classifyGarmentName("crossbody_mr1_001_full").isBackGear, "crossbody is back gear");
	    CHECK(classifyGarmentName("tote_mr1_001_full").isBackGear, "tote is back gear");
	    CHECK(classifyGarmentName("messengerbag_mr1_001_full").isBackGear, "messengerbag is back gear");
	    CHECK(classifyGarmentName("my_bag_01_full").isBackGear, "_bag_ drawable is back gear");
	    CHECK(classifyGarmentName("gymbag_mr1_001_full").isBackGear, "gymbag is back gear");
	    CHECK(classifyGarmentName("belt_mr1_001_full").isWaistGear, "belt is waist gear");
	    CHECK(classifyGarmentName("holster_mr1_001_full").isWaistGear, "holster is waist gear");
	    CHECK(classifyGarmentName("pouch_mr1_001_full").isWaistGear, "pouch is waist gear");
	    CHECK(classifyGarmentName("fannypack_mr1_001_full").isWaistGear, "fannypack is waist gear");
	    CHECK(classifyGarmentName("sheath_mr1_001_full").isWaistGear, "sheath is waist gear");
	    CHECK(classifyGarmentName("canteen_mr1_001_full").isWaistGear, "canteen is waist gear");
	    CHECK(classifyGarmentName("flask_mr1_001_full").isWaistGear, "flask is waist gear");
	    CHECK(classifyGarmentName("walkie_mr1_001_full").isWaistGear, "walkie is waist gear");

	    // Pure accessories keep zero skin coverage
	    const auto ciChain = classifyGarmentName("necklacechain_mr1_002_large_ws04_full");
	    CHECK(ciChain.isAccessory && !ciChain.isBackGear && !ciChain.isWaistGear,
	          "necklace is pure accessory, not back/waist gear");
	    CHECK(!ciChain.covBelly && !ciChain.covChest && !ciChain.covButt && !ciChain.covArms,
	          "pure accessory has zero skin coverage");

	    // baggy must NOT match as accessory/gear
	    const auto ciBaggy = classifyGarmentName("shirtcasual_mr1_038_baggy_c_oc_un_short_full");
	    CHECK(!ciBaggy.isAccessory, "baggy is NOT an accessory");
	    CHECK(!ciBaggy.isBackGear && !ciBaggy.isWaistGear, "baggy is not gear");

	    // 2) Backpack-only on a naked ped: 0% tuck across all zones (incl. wearing ONLY a backpack)
	    GarmentDB db;
	    ZoneFatLevels fat250{2.5f, 2.5f, 2.5f, 2.5f, 0.f};
	    WornGarment wgPack;
	    wgPack.name = "backpack_mr1_001_full";
	    wgPack.cls = classifyGarmentName(wgPack.name);
	    const auto efPack = computeEffectiveFit({wgPack}, false, false, false, false, false, false, false, false, fat250, db, true);
	    CHECK(efPack.hasAccessory && efPack.tuck[TZ_UNDER] == 0.f && efPack.tuck[TZ_CHEST] == 0.f &&
	          efPack.tuck[TZ_BUTT] == 0.f && efPack.tuck[TZ_ARMS] == 0.f && efPack.loveTrimPct == 0.f,
	          "backpack alone on naked ped yields 0% tuck and 0 loveTrim");

	    // 3) BoneGarmentTuning carries isBackGear/isWaistGear
	    ZoneFatLevels fat{1.0f, 1.0f, 1.0f, 1.0f, 0.f};
	    const auto btPack = computeGarmentBoneTuning("backpack_mr1_001_full", SLOT_ACCESSORY, fat, db, true);
	    CHECK(btPack.isAccessory && btPack.isBackGear && !btPack.isWaistGear, "backpack tuning: back gear");
	    const auto btBelt = computeGarmentBoneTuning("belt_mr1_001_full", SLOT_ACCESSORY, fat, db, true);
	    CHECK(btBelt.isAccessory && btBelt.isWaistGear && !btBelt.isBackGear, "belt tuning: waist gear");

	    // 4) interacting disables arm abduction & forearm relax
	    {
	        bs_arms::ArmSmoothState st;
	        bs_arms::ArmInput in;
	        in.shoulder[0] = 0.18f; in.shoulder[1] = 0.0f; in.shoulder[2] = 1.40f;
	        in.elbow[0] = 0.19f; in.elbow[1] = 0.0f; in.elbow[2] = 1.10f;
	        in.hand[0] = 0.20f; in.hand[1] = 0.0f; in.hand[2] = 0.82f;
	        in.latOut[0] = 1.0f; in.latOut[1] = 0.0f;
	        in.armRadius = 0.075f; in.gapMeters = 0.01f; in.enabled = true; in.postureFlex = 0.f;

	        bs_arms::ColliderSample wide{{0.12f, 0.0f, 0.98f}, 0.20f, 0.20f, 1, true};
	        float angNormal = 0.f;
	        for (int i = 0; i < 60; ++i) angNormal = bs_arms::solveArmOutRad(in, &wide, 1, st, 1.f / 60.f, false);
	        CHECK(angNormal > 0.15f, "normal arm abducts against wide hip");

	        bs_arms::ArmInput inInt = in; inInt.interacting = true;
	        float angInt = 0.f;
	        for (int i = 0; i < 60; ++i) angInt = bs_arms::solveArmOutRad(inInt, &wide, 1, st, 1.f / 60.f, false);
	        CHECK(angInt <= 1e-4f, "interacting arm solver returns 0");

	        const float upperAng = 30.f * (3.14159265f / 180.f);
	        bs_arms::ArmSmoothState fst;
	        float relNormal = 0.f;
	        for (int i = 0; i < 60; ++i) relNormal = bs_arms::solveForearmRelaxRad(in, upperAng, &wide, 1, 1.f / 60.f, fst, false);
	        bs_arms::ArmInput inInt2 = in; inInt2.interacting = true;
	        float relInt = 0.f;
	        for (int i = 0; i < 60; ++i) relInt = bs_arms::solveForearmRelaxRad(inInt2, upperAng, &wide, 1, 1.f / 60.f, fst, false);
	        CHECK(relNormal > 0.12f, "normal forearm relaxes");
	        CHECK(relInt <= 1e-4f, "interacting forearm relax returns 0");
	    }

	    // 5) npcContact damps breast/belly displacement & worldImpulse during interaction
	    {
	        auto peakFor = [](bool interacting, float npcContact, int spId) {
	            bs_physics::PhysicsRuntime rt;
	            bs_physics::PhysicsParams p;
	            p.breastAmt = 1.5f; p.buttAmt = 1.5f; p.bellyAmt = 1.5f; p.thighAmt = 1.5f;
	            p.bodySoft = 0.5f; p.bodySettle = 0.5f; p.bellySoft = 0.5f; p.bellySettle = 0.5f;
	            p.worldImpulse = 1.0f; p.garmentFollow = 1.0f;
	            p.interacting = interacting; p.npcContact = npcContact;
	            double t = 1.0; float pt[3] = {0.f, 0.1f, 0.4f}; float peak = 0.f;
	            for (int f = 0; f < 300; ++f) {
	                t += 1.0 / 60.0; float dt = 0.f; bool fresh = false;
	                if (!bs_physics::computeDt(rt, t, dt, fresh)) continue;
	                bs_physics::PedMotion m; m.valid = true;
	                m.aLocal[1] = 3.5f * std::sin(float(f) * 0.25f);
	                bs_physics::stepSpring(rt.sp[spId], spId, pt, dt, fresh, p, m, 0.0f);
	                const float* o = rt.sp[spId].out;
	                peak = std::max(peak, std::sqrt(o[0]*o[0] + o[1]*o[1] + o[2]*o[2]));
	            }
	            return peak;
	        };
	        const float breastNorm = peakFor(false, 0.f, bs_physics::SP_BREAST_L);
	        const float breastContact = peakFor(true, 1.0f, bs_physics::SP_BREAST_L);
	        std::printf("INFO: breast swing normal=%.4fm contact=%.4fm\n", breastNorm, breastContact);
	        CHECK(breastContact < breastNorm * 0.85f, "npcContact damps breast displacement");
	        CHECK(breastContact > 0.001f, "breast still animates under contact");
	    }
	}

int main() {
    testGarments();
    testPhysics();
    testArms();
    testInteractionsAndBackpacks();
    testBlendGuardIdempotency();
    testRestMorphVector();
    testUnifiedSkinIdempotency();
    testPerDrawableIsolation();
    testSecondaryClothPhysics();
    testFatTierMapping();
    testClosedLoopAntiClip();
    testFinalPushFeatures();
    testCrouchAndSeatedPostures();
    testArmsAndChestRevamp();
    if (g_fails == 0) {
        std::printf("ALL SELFTESTS PASSED\n");
        return 0;
    }
    std::printf("%d SELFTEST(S) FAILED\n", g_fails);
    return 1;
}
