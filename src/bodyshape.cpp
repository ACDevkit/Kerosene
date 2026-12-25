// Kerosene - Body Shape (0.14 Revamp, Wardrobe > Body Shape): Jason's and Lucia's body sliders, body size,
// face shape, dual-sided clothing anti-clipping, multi-zone soft-tissue physics, live pause-menu weight,
// multi-ped (lead + companion + twins) pipeline, geometric 22-bone arm collision, and loose-sleeve cloth sync.
//
// Credits: Body-control store chain, setter, and bone lookup follow Modmee Character Editor (GPL-3.0-or-later,
// built on KLVS and Z-ROX research); body control names come from SixNG / OpenVI (GPL-3.0). Bone tables,
// hook signatures, and garment rules verified against game_scarlett_master.exe 1.0.2.1 (PE timestamp 1794606036).
//
// Architecture (single canonical bone-writer pass per skeleton):
//   Stage 0: restoreAllWritten() (restores any slot still matching lastT/S/Q; captures Phone IK cleanly)
//   Stage 1: hipPose()           (standing height root lift + 2-bone leg IK)
//   Stage 2: facePose()          (head/face sliders + full 0-200% faceFat within safe bone caps)
//   Stage 3: volumeAndAxialPose()(pelvis/spine0..4/upperarm volume + counter-scaled head/hands/feet + axial)
//   Stage 4: skinPose()          (sculptural back-fill + attenuated belly hang + covered-zone BM_*/SEC_* tuck)
//   Stage 5: physicsPose()       (8-channel bs_physics springs w/ world accel/yaw impulse, bra support, tanhf cap)
//   Stage 6: garmentPose()       (gm_* + dynamic attached bones: morph size/belly/hip-puff, clearance, layer sep, swing)
//   Stage 7: armPhoneAndCloth()  (22-bone geometric bs_arms solver, Phone IK/prop restore, fmap root + sleeve copy)
//
// Safety invariants:
//   - Zero thread_local (compatible with manual/delayed DLL loading).
//   - Zero C++ destructors inside __try functions (MSVC C2712-clean).
//   - Persistent non-freed stub pages with atomic detour/callback pointers & busy counters (hot-reload safe).
//   - Sub-skeleton FNV-1a hash validated on every pose pass to reject stale slot indices during clothing swaps.
//   - Strict uncovered-skin rule: tuck == 0 when naked or zone uncovered.
//   - Jason and Lucia only (never transformed / NPC models); head/eye caps preserved; size floor = own size.

#include "kerosene.h"
#include "body_parts.h"
#include "bodyshape.h"
#include "undo.h"
#include "bodyshape_garments.h"
#include "bodyshape_physics.h"
#include "bodyshape_arms.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#if defined(_WIN32) && defined(_MSC_VER)
#include <intrin.h>
#include <tlhelp32.h>
#endif

namespace bodyshape {
namespace {

// ============================================================================================
//  What the sliders are
// ============================================================================================
// The parts themselves are in body_parts.h: addons use the same names.
const char* const kGroupName[G_COUNT] = {"Chest", "Belly & Waist", "Hips & Butt", "Legs", "Arms & Shoulders", "Back & Neck"};
const char* const kGroupDesc[G_COUNT] = {
    "Chest fat and muscle, breast size, height, spacing and roundness, cleavage, chest height.",
    "Belly fat, muscle and roundness, love handles.",
    "Hip fat, muscle, width and height; butt fat, muscle and size.",
    "Thigh and calf fat and muscle.",
    "Shoulder, upper arm and forearm fat and muscle, biceps, triceps.",
    "Back fat and muscle, neck fat and muscle."};
constexpr float kCtlMin = -0.5f, kCtlMax = 3.5f;
constexpr float kMaxSize = 2.5f;

// Face shape: head bones moved or scaled (adults-only caps preserved on head & eyeballs).
enum FaceKind { F_SIDE, F_UP, F_FWD, F_ALL, F_MSIDE, F_MUP, F_MFWD, F_MBACK };
struct FaceCtl { const char* key; const char* label; int section; const char* bone[2]; int kind; float lo, hi; bool random; };
enum FaceSection { S_HEAD, S_JAW, S_CHEEKS, S_EYES, S_EARS, S_NECK, S_COUNT };
const char* const kFaceSection[S_COUNT] = {"Head", "Jaw & Chin", "Cheeks", "Eyes", "Ears", "Teeth & Neck"};
const FaceCtl kFace[] = {
    {"head_w", "Head Width", S_HEAD, {"bm_head", nullptr}, F_SIDE, -0.15f, 0.10f, true},
    {"head_h", "Head Height", S_HEAD, {"bm_head", nullptr}, F_UP, -0.15f, 0.10f, true},
    {"head_d", "Head Depth", S_HEAD, {"bm_head", nullptr}, F_FWD, -0.15f, 0.10f, true},
    {"occ", "Back of the Head", S_HEAD, {"bm_occipitalis", nullptr}, F_MBACK, -0.010f, 0.012f, true},
    {"jaw_s", "Jaw Size", S_JAW, {"fb_jaw", nullptr}, F_ALL, -0.12f, 0.12f, true},
    {"jaw_w", "Jaw Width", S_JAW, {"fb_jaw", nullptr}, F_SIDE, -0.25f, 0.25f, true},
    {"jaw_f", "Jaw Forward", S_JAW, {"fb_jaw", nullptr}, F_MFWD, -0.012f, 0.012f, true},
    {"jaw_u", "Jaw Height", S_JAW, {"fb_jaw", nullptr}, F_MUP, -0.012f, 0.012f, true},
    {"chin_s", "Chin Size", S_JAW, {"bm_chin", nullptr}, F_ALL, -0.30f, 0.30f, true},
    {"chin_w", "Chin Width", S_JAW, {"bm_chin", nullptr}, F_SIDE, -0.30f, 0.30f, true},
    {"chin_f", "Chin Forward", S_JAW, {"bm_chin", nullptr}, F_MFWD, -0.012f, 0.012f, true},
    {"chin_u", "Chin Height", S_JAW, {"bm_chin", nullptr}, F_MUP, -0.012f, 0.012f, true},
    {"cheek_s", "Cheek Fullness", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_ALL, -0.30f, 0.30f, true},
    {"cheek_o", "Cheeks Out", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_MSIDE, -0.010f, 0.010f, true},
    {"cheek_u", "Cheek Height", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_MUP, -0.010f, 0.010f, true},
    {"eye_s", "Eye Size", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_ALL, -0.12f, 0.12f, true},
    {"eye_o", "Eye Spacing", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MSIDE, -0.004f, 0.004f, true},
    {"eye_u", "Eye Height", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MUP, -0.004f, 0.004f, true},
    {"eye_f", "Eye Depth", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MFWD, -0.004f, 0.004f, true},
    {"iris_s", "Iris Size", S_EYES, {"fb_l_iris", "fb_r_iris"}, F_ALL, -0.25f, 0.25f, false},
    {"pupil_s", "Pupil Size", S_EYES, {"fb_l_pupil", "fb_r_pupil"}, F_ALL, -0.50f, 0.80f, false},
    {"ear_s", "Ear Size", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_ALL, -0.25f, 0.30f, true},
    {"ear_o", "Ears Out", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_MSIDE, -0.008f, 0.008f, true},
    {"ear_u", "Ear Height", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_MUP, -0.008f, 0.008f, true},
    {"ear_lobe", "Earlobe Size", S_EARS, {"earrig_l_lobe", "earrig_r_lobe"}, F_ALL, -0.40f, 0.60f, true},
    {"ear_top_u", "Ear Tips Height", S_EARS, {"earrig_l_top", "earrig_r_top"}, F_MUP, -0.006f, 0.008f, true},
    {"ear_top_o", "Ear Tips Out", S_EARS, {"earrig_l_top", "earrig_r_top"}, F_MSIDE, -0.006f, 0.008f, true},
    {"teeth_s", "Teeth Size", S_NECK, {"fb_teeth_root_top", "fb_teeth_root_bot"}, F_ALL, -0.12f, 0.15f, false},
    {"throat", "Throat", S_NECK, {"bm_throat2", nullptr}, F_MFWD, -0.008f, 0.010f, true},
    {"neck_w", "Neck Sides", S_NECK, {"bm_l_mastoid2", "bm_r_mastoid2"}, F_MSIDE, -0.008f, 0.010f, true},
};
constexpr int NF = int(sizeof kFace / sizeof kFace[0]);

struct FitCtl { const char* key; const char* label; const char* desc; float lo; };
const FitCtl kFit[] = {
    {"chest", "Clothes at the Chest", "Moves the clothes away from the body (or onto it) around the chest.", -6.f},
    {"waist", "Clothes at the Waist", "Around the waist and belly.", -6.f},
    {"hips", "Clothes at the Hips", "Around the hips and the butt.", -6.f},
    {"legs", "Clothes at the Legs", "Around the thighs and knees.", -6.f},
    {"shoulders", "Clothes at the Shoulders", "Around the shoulders and the neck.", -6.f},
    {"bust", "Bust of the Clothes", "The cups of a bra or a top's bust.", -6.f},
    {"shoulder_w", "Shoulder Width", "Each shoulder further out: the body and what's worn on it move together.", 0.f},
    {"arm_len", "Arm Length", "Longer arms: the body and what's worn on it move together.", 0.f},
};
constexpr int NFIT = int(sizeof kFit / sizeof kFit[0]);
constexpr int kFitAxial = 6;
constexpr float kFitHi = 25.f;
struct FitBone { const char* name; int grp; uint8_t layer; };  // layer: 0=inner upper/bra, 1=outer upper, 2=lower
const FitBone kFitBones[] = {
    {"gm_bra_c_spine4_c", 5, 0}, {"gm_bra_l_breast01_c", 5, 0}, {"gm_bra_l_breast02_c", 5, 0}, {"gm_bra_l_breast02_i", 5, 0},
    {"gm_bra_l_breast02_o", 5, 0}, {"gm_bra_l_breast03_c", 5, 0}, {"gm_bra_l_breast03_i", 5, 0}, {"gm_bra_l_breast03_o", 5, 0},
    {"gm_bra_l_breast04_c", 5, 0}, {"gm_bra_l_breast04_i", 5, 0}, {"gm_bra_l_strap01_c", 5, 0}, {"gm_bra_r_breast01_c", 5, 0},
    {"gm_bra_r_breast02_c", 5, 0}, {"gm_bra_r_breast02_i", 5, 0}, {"gm_bra_r_breast02_o", 5, 0}, {"gm_bra_r_breast03_c", 5, 0},
    {"gm_bra_r_breast03_i", 5, 0}, {"gm_bra_r_breast03_o", 5, 0}, {"gm_bra_r_breast04_c", 5, 0}, {"gm_bra_r_breast04_i", 5, 0},
    {"gm_bra_r_strap01_c", 5, 0},
    {"gm_l01_c_pelvis_cb", 2, 2}, {"gm_l01_c_pelvis_cf", 2, 2}, {"gm_l01_c_pelvis_cm", 2, 2}, {"gm_l01_c_pelvis_l", 2, 2},
    {"gm_l01_c_pelvis_lb", 2, 2}, {"gm_l01_c_pelvis_lf", 2, 2}, {"gm_l01_c_pelvis_r", 2, 2}, {"gm_l01_c_pelvis_rb", 2, 2},
    {"gm_l01_c_pelvis_rf", 2, 2},
    {"gm_l01_c_spine0_cb", 1, 2}, {"gm_l01_c_spine0_cf", 1, 2}, {"gm_l01_c_spine0_l", 1, 2}, {"gm_l01_c_spine0_lb", 1, 2},
    {"gm_l01_c_spine0_lf", 1, 2}, {"gm_l01_c_spine0_r", 1, 2}, {"gm_l01_c_spine0_rb", 1, 2}, {"gm_l01_c_spine0_rf", 1, 2},
    {"gm_l01_c_spine1_cb", 1, 2}, {"gm_l01_c_spine1_cf", 1, 2}, {"gm_l01_c_spine1_l", 1, 2}, {"gm_l01_c_spine1_lb", 1, 2},
    {"gm_l01_c_spine1_lf", 1, 2}, {"gm_l01_c_spine1_r", 1, 2}, {"gm_l01_c_spine1_rb", 1, 2}, {"gm_l01_c_spine1_rf", 1, 2},
    {"gm_l01_l_knee_cb", 3, 2}, {"gm_l01_l_knee_cf", 3, 2}, {"gm_l01_l_knee_i", 3, 2}, {"gm_l01_l_knee_o", 3, 2},
    {"gm_l01_l_thigh01_cb", 3, 2}, {"gm_l01_l_thigh01_cf", 3, 2}, {"gm_l01_l_thigh01_i", 3, 2}, {"gm_l01_l_thigh01_o", 3, 2},
    {"gm_l01_l_thigh02_cb", 3, 2}, {"gm_l01_l_thigh02_cf", 3, 2}, {"gm_l01_l_thigh02_i", 3, 2}, {"gm_l01_l_thigh02_o", 3, 2},
    {"gm_l01_l_thighbutt_cb", 2, 2},
    {"gm_l01_r_knee_cb", 3, 2}, {"gm_l01_r_knee_cf", 3, 2}, {"gm_l01_r_knee_i", 3, 2}, {"gm_l01_r_knee_o", 3, 2},
    {"gm_l01_r_thigh01_cb", 3, 2}, {"gm_l01_r_thigh01_cf", 3, 2}, {"gm_l01_r_thigh01_i", 3, 2}, {"gm_l01_r_thigh01_o", 3, 2},
    {"gm_l01_r_thigh02_cb", 3, 2}, {"gm_l01_r_thigh02_cf", 3, 2}, {"gm_l01_r_thigh02_i", 3, 2}, {"gm_l01_r_thigh02_o", 3, 2},
    {"gm_l01_r_thighbutt_cb", 2, 2},
    {"gm_u01_c_neck1_cb", 0, 0}, {"gm_u01_c_neck1_cf", 0, 0}, {"gm_u01_c_neck1_lb", 0, 0}, {"gm_u01_c_neck1_lf", 0, 0},
    {"gm_u01_c_neck1_rb", 0, 0}, {"gm_u01_c_neck1_rf", 0, 0},
    {"gm_u01_c_pelvis_cb", 2, 0}, {"gm_u01_c_pelvis_cf", 2, 0}, {"gm_u01_c_pelvis_cm", 2, 0}, {"gm_u01_c_pelvis_l", 2, 0},
    {"gm_u01_c_pelvis_lb", 2, 0}, {"gm_u01_c_pelvis_lf", 2, 0}, {"gm_u01_c_pelvis_r", 2, 0}, {"gm_u01_c_pelvis_rb", 2, 0},
    {"gm_u01_c_pelvis_rf", 2, 0},
    {"gm_u01_c_spine0_cb", 1, 0}, {"gm_u01_c_spine0_cf", 1, 0}, {"gm_u01_c_spine0_l", 1, 0}, {"gm_u01_c_spine0_lb", 1, 0},
    {"gm_u01_c_spine0_lf", 1, 0}, {"gm_u01_c_spine0_r", 1, 0}, {"gm_u01_c_spine0_rb", 1, 0}, {"gm_u01_c_spine0_rf", 1, 0},
    {"gm_u01_c_spine1_cb", 1, 0}, {"gm_u01_c_spine1_cf", 1, 0}, {"gm_u01_c_spine1_l", 1, 0}, {"gm_u01_c_spine1_lb", 1, 0},
    {"gm_u01_c_spine1_lf", 1, 0}, {"gm_u01_c_spine1_r", 1, 0}, {"gm_u01_c_spine1_rb", 1, 0}, {"gm_u01_c_spine1_rf", 1, 0},
    {"gm_u01_c_spine2_cb", 1, 0}, {"gm_u01_c_spine2_cf", 1, 0}, {"gm_u01_c_spine2_l", 1, 0}, {"gm_u01_c_spine2_lb", 1, 0},
    {"gm_u01_c_spine2_lf", 1, 0}, {"gm_u01_c_spine2_r", 1, 0}, {"gm_u01_c_spine2_rb", 1, 0}, {"gm_u01_c_spine2_rf", 1, 0},
    {"gm_u01_c_spine3_cb", 0, 0}, {"gm_u01_c_spine3_cf", 0, 0}, {"gm_u01_c_spine3_l", 0, 0}, {"gm_u01_c_spine3_lb", 0, 0},
    {"gm_u01_c_spine3_lf", 0, 0}, {"gm_u01_c_spine3_r", 0, 0}, {"gm_u01_c_spine3_rb", 0, 0}, {"gm_u01_c_spine3_rf", 0, 0},
    {"gm_u01_c_spine4_cb", 0, 0}, {"gm_u01_c_spine4_cf", 0, 0}, {"gm_u01_c_spine4_l", 0, 0}, {"gm_u01_c_spine4_lb", 0, 0},
    {"gm_u01_c_spine4_lf", 0, 0}, {"gm_u01_c_spine4_r", 0, 0}, {"gm_u01_c_spine4_rb", 0, 0}, {"gm_u01_c_spine4_rf", 0, 0},
    {"gm_u01_c_spine5_cb", 0, 0}, {"gm_u01_c_spine5_cf", 0, 0}, {"gm_u01_c_spine5_l", 0, 0}, {"gm_u01_c_spine5_lb", 0, 0},
    {"gm_u01_c_spine5_lf", 0, 0}, {"gm_u01_c_spine5_r", 0, 0}, {"gm_u01_c_spine5_rb", 0, 0}, {"gm_u01_c_spine5_rf", 0, 0},
    {"gm_u01_c_spine6_cb", 0, 0}, {"gm_u01_c_spine6_cf", 0, 0}, {"gm_u01_c_spine6_l", 0, 0}, {"gm_u01_c_spine6_lb", 0, 0},
    {"gm_u01_c_spine6_lf", 0, 0}, {"gm_u01_c_spine6_r", 0, 0}, {"gm_u01_c_spine6_rb", 0, 0}, {"gm_u01_c_spine6_rf", 0, 0},
    {"gm_u01_c_thigh01_cb", 3, 0}, {"gm_u01_c_thigh01_cf", 3, 0}, {"gm_u01_c_trap", 4, 0},
    {"gm_u01_l_armpit", 0, 0}, {"gm_u01_l_delt_b", 4, 0}, {"gm_u01_l_delt_f", 4, 0}, {"gm_u01_l_delt_o", 4, 0},
    {"gm_u01_l_thigh01_cb", 3, 0}, {"gm_u01_l_thigh01_cf", 3, 0}, {"gm_u01_l_thigh01_o", 3, 0}, {"gm_u01_l_trap", 4, 0},
    {"gm_u01_r_armpit", 0, 0}, {"gm_u01_r_delt_b", 4, 0}, {"gm_u01_r_delt_f", 4, 0}, {"gm_u01_r_delt_o", 4, 0},
    {"gm_u01_r_thigh01_cb", 3, 0}, {"gm_u01_r_thigh01_cf", 3, 0}, {"gm_u01_r_thigh01_o", 3, 0}, {"gm_u01_r_trap", 4, 0},
    {"gm_u01_l_clavicle_cb", 4, 0}, {"gm_u01_l_clavicle_cf", 4, 0}, {"gm_u01_l_clavicle_t", 4, 0}, {"gm_u01_l_clavicle_b", 4, 0},
    {"gm_u01_r_clavicle_cb", 4, 0}, {"gm_u01_r_clavicle_cf", 4, 0}, {"gm_u01_r_clavicle_t", 4, 0}, {"gm_u01_r_clavicle_b", 4, 0},
    {"gm_u01_l_shoulder_cb", 4, 0}, {"gm_u01_l_shoulder_cf", 4, 0}, {"gm_u01_l_shoulder_o", 4, 0}, {"gm_u01_l_shoulder_t", 4, 0},
    {"gm_u01_r_shoulder_cb", 4, 0}, {"gm_u01_r_shoulder_cf", 4, 0}, {"gm_u01_r_shoulder_o", 4, 0}, {"gm_u01_r_shoulder_t", 4, 0},
    {"gm_u01_l_upperarm_cb", 4, 0}, {"gm_u01_l_upperarm_cf", 4, 0}, {"gm_u01_l_upperarm_i", 4, 0}, {"gm_u01_l_upperarm_o", 4, 0},
    {"gm_u01_r_upperarm_cb", 4, 0}, {"gm_u01_r_upperarm_cf", 4, 0}, {"gm_u01_r_upperarm_i", 4, 0}, {"gm_u01_r_upperarm_o", 4, 0},
    {"gm_u01_l_upperarm01_cb", 4, 0}, {"gm_u01_l_upperarm01_cf", 4, 0}, {"gm_u01_l_upperarm01_i", 4, 0}, {"gm_u01_l_upperarm01_o", 4, 0},
    {"gm_u01_r_upperarm01_cb", 4, 0}, {"gm_u01_r_upperarm01_cf", 4, 0}, {"gm_u01_r_upperarm01_i", 4, 0}, {"gm_u01_r_upperarm01_o", 4, 0},
    {"gm_u01_l_upperarm02_cb", 4, 0}, {"gm_u01_l_upperarm02_cf", 4, 0}, {"gm_u01_l_upperarm02_i", 4, 0}, {"gm_u01_l_upperarm02_o", 4, 0},
    {"gm_u01_r_upperarm02_cb", 4, 0}, {"gm_u01_r_upperarm02_cf", 4, 0}, {"gm_u01_r_upperarm02_i", 4, 0}, {"gm_u01_r_upperarm02_o", 4, 0},
    {"gm_u01_l_bust_cf", 5, 0}, {"gm_u01_l_bust_i", 5, 0}, {"gm_u01_l_bust_o", 5, 0}, {"gm_u01_l_bust_b", 5, 0},
    {"gm_u01_r_bust_cf", 5, 0}, {"gm_u01_r_bust_i", 5, 0}, {"gm_u01_r_bust_o", 5, 0}, {"gm_u01_r_bust_b", 5, 0},
    {"gm_u02_c_neck1_cb", 0, 1}, {"gm_u02_c_neck1_cf", 0, 1}, {"gm_u02_c_neck1_lb", 0, 1}, {"gm_u02_c_neck1_lf", 0, 1},
    {"gm_u02_c_neck1_rb", 0, 1}, {"gm_u02_c_neck1_rf", 0, 1},
    {"gm_u02_c_pelvis_cb", 2, 1}, {"gm_u02_c_pelvis_cf", 2, 1}, {"gm_u02_c_pelvis_cm", 2, 1}, {"gm_u02_c_pelvis_l", 2, 1},
    {"gm_u02_c_pelvis_lb", 2, 1}, {"gm_u02_c_pelvis_lf", 2, 1}, {"gm_u02_c_pelvis_r", 2, 1}, {"gm_u02_c_pelvis_rb", 2, 1},
    {"gm_u02_c_pelvis_rf", 2, 1},
    {"gm_u02_c_spine0_cb", 1, 1}, {"gm_u02_c_spine0_cf", 1, 1}, {"gm_u02_c_spine0_l", 1, 1}, {"gm_u02_c_spine0_lb", 1, 1},
    {"gm_u02_c_spine0_lf", 1, 1}, {"gm_u02_c_spine0_r", 1, 1}, {"gm_u02_c_spine0_rb", 1, 1}, {"gm_u02_c_spine0_rf", 1, 1},
    {"gm_u02_c_spine1_cb", 1, 1}, {"gm_u02_c_spine1_cf", 1, 1}, {"gm_u02_c_spine1_l", 1, 1}, {"gm_u02_c_spine1_lb", 1, 1},
    {"gm_u02_c_spine1_lf", 1, 1}, {"gm_u02_c_spine1_r", 1, 1}, {"gm_u02_c_spine1_rb", 1, 1}, {"gm_u02_c_spine1_rf", 1, 1},
    {"gm_u02_c_spine2_cb", 1, 1}, {"gm_u02_c_spine2_cf", 1, 1}, {"gm_u02_c_spine2_l", 1, 1}, {"gm_u02_c_spine2_lb", 1, 1},
    {"gm_u02_c_spine2_lf", 1, 1}, {"gm_u02_c_spine2_r", 1, 1}, {"gm_u02_c_spine2_rb", 1, 1}, {"gm_u02_c_spine2_rf", 1, 1},
    {"gm_u02_c_spine3_cb", 0, 1}, {"gm_u02_c_spine3_cf", 0, 1}, {"gm_u02_c_spine3_l", 0, 1}, {"gm_u02_c_spine3_lb", 0, 1},
    {"gm_u02_c_spine3_lf", 0, 1}, {"gm_u02_c_spine3_r", 0, 1}, {"gm_u02_c_spine3_rb", 0, 1}, {"gm_u02_c_spine3_rf", 0, 1},
    {"gm_u02_c_spine4_cb", 0, 1}, {"gm_u02_c_spine4_cf", 0, 1}, {"gm_u02_c_spine4_l", 0, 1}, {"gm_u02_c_spine4_lb", 0, 1},
    {"gm_u02_c_spine4_lf", 0, 1}, {"gm_u02_c_spine4_r", 0, 1}, {"gm_u02_c_spine4_rb", 0, 1}, {"gm_u02_c_spine4_rf", 0, 1},
    {"gm_u02_c_spine5_cb", 0, 1}, {"gm_u02_c_spine5_cf", 0, 1}, {"gm_u02_c_spine5_l", 0, 1}, {"gm_u02_c_spine5_lb", 0, 1},
    {"gm_u02_c_spine5_lf", 0, 1}, {"gm_u02_c_spine5_r", 0, 1}, {"gm_u02_c_spine5_rb", 0, 1}, {"gm_u02_c_spine5_rf", 0, 1},
    {"gm_u02_c_spine6_cb", 0, 1}, {"gm_u02_c_spine6_cf", 0, 1}, {"gm_u02_c_spine6_l", 0, 1}, {"gm_u02_c_spine6_lb", 0, 1},
    {"gm_u02_c_spine6_lf", 0, 1}, {"gm_u02_c_spine6_r", 0, 1}, {"gm_u02_c_spine6_rb", 0, 1}, {"gm_u02_c_spine6_rf", 0, 1},
    {"gm_u02_l_clavicle_cb", 4, 1}, {"gm_u02_l_clavicle_cf", 4, 1}, {"gm_u02_l_clavicle_t", 4, 1}, {"gm_u02_l_clavicle_b", 4, 1},
    {"gm_u02_r_clavicle_cb", 4, 1}, {"gm_u02_r_clavicle_cf", 4, 1}, {"gm_u02_r_clavicle_t", 4, 1}, {"gm_u02_r_clavicle_b", 4, 1},
    {"gm_u02_l_shoulder_cb", 4, 1}, {"gm_u02_l_shoulder_cf", 4, 1}, {"gm_u02_l_shoulder_o", 4, 1}, {"gm_u02_l_shoulder_t", 4, 1},
    {"gm_u02_r_shoulder_cb", 4, 1}, {"gm_u02_r_shoulder_cf", 4, 1}, {"gm_u02_r_shoulder_o", 4, 1}, {"gm_u02_r_shoulder_t", 4, 1},
    {"gm_u02_l_upperarm_cb", 4, 1}, {"gm_u02_l_upperarm_cf", 4, 1}, {"gm_u02_l_upperarm_i", 4, 1}, {"gm_u02_l_upperarm_o", 4, 1},
    {"gm_u02_r_upperarm_cb", 4, 1}, {"gm_u02_r_upperarm_cf", 4, 1}, {"gm_u02_r_upperarm_i", 4, 1}, {"gm_u02_r_upperarm_o", 4, 1},
    {"gm_u02_l_upperarm01_cb", 4, 1}, {"gm_u02_l_upperarm01_cf", 4, 1}, {"gm_u02_l_upperarm01_i", 4, 1}, {"gm_u02_l_upperarm01_o", 4, 1},
    {"gm_u02_r_upperarm01_cb", 4, 1}, {"gm_u02_r_upperarm01_cf", 4, 1}, {"gm_u02_r_upperarm01_i", 4, 1}, {"gm_u02_r_upperarm01_o", 4, 1},
    {"gm_u02_l_upperarm02_cb", 4, 1}, {"gm_u02_l_upperarm02_cf", 4, 1}, {"gm_u02_l_upperarm02_i", 4, 1}, {"gm_u02_l_upperarm02_o", 4, 1},
    {"gm_u02_r_upperarm02_cb", 4, 1}, {"gm_u02_r_upperarm02_cf", 4, 1}, {"gm_u02_r_upperarm02_i", 4, 1}, {"gm_u02_r_upperarm02_o", 4, 1},
    {"gm_u02_l_delt_b", 4, 1}, {"gm_u02_l_delt_f", 4, 1}, {"gm_u02_l_delt_o", 4, 1}, {"gm_u02_l_trap", 4, 1},
    {"gm_u02_r_delt_b", 4, 1}, {"gm_u02_r_delt_f", 4, 1}, {"gm_u02_r_delt_o", 4, 1}, {"gm_u02_r_trap", 4, 1},
    {"gm_u02_l_bust_cf", 5, 1}, {"gm_u02_l_bust_i", 5, 1}, {"gm_u02_l_bust_o", 5, 1}, {"gm_u02_l_bust_b", 5, 1},
    {"gm_u02_r_bust_cf", 5, 1}, {"gm_u02_r_bust_i", 5, 1}, {"gm_u02_r_bust_o", 5, 1}, {"gm_u02_r_bust_b", 5, 1},
    {"skel_l_upperarm", 6, 0}, {"skel_r_upperarm", 6, 0},
    {"skel_l_forearm", 7, 0}, {"skel_r_forearm", 7, 0}, {"skel_l_hand", 7, 0}, {"skel_r_hand", 7, 0},
};

struct BounceCtl { const char* key; const char* label; const char* desc; float hi, def; };
const BounceCtl kBounce[] = {
    {"breast", "Breast Bounce", "Breasts bounce as the body moves (0: game's motion). Bra support & clothing follow sync automatically.", 300.f, 0.f},
    {"butt", "Butt Bounce", "The butt bounces as the body moves (0: game's motion). Clothing moves with it.", 300.f, 0.f},
    {"soft", "Bounce Softness", "How slowly it swings: higher is softer and slower.", 100.f, 50.f},
    {"settle", "Bounce Settling", "How long it keeps swinging after a move: higher swings on for longer.", 100.f, 50.f},
};
const BounceCtl kBelly[] = {
    {"belly", "Belly Swing", "How far the belly chain swings as the body moves (0: off). Clothing over the belly moves with it.", 200.f, 0.f},
    {"belly_soft", "Belly Softness", "Higher: slower and softer.", 100.f, 50.f},
    {"belly_rest", "Belly Settling", "Higher: it swings on for longer.", 100.f, 50.f},
};

// ============================================================================================
//  Each character's choices (Kerosene\bodyshape.ini)
//  NOTE: Internally JASON = 0, LUCIA = 1 (opposite of wearlook/wardrobe where Lucia = 0, Jason = 1!)
// ============================================================================================
enum Who { JASON = 0, LUCIA = 1 };
constexpr uint32_t kJasonHash = 0x072B3FF4u, kLuciaHash = 0xD058819Fu;
struct Shape {
    float body[NC] = {};
    float size = 100.f;
    float face[NF] = {};
    float fit[NFIT] = {};
    float bounce[4] = {0.f, 0.f, 50.f, 50.f};
    float belly[3] = {0.f, 50.f, 50.f};
    float thighBounce = 0.f;      // bounce.thigh (0..200%, def 0)
    float worldImpulse = 100.f;   // physics.world_impulse (0..200%, def 100)
    float braSupport = 25.f;      // physics.bra_support (0..100%, def 25)
    float garmentFollow = 100.f;  // physics.garment_follow (0..150%, def 100)
    float clothSway = 100.f;      // physics.cloth_sway (0..200%, def 100)
    bool autoPhysics = true;      // physics.auto (def ON: auto bounce/thigh/cloth for body shape)
    float faceFat[3] = {};        // 0 cheeks, 1 jaw (jowls), 2 chin (double chin); 0..200
    float armsOut = 0.f;          // 0..30 deg
    float armGap = -11.f;         // -10..15 cm (-11 auto)
    float armGapNoMuscle = -11.f; // -10..15 cm (-11 auto)
    bool armsAvoidHips = true;    // fit.arms_avoid_hips (def ON: automatic 22-bone arm collision)
    float weightLb = 0.f;         // pause menu weight in pounds (0: game's own)
    bool stand = true;
    bool autoFit = true;
    bool autoVolume = true;       // vol.auto (def ON: auto torso width/depth, lower thickness, arm angle from body shape)
    bool autoShape = true;        // auto.shape (def ON: auto natural proportions / anatomical Case A/B/C + faceFat fallback)
    bool autoPosture = true;      // auto.posture (def ON: crouch/sit/vehicle compression + object/weapon/NPC interaction safety)
    bool autoGearFit = true;      // auto.gear (def ON: backpack/duffel/holster/belt/pouch/necklace anti-clip clearance)
    float volWidth = 100.f;
    float volDepth = 100.f;
    float volLower = 100.f;
    float armAngle = 0.f;
    std::map<uint32_t, float> base;
    float own = 0.f;
};
Shape g_s[2];
int g_who = -1;
Shape& cur() { return g_s[g_who == JASON ? JASON : LUCIA]; }
const char* whoKey(int w) { return w == JASON ? "jason" : "lucia"; }
const char* whoName(int w) { return w == JASON ? "Jason" : "Lucia"; }
bool g_loaded = false, g_dirtySave = false;
double g_saveAt = 0;
float g_macro[2] = {};
int g_bodyPresetMenu = -1;
int g_root = -1, g_groupMenu[G_COUNT] = {}, g_faceMenu = -1, g_faceSect[S_COUNT] = {};
int g_fitMenu = -1, g_wornMenu = -1, g_garmentEditMenu = -1, g_bounceMenu = -1, g_stanceMenu = -1, g_presetMenu = -1;
bool g_faceDirty = true, g_fitDirty = true, g_bounceDirty = true, g_bodyDirty = true, g_stanceDirty = true;

// Garment override DB + live worn inspection state (UI fiber)
bs_garments::GarmentDB g_gdb;
bool g_gdbLoaded = false;
std::vector<bs_garments::WornGarment> g_uiWorn;
std::string g_uiFitSummary = "Idle";
std::string g_uiAutoCmSummary = "Auto ON";
std::string g_uiVolSummary = "Auto ON";
std::string g_uiShapeSummary = "Auto ON";
std::string g_uiPostureSummary = "Auto ON";
std::string g_uiGearSummary = "Auto ON";
std::string g_editGarmentName;
bs_garments::GarmentTuning g_editTuning;
bool g_editFields[8] = {};  // size, belly, under, chest, butt, arms, hips, love

std::wstring iniPath() { return util::dataDir() + L"bodyshape.ini"; }
std::wstring baseGarmentsPath() { return util::dataDir() + L"addons\\heavy-weight\\garments.ini"; }
std::wstring userGarmentsPath() { return util::dataDir() + L"garments.ini"; }

void loadGarmentsDB() {
    g_gdbLoaded = true;
    g_gdb.clear();
    const bool b = g_gdb.loadFile(baseGarmentsPath(), false);
    const bool u = g_gdb.loadFile(userGarmentsPath(), true);
    util::log("bodyshape: garments DB loaded (base=%d entries=%zu, user=%d entries=%zu)",
              b ? 1 : 0, g_gdb.baseCount(), u ? 1 : 0, g_gdb.userCount());
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    loadGarmentsDB();
    util::Ini ini;
    if (!ini.load(iniPath())) return;
    for (int w = 0; w < 2; ++w) {
        Shape& s = g_s[w];
        const std::string p = std::string(whoKey(w)) + ".";
        for (int i = 0; i < NC; ++i) s.body[i] = std::min(250.f, std::max(-100.f, ini.getf(p + "body." + kControls[i].key, 0.f)));
        s.size = std::min(300.f, std::max(100.f, ini.getf(p + "size", 100.f)));
        for (int i = 0; i < NF; ++i) s.face[i] = std::min(100.f, std::max(-100.f, ini.getf(p + "face." + kFace[i].key, 0.f)));
        for (int i = 0; i < NFIT; ++i) s.fit[i] = std::min(kFitHi, std::max(kFit[i].lo, ini.getf(p + "fit." + kFit[i].key, 0.f)));
        for (int i = 0; i < 4; ++i) s.bounce[i] = std::min(kBounce[i].hi, std::max(0.f, ini.getf(p + "bounce." + kBounce[i].key, kBounce[i].def)));
        for (int i = 0; i < 3; ++i) s.belly[i] = std::min(kBelly[i].hi, std::max(0.f, ini.getf(p + "physics." + kBelly[i].key, kBelly[i].def)));
        s.thighBounce = std::min(200.f, std::max(0.f, ini.getf(p + "bounce.thigh", 0.f)));
        s.worldImpulse = std::min(200.f, std::max(0.f, ini.getf(p + "physics.world_impulse", 100.f)));
        s.braSupport = std::min(100.f, std::max(0.f, ini.getf(p + "physics.bra_support", 25.f)));
        s.garmentFollow = std::min(150.f, std::max(0.f, ini.getf(p + "physics.garment_follow", 100.f)));
        s.clothSway = std::min(200.f, std::max(0.f, ini.getf(p + "physics.cloth_sway", 100.f)));
        s.autoPhysics = ini.geti(p + "physics.auto", 1) != 0;
        s.faceFat[0] = std::min(200.f, std::max(0.f, ini.getf(p + "face.cheeks", 0.f)));
        s.faceFat[1] = std::min(200.f, std::max(0.f, ini.getf(p + "face.jaw", 0.f)));
        s.faceFat[2] = std::min(200.f, std::max(0.f, ini.getf(p + "face.chin", 0.f)));
        s.armsOut = std::min(30.f, std::max(0.f, ini.getf(p + "fit.arms_out", 0.f)));
        s.armGap = std::min(15.f, std::max(-11.f, ini.getf(p + "fit.arm_gap", -11.f)));
        s.armGapNoMuscle = std::min(15.f, std::max(-11.f, ini.getf(p + "fit.arm_gap_no_muscle", -11.f)));
        s.armsAvoidHips = ini.geti(p + "fit.arms_avoid_hips", 1) != 0;
        s.weightLb = std::min(1000.f, std::max(0.f, ini.getf(p + "stats.weight", 0.f)));
        s.stand = ini.geti(p + "stand", 1) != 0;
        s.autoFit = ini.geti(p + "stance.auto_fit", 1) != 0;
        s.autoVolume = ini.geti(p + "vol.auto", 1) != 0;
        s.autoShape = ini.geti(p + "auto.shape", 1) != 0;
        s.autoPosture = ini.geti(p + "auto.posture", 1) != 0;
        s.autoGearFit = ini.geti(p + "auto.gear", 1) != 0;
        s.volWidth = std::min(300.f, std::max(100.f, ini.getf(p + "vol.width", 100.f)));
        s.volDepth = std::min(300.f, std::max(100.f, ini.getf(p + "vol.depth", 100.f)));
        s.volLower = std::min(300.f, std::max(100.f, ini.getf(p + "vol.lower", 100.f)));
        s.armAngle = std::min(40.f, std::max(0.f, ini.getf(p + "vol.arm_angle", 0.f)));
        const float own = ini.getf(p + "own_size", 0.f);
        s.own = std::isfinite(own) && own > 0.8f && own < 1.25f ? own : 0.f;
        const std::string bp = p + "base.";
        for (const auto& kv : ini.kv) {
            if (kv.first.compare(0, bp.size(), bp) != 0) continue;
            const uint32_t id = uint32_t(strtoul(kv.first.c_str() + bp.size(), nullptr, 16));
            const float v = strtof(kv.second.c_str(), nullptr);
            if (id && std::isfinite(v) && s.base.size() < 4096) s.base[id] = std::min(kCtlMax, std::max(kCtlMin, v));
        }
    }
}

void save() {
    util::Ini ini;
    auto num = [](float v) { char b[32]; snprintf(b, sizeof b, "%g", double(v)); return std::string(b); };
    for (int w = 0; w < 2; ++w) {
        const Shape& s = g_s[w];
        const std::string p = std::string(whoKey(w)) + ".";
        for (int i = 0; i < NC; ++i) if (s.body[i] != 0) ini.set(p + "body." + kControls[i].key, num(s.body[i]));
        if (s.size != 100.f) ini.set(p + "size", num(s.size));
        for (int i = 0; i < NF; ++i) if (s.face[i] != 0) ini.set(p + "face." + kFace[i].key, num(s.face[i]));
        for (int i = 0; i < NFIT; ++i) if (s.fit[i] != 0) ini.set(p + "fit." + kFit[i].key, num(s.fit[i]));
        for (int i = 0; i < 4; ++i) if (s.bounce[i] != kBounce[i].def) ini.set(p + "bounce." + kBounce[i].key, num(s.bounce[i]));
        for (int i = 0; i < 3; ++i) if (s.belly[i] != kBelly[i].def) ini.set(p + "physics." + kBelly[i].key, num(s.belly[i]));
        if (s.thighBounce != 0.f) ini.set(p + "bounce.thigh", num(s.thighBounce));
        if (s.worldImpulse != 100.f) ini.set(p + "physics.world_impulse", num(s.worldImpulse));
        if (s.braSupport != 25.f) ini.set(p + "physics.bra_support", num(s.braSupport));
        if (s.garmentFollow != 100.f) ini.set(p + "physics.garment_follow", num(s.garmentFollow));
        if (s.clothSway != 100.f) ini.set(p + "physics.cloth_sway", num(s.clothSway));
        if (!s.autoPhysics) ini.seti(p + "physics.auto", 0);
        if (s.faceFat[0] != 0) ini.set(p + "face.cheeks", num(s.faceFat[0]));
        if (s.faceFat[1] != 0) ini.set(p + "face.jaw", num(s.faceFat[1]));
        if (s.faceFat[2] != 0) ini.set(p + "face.chin", num(s.faceFat[2]));
        if (s.armsOut != 0) ini.set(p + "fit.arms_out", num(s.armsOut));
        if (s.armGap != -11.f) ini.set(p + "fit.arm_gap", num(s.armGap));
        if (s.armGapNoMuscle != -11.f) ini.set(p + "fit.arm_gap_no_muscle", num(s.armGapNoMuscle));
        if (!s.armsAvoidHips) ini.seti(p + "fit.arms_avoid_hips", 0);
        if (s.weightLb != 0) ini.set(p + "stats.weight", num(s.weightLb));
        if (!s.stand) ini.seti(p + "stand", 0);
        if (!s.autoFit) ini.seti(p + "stance.auto_fit", 0);
        if (!s.autoVolume) ini.seti(p + "vol.auto", 0);
        if (!s.autoShape) ini.seti(p + "auto.shape", 0);
        if (!s.autoPosture) ini.seti(p + "auto.posture", 0);
        if (!s.autoGearFit) ini.seti(p + "auto.gear", 0);
        if (s.volWidth != 100.f) ini.set(p + "vol.width", num(s.volWidth));
        if (s.volDepth != 100.f) ini.set(p + "vol.depth", num(s.volDepth));
        if (s.volLower != 100.f) ini.set(p + "vol.lower", num(s.volLower));
        if (s.armAngle != 0.f) ini.set(p + "vol.arm_angle", num(s.armAngle));
        if (s.own > 0) ini.set(p + "own_size", num(s.own));
        for (const auto& b : s.base) { char k[16]; snprintf(k, sizeof k, "%08X", b.first); ini.set(p + "base." + k, num(b.second)); }
    }
    if (!ini.save(iniPath(), "# Kerosene Body Shape (Wardrobe > Body Shape): what you set for Jason and Lucia.\n"
                             "# base.* are the character's own body values, read before anything was changed: delete this file to start over.\n"))
        util::log("bodyshape: could not write bodyshape.ini");
}
void touch() {
    failsafe::beforeChange("Body Shape");
    g_dirtySave = true;
    g_saveAt = util::now() + 1.0;
}

bool anyBody(const Shape& s) { for (float v : s.body) if (v != 0) return true; return false; }
float avgFat(const Shape& s) {
    float sum = 0; int n = 0;
    for (int i = 0; i < NC; ++i) if (kControls[i].kind == 1) { sum += s.body[i]; ++n; }
    return n ? sum / float(n) : 0.f;
}
bool anyFace(const Shape& s) {
    for (float v : s.face) if (v != 0) return true;
    for (float v : s.faceFat) if (v != 0) return true;
    return s.autoShape && avgFat(s) > 45.f;
}
float avgMuscle(const Shape& s) {
    float sum = 0; int n = 0;
    for (int i = 0; i < NC; ++i) if (kControls[i].kind == 2) { sum += s.body[i]; ++n; }
    return n ? sum / float(n) : 0.f;
}
inline float smoothT(float t) { return t * (0.55f + 0.45f * t); }
float fatOverflow(const Shape& s) {
    const float f = std::max(0.f, avgFat(s));
    return f > 135.f ? std::min(1.f, (f - 135.f) / 115.f) : 0.f;
}
float naturalFatVol(const Shape& s) {
    const float f = std::max(0.f, avgFat(s));
    if (f <= 35.f) return 0.f;
    if (f <= 135.f) {
        const float t = (f - 35.f) / 100.f;
        return 0.18f * t * t;
    }
    const float t = std::min(1.f, (f - 135.f) / 115.f);
    return 0.18f + 0.82f * t * (0.65f + 0.35f * t);
}
float volOverflow(const Shape& s) {
    const float v = std::max({0.f, s.volWidth - 100.f, s.volDepth - 100.f, s.volLower - 100.f});
    return std::min(1.f, v / 100.f);
}
struct EffVol {
    float widthPct = 100.f;
    float depthPct = 100.f;
    float lowerPct = 100.f;
    float armDeg   = 0.f;
};
EffVol effectiveVolume(const Shape& s, int who) {
    EffVol ev{s.volWidth, s.volDepth, s.volLower, s.armAngle};
    if (s.autoVolume) {
        const float natVol = naturalFatVol(s);
        const float mus = avgMuscle(s);
        const float musVol = mus > 40.f ? std::min(1.f, (mus - 40.f) / 210.f) * 0.14f : 0.f;
        const float lowDrv = std::max({0.f, s.body[13], s.body[17], s.body[19] * 0.85f, s.body[20] * 0.85f});
        const float lowT = lowDrv > 50.f ? std::min(1.f, (lowDrv - 50.f) / 200.f) : 0.f;
        const float autoW  = 1.f + natVol * 0.54f + musVol;
        const float autoD  = 1.f + natVol * 0.50f + musVol * 0.65f;
        const float autoLo = 1.f + natVol * (who == LUCIA ? 0.09f : 0.05f) + lowT * (who == LUCIA ? 0.08f : 0.04f);
        ev.widthPct = std::min(300.f, std::max(100.f, s.volWidth * autoW));
        ev.depthPct = std::min(300.f, std::max(100.f, s.volDepth * autoD));
        ev.lowerPct = std::min(300.f, std::max(100.f, s.volLower * autoLo));
        ev.armDeg   = std::min(55.f, std::max(0.f, std::max(0.f, (ev.widthPct * 0.01f - 1.f) * 65.f) + s.armAngle));
    } else {
        ev.armDeg = std::min(55.f, std::max(0.f, std::max(0.f, (s.volWidth * 0.01f - 1.f) * 65.f) + s.armAngle));
    }
    return ev;
}
bs_garments::ZoneFatLevels zoneFatOf(const Shape& s) {
    bs_garments::ZoneFatLevels zf;
    zf.belly = std::max({0.f, s.body[8], s.body[11] * 0.9f, s.body[10] * 0.6f, s.body[32] * 0.95f}) * 0.01f;
    zf.chest = std::max({0.f, s.body[0], s.body[2], s.body[1] * 0.65f, s.body[5] * 0.55f}) * 0.01f;
    zf.butt  = std::max({0.f, s.body[17], s.body[19], s.body[13] * 0.9f, s.body[15] * 0.6f, s.body[20] * 0.85f, s.body[18] * 0.5f}) * 0.01f;
    zf.arms  = std::max({0.f, s.body[26], s.body[24] * 0.85f, s.body[30] * 0.6f, s.body[27] * 0.5f, s.body[28] * 0.5f, s.body[29] * 0.5f}) * 0.01f;
    zf.vol   = volOverflow(s);
    return zf;
}
struct EffBounce { float breast, butt, belly, thigh, clothSway, arm; };
EffBounce effectiveBounce(const Shape& s, int who) {
    if (!s.autoPhysics) return {s.bounce[0], s.bounce[1], s.belly[0], s.thighBounce, s.clothSway, 0.f};
    auto cl = [](float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); };
    EffBounce eb{};
    if (s.bounce[0] > 0.f) {
        eb.breast = s.bounce[0];
    } else {
        const float bFat = std::max({0.f, s.body[2], s.body[0], avgFat(s) * 0.6f});
        if (who == LUCIA) {
            eb.breast = (bFat > 5.f || anyBody(s)) ? cl(35.f + bFat * 0.55f, 35.f, 160.f) : 0.f;
        } else {
            const float musTone = 1.f - 0.35f * cl((s.body[1] - s.body[0]) / 150.f, 0.f, 1.f);
            eb.breast = bFat > 30.f ? cl((bFat - 30.f) * 0.55f * musTone, 0.f, 130.f) : 0.f;
        }
    }
    if (s.bounce[1] > 0.f) {
        eb.butt = s.bounce[1];
    } else {
        const float btFat = std::max({0.f, s.body[19], s.body[17], s.body[13] * 0.85f});
        eb.butt = btFat > 10.f ? cl(25.f + btFat * 0.55f, 0.f, 160.f) : 0.f;
    }
    if (s.belly[0] > 0.f) {
        eb.belly = s.belly[0];
    } else {
        const float blFat = std::max({0.f, s.body[8], s.body[11] * 0.7f});
        eb.belly = blFat > 20.f ? cl((blFat - 20.f) * 0.65f, 0.f, 140.f) : 0.f;
    }
    if (s.thighBounce > 0.f) {
        eb.thigh = s.thighBounce;
    } else {
        const float thFat = std::max({0.f, s.body[20], avgFat(s) * 0.75f});
        const float baseThigh = thFat > 15.f ? cl((thFat - 15.f) * 0.65f, 0.f, 120.f) : 0.f;
        const float userMax = std::max({s.bounce[0], s.bounce[1], s.belly[0]});
        const float boost = 1.f + 0.35f * cl((userMax - 100.f) / 200.f, 0.f, 1.f);
        eb.thigh = cl(baseThigh * boost, 0.f, 150.f);
    }
    eb.clothSway = s.clothSway;
    const float aFat = std::max(0.f, s.body[26]);
    eb.arm = aFat > 45.f ? cl((aFat - 45.f) * 0.42f, 0.f, 85.f) : 0.f;
    return eb;
}
float effectiveWeightLb(const Shape& s, int who) {
    if (s.weightLb >= 1.f) return s.weightLb;
    if (!anyBody(s) && s.size <= 100.5f && volOverflow(s) <= 0.01f) return 0.f;
    const float base = (who == JASON) ? 175.f : 130.f;
    const float fatAdd = std::max(-45.f, avgFat(s) * (who == JASON ? 1.45f : 1.15f));
    const float muscAdd = std::max(0.f, avgMuscle(s) * 0.45f);
    const float volScale = (s.size * 0.01f) * std::sqrt((s.volWidth * 0.01f) * (s.volDepth * 0.01f));
    return std::min(1000.f, std::max(85.f, (base + fatAdd + muscAdd) * volScale));
}
float autoFitCm(const Shape& s, int grp, bool isLower) {
    if (!s.autoFit || grp < 0 || grp > 6) return 0.f;
    if (grp == 6) {
        if (isLower || s.fit[6] > 0.01f) return 0.f;
        const float shDrv = std::max({s.body[0], s.body[24] * 0.9f, s.body[26] * 0.85f, s.body[1] * 0.60f, s.body[25] * 0.60f});
        if (shDrv <= 45.f) return 0.f;
        const float t = std::min(1.f, std::max(0.f, (shDrv - 45.f) / 205.f));
        return smoothT(t) * (s.autoVolume ? 1.0f : 1.5f);
    }
    const float effOv = std::max(fatOverflow(s), volOverflow(s));
    auto m = [&](int idx) {
        if (idx < 0 || idx >= NC) return 0.f;
        const float t = std::min(1.f, std::max(0.f, (s.body[idx] - 8.f) / 132.f));
        return smoothT(t);
    };
    if (isLower) {
        if (grp == 1) return std::max({m(8), m(11) * 0.9f, effOv * 0.55f}) * (0.85f + 1.25f * effOv);
        if (grp == 2) return std::max({m(17), m(19), m(13) * 0.85f, effOv * 0.65f}) * (0.95f + 1.35f * effOv);
        if (grp == 3) return std::max({m(20), m(21) * 0.4f, effOv * 0.60f}) * (0.90f + 1.25f * effOv);
        return 0.f;
    }
    switch (grp) {
        case 0: return std::max({m(0), m(2) * 0.90f, m(1) * 0.65f, m(5) * 0.45f, m(32) * 0.95f, effOv * 0.75f}) * (1.0f + 1.5f * effOv);
        case 1: return std::max({m(8), m(11), m(32) * 0.95f, m(10) * 0.6f, effOv * 0.85f}) * (1.2f + 1.8f * effOv);
        case 2: return std::max({m(13), m(17), m(19), m(15) * 0.6f, effOv * 0.75f}) * (1.0f + 1.5f * effOv);
        case 3: return std::max({m(20), effOv * 0.55f}) * (1.0f + 1.4f * effOv);
        case 4: return std::max({m(24), m(26) * 0.8f, m(25) * 0.65f, m(27) * 0.65f, m(28) * 0.60f, m(29) * 0.60f, m(30) * 0.55f, m(34) * 0.4f, effOv * 0.75f}) * (1.2f + 1.8f * effOv);
        case 5: return std::max({m(2), m(0) * 0.8f, m(1) * 0.55f, m(5) * 0.55f, m(6) * 0.35f, effOv * 0.60f}) * (1.0f + 1.5f * effOv);
        default: return 0.f;
    }
}
float autoFitDamp(const Shape& s, int grp, bool isLower) {
    if (!s.autoFit || grp < 0 || grp >= 6) return 0.f;
    const float effOv = std::max(fatOverflow(s), volOverflow(s));
    if (effOv <= 0.01f) return 0.f;
    if (isLower) return (grp == 1 || grp == 2) ? 0.25f * effOv : 0.f;
    return grp == 0 ? 0.08f * effOv : 0.f;
}
bool anyFit(const Shape& s) {
    for (float v : s.fit) if (v != 0) return true;
    for (int g = 0; g < 7; ++g)
        if (autoFitCm(s, g, false) > 0.05f || autoFitCm(s, g, true) > 0.05f ||
            autoFitDamp(s, g, false) > 0.01f || autoFitDamp(s, g, true) > 0.01f)
            return true;
    return false;
}
bool anyBounce(const Shape& s) {
    return s.bounce[0] > 0 || s.bounce[1] > 0 || s.belly[0] > 0 || s.thighBounce > 0 ||
           (s.autoPhysics && (s.clothSway > 0.f || anyBody(s)));
}
bool anyStance(const Shape& s) {
    const bool autoVolOn = s.autoVolume && (naturalFatVol(s) > 0.01f || avgMuscle(s) > 40.f ||
        s.body[13] > 50.f || s.body[17] > 50.f || s.body[19] > 50.f || s.body[20] > 50.f);
    return s.volWidth > 100.5f || s.volDepth > 100.5f || s.volLower > 100.5f || s.armAngle > 0.5f ||
           fatOverflow(s) > 0.01f || autoVolOn || s.body[32] > 40.f || s.body[8] > 50.f ||
           (s.autoFit && (s.armsOut > 0.5f || (s.armsAvoidHips && (s.armGap > -10.99f || s.armGapNoMuscle > -10.99f ||
            avgFat(s) > 15.f || s.body[8] > 20.f || s.body[13] > 20.f || s.body[17] > 20.f || s.body[19] > 20.f || s.body[20] > 25.f))));
}
bool anyActive(const Shape& s) {
    return anyBody(s) || s.size > 100.f || s.weightLb > 0.f || anyFace(s) || anyFit(s) || anyBounce(s) || anyStance(s);
}
float faceValue(int i, float pct) { return pct >= 0 ? pct / 100.f * kFace[i].hi : -pct / 100.f * kFace[i].lo; }

// ============================================================================================
//  The game (build 1.0.2.1, MSVC builds only)
// ============================================================================================
bool g_simOn = false;
int g_simWho = LUCIA;
std::string g_why;
std::string g_poseWhy;
int g_state = 0;

#if defined(_WIN32) && defined(_MSC_VER)
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint32_t kEntityFromId = 0x04D9FA40, kSetParam = 0x04F95310;
constexpr uint32_t kBoneIndex = 0x000746E0, kSkelUpdate = 0x04DA4DB0, kSkelPose = 0x04DA5740;
constexpr uint32_t kWorldPos = 0x04FB4F10, kWorldRot = 0x05129280;
constexpr uint32_t kCopyJob = 0x048ADB00, kPoseJob = 0x048AB3F0, kPoseJobRet = 0x048AB43B;
constexpr uint32_t kPauseWeight = 0x037589B0;
constexpr uint32_t kPauseFatLabel = 0x044CC9A0;
constexpr uint32_t kPedPool = 0x0ABB6918;
constexpr uint32_t kType3 = 0x0ABC3B18, kType1 = 0x099A9FE8, kType2 = 0x0A95DF30;
constexpr uint32_t kBodyDof = 0x2DEEFADD;
constexpr size_t kEcsOff = 0x9C;

struct Sig { uint32_t rva; uint8_t n; uint8_t b[24]; };
const Sig kCoreSigs[] = {
    {kEntityFromId, 16, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B}},
    {kSetParam, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58}},
    // the three component types, each where the game reads it: movzx ecx,[type] and the lookup component() / storeOf() copy
    {0x0006D6C5, 20, {0x0F, 0xB6, 0x0D, 0x4C, 0x64, 0xB5, 0x0A, 0x01, 0xC9, 0x48, 0x8D, 0x0C, 0x49, 0x8A, 0x54, 0x08, 0x18, 0x80, 0xFA, 0x1E}},
    {0x0046EF37, 20, {0x0F, 0xB6, 0x0D, 0xAA, 0xB0, 0x53, 0x09, 0x01, 0xC9, 0x48, 0x8D, 0x0C, 0x49, 0x8A, 0x54, 0x08, 0x18, 0x80, 0xFA, 0x1E}},
    {0x00B496BD, 20, {0x0F, 0xB6, 0x0D, 0x6C, 0x48, 0xE1, 0x09, 0x0F, 0xB6, 0x8C, 0x08, 0xC0, 0x00, 0x00, 0x00, 0x48, 0x81, 0xF9, 0xFF, 0x00}},
};
const Sig kPoseSigs[] = {
    {kBoneIndex, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}},
    {kSkelUpdate, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81, 0xD4, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x7E, 0x4A}},
    {kWorldPos, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x50, 0x41, 0x83, 0xF8, 0xFF}},
    {kWorldRot, 16, {0x56, 0x57, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x8C, 0x24, 0x80, 0x00}},
};
const Sig kPoseRoutine = {kSkelPose, 19, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00}};
const Sig kCopyRoutine = {kCopyJob, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}};
const Sig kPoseJobRoutine = {kPoseJob, 15, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x41, 0x40}};
const Sig kSetterRoutine = {kSetParam, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58}};
const Sig kWeightRoutine = {kPauseWeight, 18, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x44, 0x48, 0x8D}};
const Sig kFatLabelRoutine = {kPauseFatLabel, 15, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x28}};

uintptr_t g_base = 0;

bool peek(uintptr_t a, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <class T> bool rd(uintptr_t a, T& v) { return a > 0x10000 && peek(a, &v, sizeof(T)); }
bool readable(uintptr_t a, size_t n) {
    if (a < 0x10000 || !n) return false;
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(a), &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return a + n <= reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
}
bool inImage(uintptr_t a) { return a >= g_base && a < g_base + kImageSize; }
bool sigOk(const Sig& s) {
    uint8_t now[24] = {};
    return g_base && peek(g_base + s.rva, now, s.n) && memcmp(now, s.b, s.n) == 0;
}
bool writeFloat(uintptr_t a, float v) {
    if (!readable(a, 4)) return false;
    __try {
        *reinterpret_cast<volatile float*>(a) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool writeI32(uintptr_t a, int32_t v) {
    if (!readable(a, 4)) return false;
    __try {
        *reinterpret_cast<volatile int32_t*>(a) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool writeU32(uintptr_t a, uint32_t v) {
    if (!readable(a, 4)) return false;
    __try {
        *reinterpret_cast<volatile uint32_t*>(a) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    uint32_t pe = 0, stamp = 0;
    if (!g_base || !rd(g_base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 || !rd(g_base + pe + 8, stamp)) {
        g_why = "the game image can't be read";
        return false;
    }
    if (stamp != KEROSENE_GAME_BUILD) {
        g_why = "needs game build 1.0.2.1";
        return false;
    }
    for (const Sig& s : kCoreSigs)
        if (!sigOk(s)) {
            g_why = "the game's body-shape routines aren't where 1.0.2.1 has them";
            util::log("bodyshape: locked: the bytes at RVA %08X don't match", s.rva);
            return false;
        }
    g_poseWhy.clear();
    for (const Sig& s : kPoseSigs)
        if (!sigOk(s)) {
            g_poseWhy = "the game's skeleton routines aren't where 1.0.2.1 has them";
            util::log("bodyshape: pose features locked: the bytes at RVA %08X don't match", s.rva);
            break;
        }
    g_state = 1;
    util::log("bodyshape: bound (image %llX)%s", (unsigned long long)g_base, g_poseWhy.empty() ? "" : "; pose features off");
    return true;
}

// ---- double-buffered lock-free setter table (no thread_local!) -----------------------------
struct SetterStoreEntry {
    uintptr_t store = 0;
    uint32_t count = 0;
    uint32_t ids[64] = {};
    float vals[64] = {};
};
struct SetterTable {
    SetterStoreEntry stores[16];
};
SetterTable g_setterBuf[2];
std::atomic<int> g_setterIdx{0};
std::atomic<DWORD> g_selfWriteTid{0};
std::atomic<bool> g_coreFault{false};

void publishSetterTable(const SetterTable& tbl) {
    const int nxt = (g_setterIdx.load(std::memory_order_relaxed) + 1) & 1;
    g_setterBuf[nxt] = tbl;
    g_setterIdx.store(nxt, std::memory_order_release);
}
void clearSetterTable() {
    SetterTable empty{};
    publishSetterTable(empty);
}

// ---- body controls -------------------------------------------------------------------------
uintptr_t guardedEntity(uint32_t id) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uint32_t)>(g_base + kEntityFromId)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_coreFault = true;
        return 0;
    }
}
bool guardedSet(uintptr_t store, uint32_t id, float v) {
    const DWORD me = GetCurrentThreadId();
    g_selfWriteTid.store(me, std::memory_order_release);
    bool ok = false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, uint32_t, float, uint64_t)>(g_base + kSetParam)(store, id, v, 0);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_coreFault = true;
        ok = false;
    }
    g_selfWriteTid.store(0, std::memory_order_release);
    return ok;
}
uintptr_t component(uintptr_t obj, size_t type) {
    for (int k = 0; k < 6; ++k) {
        uint8_t s = 0;
        if (!rd(obj + 0x18 + type * 6 + k, s)) return 0;
        if (s != 0x1E) {
            uintptr_t v = 0;
            return rd(obj + 0xA0 + size_t(s) * 8, v) ? v : 0;
        }
    }
    return 0;
}
uintptr_t storeOf(uintptr_t ped) {
    uint32_t ecs = 0;
    if (!ped || !rd(ped + kEcsOff, ecs) || !ecs) return 0;
    const uintptr_t ent = guardedEntity(ecs);
    uint8_t t3 = 0, t1 = 0, t2 = 0;
    if (!ent || !rd(g_base + kType3, t3) || !rd(g_base + kType1, t1) || !rd(g_base + kType2, t2)) return 0;
    const uintptr_t x = component(ent, t3);
    uintptr_t obj = 0, c = 0, s = 0;
    if (!x || !rd(x + 8, obj) || !obj) return 0;
    const uintptr_t a = component(obj, t1);
    uint8_t i = 0xFF;
    if (!a || !rd(a + 0x18, c) || !c || !rd(c + 0xC0 + t2, i) || i == 0xFF || !rd(c + 0x10 + size_t(i) * 8, s)) return 0;
    return s;
}
struct Dof { uint32_t id; float value; bool has; };
void dofsOf(uintptr_t s, std::vector<Dof>& out) {
    out.clear();
    uintptr_t list = 0, frame = 0;
    uint32_t n = 0;
    if (!s || !rd(s + 0x20, list) || !rd(s + 0x50, n) || n == 0 || n > 50000) return;
    rd(s + 0x68, frame);
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t id = 0, ty = 0;
        uint16_t slot = 0;
        if (!rd(list + k * 12, id) || !rd(list + k * 12 + 4, ty) || !rd(list + k * 12 + 0xA, slot)) break;
        if (ty != kBodyDof) continue;
        Dof d{id, 0.f, false};
        if (frame) d.has = rd(frame + size_t(slot) * 4, d.value) && std::isfinite(d.value);
        out.push_back(d);
    }
}

// ---- size ----------------------------------------------------------------------------------
bool sizeSet(uintptr_t ped, float want, float* old = nullptr) {
    float pm[16];
    if (!ped || !peek(ped + 0x40, pm, sizeof pm)) return false;
    uintptr_t oa = 0, ob = 0;
    rd(ped + 0x28, oa);
    rd(ped + 0x38, ob);
    const uintptr_t mats[4] = {ped + 0x40, oa > 0x10000 ? oa + 0x160 : 0, oa > 0x10000 ? oa + 0x1E0 : 0, ob > 0x10000 ? ob + 0x50 : 0};
    bool wrote = false;
    for (int k = 0; k < 4; ++k) {
        float m[16];
        if (!mats[k] || !readable(mats[k], sizeof m) || !peek(mats[k], m, sizeof m)) continue;
        const float w1 = m[7], w2 = m[11];
        if (!std::isfinite(w1) || !std::isfinite(w2) || std::fabs(w1) > 2.0f || std::fabs(w2) > 2.0f || std::fabs(w1 - w2) > 1e-5f) continue;
        if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 1.f) continue;
        if (k == 0 && old) *old = w1;
        if (std::fabs(w1 - want) < 1e-5f) continue;
        if (writeFloat(mats[k] + 0x1C, want) && writeFloat(mats[k] + 0x2C, want)) wrote = true;
    }
    return wrote;
}
float sizeNow(uintptr_t ped) {
    float m[16];
    if (!ped || !peek(ped + 0x40, m, sizeof m) || !std::isfinite(m[7]) || std::fabs(m[7]) > 2.0f || std::fabs(m[7] - m[11]) > 1e-5f) return 0.f;
    return 1.f + m[7];
}

// ============================================================================================
//  6 Persistent-Stub Hooks (H_POSE, H_COPY, H_POSEJOB, H_SETTER, H_WEIGHT, H_FATLABEL)
// ============================================================================================
constexpr uint64_t kPoseMagic     = 0x3145534F504F524Bull;  // "KROPOSE1"
constexpr uint64_t kCopyMagic     = 0x3259504F434F524Bull;  // "KROCOPY2"
constexpr uint64_t kPoseJobMagic  = 0x33424F4A504F524Bull;  // "KROPJOB3"
constexpr uint64_t kSetterMagic   = 0x34545445534F524Bull;  // "KROSETT4"
constexpr uint64_t kWeightMagic   = 0x35544748574F524Bull;  // "KROWGHT5"
constexpr uint64_t kFatLabelMagic = 0x364C424C464F524Bull;  // "KROFLBL6"

struct Hook {
    uint64_t magic;
    uint64_t target;
    void* volatile cb;
    volatile LONG busy;
    uint32_t installed;
    uint8_t saved[24];
    uint64_t tramp;
    RUNTIME_FUNCTION rf;
    uint8_t unwind[12];
    uint8_t stub[0x60];
    uint8_t trampCode[0x40];
};
enum { H_POSE, H_COPY, H_POSEJOB, H_SETTER, H_WEIGHT, H_FATLABEL, H_COUNT };
struct HookSite { const char* what; const char* env; uint64_t magic; const Sig* sig; bool tailDetour; Hook* h; };
HookSite g_sites[H_COUNT] = {
    {"pose",      "KEROSENE_POSE_HOOK",    kPoseMagic,     &kPoseRoutine,     false, nullptr},
    {"copy job",  "KEROSENE_COPY_HOOK",    kCopyMagic,     &kCopyRoutine,     false, nullptr},
    {"pose job",  "KEROSENE_POSEJOB_HOOK", kPoseJobMagic,  &kPoseJobRoutine,  false, nullptr},
    {"setter",    "KEROSENE_SETTER_HOOK",  kSetterMagic,   &kSetterRoutine,   true,  nullptr},
    {"weight",    "KEROSENE_WEIGHT_HOOK",  kWeightMagic,   &kWeightRoutine,   true,  nullptr},
    {"fat label", "KEROSENE_FATLBL_HOOK",  kFatLabelMagic, &kFatLabelRoutine, true,  nullptr},
};

void emit(uint8_t*& p, std::initializer_list<uint8_t> b) { for (uint8_t x : b) *p++ = x; }
void rel32(uint8_t*& p, const volatile void* target) {
    const int32_t r = int32_t(reinterpret_cast<intptr_t>(const_cast<void*>(target)) - reinterpret_cast<intptr_t>(p + 4));
    memcpy(p, &r, 4);
    p += 4;
}

void buildPostHook(Hook* h, uintptr_t target, size_t patch, uint64_t magic) {
    memset(h, 0, sizeof *h);
    h->magic = magic;
    h->target = target;
    memcpy(h->saved, reinterpret_cast<const void*>(target), patch);
    uint8_t* t = h->trampCode;
    memcpy(t, h->saved, patch);
    t += patch;
    emit(t, {0xFF, 0x25, 0, 0, 0, 0});
    const uint64_t back = target + patch;
    memcpy(t, &back, 8);
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);
    uint8_t* p = h->stub;
    emit(p, {0x53, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCB});
    emit(p, {0xFF, 0x15});
    rel32(p, &h->tramp);
    emit(p, {0x48, 0x89, 0xC6, 0xF0, 0xFF, 0x05});
    rel32(p, &h->busy);
    emit(p, {0x48, 0x8B, 0x05});
    rel32(p, &h->cb);
    emit(p, {0x48, 0x85, 0xC0, 0x74, 0x05, 0x48, 0x89, 0xD9, 0xFF, 0xD0});
    emit(p, {0xF0, 0xFF, 0x0D});
    rel32(p, &h->busy);
    emit(p, {0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x28, 0x5E, 0x5B, 0xC3});
    const uint8_t uw[12] = {0x01, 0x06, 0x03, 0x00, 0x06, 0x42, 0x02, 0x60, 0x01, 0x30, 0x00, 0x00};
    memcpy(h->unwind, uw, sizeof uw);
    const auto base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(h->unwind) - base);
}

// Transparent tail-jmp stub: preserves rcx, rdx, r8, r9, xmm0..xmm3 and stack layout 100%.
void buildTailDetourHook(Hook* h, uintptr_t target, size_t patch, uint64_t magic) {
    memset(h, 0, sizeof *h);
    h->magic = magic;
    h->target = target;
    memcpy(h->saved, reinterpret_cast<const void*>(target), patch);
    uint8_t* t = h->trampCode;
    memcpy(t, h->saved, patch);
    t += patch;
    emit(t, {0xFF, 0x25, 0, 0, 0, 0});
    const uint64_t back = target + patch;
    memcpy(t, &back, 8);
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);
    uint8_t* p = h->stub;
    // mov rax, [rip + &h->cb]
    emit(p, {0x48, 0x8B, 0x05});
    rel32(p, &h->cb);
    // test rax, rax; jz +2; jmp rax
    emit(p, {0x48, 0x85, 0xC0, 0x74, 0x02, 0xFF, 0xE0});
    // jmp [rip + &h->tramp]
    emit(p, {0xFF, 0x25});
    rel32(p, &h->tramp);
    // Leaf stub (no stack mods), register minimal empty unwind entry
    const uint8_t uw[4] = {0x01, 0x00, 0x00, 0x00};
    memcpy(h->unwind, uw, sizeof uw);
    const auto base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(h->unwind) - base);
}

void buildTailDetourChainHook(Hook* h, uintptr_t target, uintptr_t nextTarget, uint64_t magic) {
    memset(h, 0, sizeof *h);
    h->magic = magic;
    h->target = target;
    h->tramp = nextTarget;
    uint8_t* p = h->stub;
    emit(p, {0x48, 0x8B, 0x05});
    rel32(p, &h->cb);
    emit(p, {0x48, 0x85, 0xC0, 0x74, 0x02, 0xFF, 0xE0});
    emit(p, {0xFF, 0x25});
    rel32(p, &h->tramp);
    const uint8_t uw[4] = {0x01, 0x00, 0x00, 0x00};
    memcpy(h->unwind, uw, sizeof uw);
    const auto base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(h->unwind) - base);
}
std::string hexPrefix(uintptr_t addr, size_t n) {
    std::vector<uint8_t> b(n, 0);
    if (!peek(addr, b.data(), n)) return "<unreadable>";
    std::string out;
    out.reserve(n * 3);
    for (size_t i = 0; i < n; ++i) {
        char tmp[4];
        snprintf(tmp, sizeof tmp, "%s%02X", i ? " " : "", b[i]);
        out += tmp;
    }
    return out;
}

int patchCode(uintptr_t target, const uint8_t* bytes, size_t n, size_t guard) {
    HANDLE th[1024];
    char held[1024] = {};
    int count = 0;
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te))
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && count < 1024)
                if (HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID)) th[count++] = h;
        } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    int result = 0;
    for (int i = 0; i < count; ++i) held[i] = SuspendThread(th[i]) != DWORD(-1);
    for (int i = 0; i < count && result == 0; ++i) {
        if (!held[i]) continue;
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(th[i], &c) && c.Rip >= target && c.Rip < target + guard) result = -2;
    }
    if (result == 0) {
        DWORD old = 0;
        if (VirtualProtect(reinterpret_cast<void*>(target), n, PAGE_EXECUTE_READWRITE, &old)) {
            memcpy(reinterpret_cast<void*>(target), bytes, n);
            VirtualProtect(reinterpret_cast<void*>(target), n, old, &old);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), n);
            result = 1;
        } else
            result = -3;
    }
    for (int i = 0; i < count; ++i) {
        if (held[i]) ResumeThread(th[i]);
        CloseHandle(th[i]);
    }
    return result == 1 ? count : result;
}
Hook* findHook(const HookSite& s) {
    char v[40] = {};
    if (!GetEnvironmentVariableA(s.env, v, sizeof v)) return nullptr;
    const auto a = uintptr_t(_strtoui64(v, nullptr, 16));
    Hook probe{};
    if (a < 0x10000 || !readable(a, sizeof(Hook)) || !peek(a, &probe, sizeof probe) || probe.magic != s.magic || probe.target != g_base + s.sig->rva)
        return nullptr;
    return reinterpret_cast<Hook*>(a);
}
void jumpBytes(const Hook* h, uint8_t* out, size_t n) {
    memset(out, 0x90, n);
    out[0] = 0xFF, out[1] = 0x25;
    out[2] = out[3] = out[4] = out[5] = 0;
    const uint64_t to = reinterpret_cast<uint64_t>(h->stub);
    memcpy(out + 6, &to, 8);
}
std::string installHook(int which) {
    HookSite& s = g_sites[which];
    if (!s.h) s.h = findHook(s);
    const uintptr_t target = g_base + s.sig->rva;
    if (s.h && s.h->installed) {
        uint8_t want[24], now[24] = {};
        jumpBytes(s.h, want, 14);
        // Ours, or ours under a 5-byte jump: ViceHook's bone calls hook this routine too, on top (0.15.0, poseHookFirst).
        if (peek(target, now, 14) && (now[0] == 0xE9 || memcmp(now, want, 5) == 0) && memcmp(now + 5, want + 5, 9) == 0) return "";
        return std::string("the game's ") + s.what + " routine was changed by something else";
    }
    bool chained = false;
    uintptr_t nextTarget = 0;
    size_t patchLen = s.sig->n;
    if (!sigOk(*s.sig)) {
        uint8_t now[16] = {};
        if (s.tailDetour && s.sig->n >= 14 && peek(target, now, 14) &&
            now[0] == 0xFF && now[1] == 0x25 && now[2] == 0 && now[3] == 0 && now[4] == 0 && now[5] == 0) {
            memcpy(&nextTarget, now + 6, 8);
            if (nextTarget > 0x10000 && readable(nextTarget, 16)) {
                chained = true;
                patchLen = 14;
            }
        }
        if (!chained)
            return std::string("already hooked/changed (bytes: ") + hexPrefix(target, 16) + ")";
    }
    if (!s.h) {
        auto* h = static_cast<Hook*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!h) return "no memory for the stub";
        if (chained) buildTailDetourChainHook(h, target, nextTarget, s.magic);
        else if (s.tailDetour) buildTailDetourHook(h, target, s.sig->n, s.magic);
        else buildPostHook(h, target, s.sig->n, s.magic);
        FlushInstructionCache(GetCurrentProcess(), h, 0x1000);
        if (!RtlAddFunctionTable(&h->rf, 1, reinterpret_cast<DWORD64>(h)))
            util::log("bodyshape: %s stub unwind data not registered (continuing)", s.what);
        char v[40];
        snprintf(v, sizeof v, "%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
        SetEnvironmentVariableA(s.env, v);
        s.h = h;
    }
    uint8_t jmp[24];
    jumpBytes(s.h, jmp, patchLen);
    int r = -2;
    for (int tries = 0; tries < 20 && r == -2; ++tries) r = patchCode(target, jmp, patchLen, patchLen);
    if (r < 0) return r == -1 ? "could not list threads" : r == -2 ? "a thread stayed inside the routine" : "code protect failed";
    s.h->installed = 1;
    if (chained)
        util::log("bodyshape: %s hook chained at %p -> %p (stub %p, %d threads held)", s.what, reinterpret_cast<void*>(target), reinterpret_cast<void*>(nextTarget), static_cast<void*>(s.h->stub), r);
    else
        util::log("bodyshape: %s hook in place at %p (stub %p, %d threads held)", s.what, reinterpret_cast<void*>(target), static_cast<void*>(s.h->stub), r);
    return "";
}
void attach(int which, void* fn) {
    Hook* h = g_sites[which].h;
    if (h && h->installed) InterlockedExchangePointer(&h->cb, fn);
}

// Forward declarations of callbacks/detours
void poseCallback(uintptr_t);
void copyJobCallback(uintptr_t);
void poseJobCallback(uintptr_t);
void setterDetour(uintptr_t store, uint32_t id, float val, uint64_t r9);
uint64_t weightDetour(uintptr_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9);
uint64_t fatLabelDetour(uintptr_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9);

void detachAll(bool wait) {
    void* mine[H_COUNT] = {
        reinterpret_cast<void*>(&poseCallback),
        reinterpret_cast<void*>(&copyJobCallback),
        reinterpret_cast<void*>(&poseJobCallback),
        reinterpret_cast<void*>(&setterDetour),
        reinterpret_cast<void*>(&weightDetour),
        reinterpret_cast<void*>(&fatLabelDetour),
    };
    for (int i = 0; i < H_COUNT; ++i) {
        HookSite& s = g_sites[i];
        if (!s.h) s.h = findHook(s);
        if (s.h) InterlockedCompareExchangePointer(&s.h->cb, nullptr, mine[i]);
    }
    if (!wait) return;
    for (HookSite& s : g_sites)
        if (s.h)
            for (int i = 0; i < 2000 && s.h->busy > 0; ++i) Sleep(1);
}

// ---- H_SETTER detour -----------------------------------------------------------------------
void setterDetour(uintptr_t store, uint32_t id, float val, uint64_t r9) {
    Hook* h = g_sites[H_SETTER].h;
    if (!h) return;
    InterlockedIncrement(&h->busy);
    float outVal = val;
    if (store && GetCurrentThreadId() != g_selfWriteTid.load(std::memory_order_acquire)) {
        const int idx = g_setterIdx.load(std::memory_order_acquire) & 1;
        const SetterTable& tbl = g_setterBuf[idx];
        for (int i = 0; i < 16; ++i) {
            if (tbl.stores[i].store != store) continue;
            const uint32_t cnt = std::min<uint32_t>(tbl.stores[i].count, 64u);
            for (uint32_t j = 0; j < cnt; ++j) {
                if (tbl.stores[i].ids[j] == id) {
                    outVal = tbl.stores[i].vals[j];
                    break;
                }
            }
            break;
        }
    }
    using SetFn = void (*)(uintptr_t, uint32_t, float, uint64_t);
    __try {
        reinterpret_cast<SetFn>(h->tramp)(store, id, outVal, r9);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_coreFault = true;
    }
    InterlockedDecrement(&h->busy);
}

// ---- H_WEIGHT detour (verified chain from HeavyWeight 0x180034ff0) -------------------------
std::atomic<float> g_weightLb[2] = {{0.f}, {0.f}};  // [JASON=0, LUCIA=1]
std::atomic<int> g_lastWeightWho{-1};
std::atomic<int> g_whoAtomic{-1};
std::atomic<int> g_fatTier[2] = {{-1}, {-1}};  // [JASON=0, LUCIA=1], -1 = unmodified
uintptr_t pauseWeightPtr(uintptr_t rcx, int32_t* outOrig, int* outWho) {
    uintptr_t a = 0, b = 0, c = 0, d = 0;
    uint32_t sig1 = 0, sig2 = 0, sig3 = 0;
    int32_t w = 0;
    if (!rd(rcx, a) || !rd(a + 0x08, sig1) || sig1 != 0xF180DAF4u) return 0;
    if (!rd(a + 0x10, b) || !rd(b + 0x08, sig2) || sig2 != 1u) return 0;
    if (!rd(b + 0x28, c) || !rd(c, d) || !rd(d + 0x1C, sig3) || sig3 != 0x8000000Bu) return 0;
    const uintptr_t wAddr = c + 0x08;
    if (!rd(wAddr, w) || w < 100 || w > 290) return 0;
    *outOrig = w;
    *outWho = (w < 165) ? LUCIA : JASON;
    return wAddr;
}
uint64_t weightDetour(uintptr_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    Hook* h = g_sites[H_WEIGHT].h;
    if (!h) return 0;
    InterlockedIncrement(&h->busy);
    int32_t orig = 0;
    int who = -1;
    uintptr_t wAddr = 0;
    bool swapped = false;
    __try {
        wAddr = pauseWeightPtr(rcx, &orig, &who);
        if (wAddr && (who == JASON || who == LUCIA)) {
            g_lastWeightWho.store(who, std::memory_order_relaxed);
            const float wantLb = g_weightLb[who].load(std::memory_order_relaxed);
            if (wantLb >= 1.f && wantLb <= 1000.f) {
                const int32_t iw = int32_t(lroundf(wantLb));
                if (writeI32(wAddr, iw)) swapped = true;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        swapped = false;
    }
    uint64_t ret = 0;
    using WeightFn = uint64_t (*)(uintptr_t, uint64_t, uint64_t, uint64_t);
    __try {
        ret = reinterpret_cast<WeightFn>(h->tramp)(rcx, rdx, r8, r9);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ret = 0;
    }
    if (swapped && wAddr) writeI32(wAddr, orig);
    InterlockedDecrement(&h->busy);
    return ret;
}

// ---- H_FATLABEL detour + PE .text scanner (verified HeavyWeight 0x180019fd0 / 0x18002e560) -
constexpr uint32_t kFatLabelHash[2] = {0xFDBAFF06u, 0x0EDC8CBEu};  // [JASON=0, LUCIA=1]
struct TextEntry { uintptr_t vtable; const char* str; };
struct TextTable {
    bool tried = false;
    bool ok = false;
    uintptr_t textObj = 0;
    uintptr_t textVtable = 0;
    void (*lockFn)(uintptr_t) = nullptr;
    void (*unlockFn)(uintptr_t) = nullptr;
    TextEntry* (*lookupFn)(uint64_t*, uint32_t, uint8_t, uint32_t) = nullptr;
    char* tierPage = nullptr;
    TextEntry* origEntry[2] = {nullptr, nullptr};
    const char* origStr[2] = {nullptr, nullptr};
    bool swapped[2] = {false, false};
} g_text;

bool parsePat(const char* pat, std::vector<int>& out) {
    out.clear();
    const char* p = pat;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        if (p[0] == '?' && p[1] == '?') { out.push_back(-1); p += 2; continue; }
        char* end = nullptr;
        const unsigned long v = strtoul(p, &end, 16);
        if (end == p || v > 0xFF) return false;
        out.push_back(int(v));
        p = end;
    }
    return !out.empty();
}
uintptr_t findPattern(uintptr_t start, size_t len, const char* pat) {
    std::vector<int> bytes;
    if (!parsePat(pat, bytes) || bytes.size() > len) return 0;
    const uint8_t* base = reinterpret_cast<const uint8_t*>(start);
    const size_t n = bytes.size();
    const size_t last = len - n;
    const int first = bytes[0];
    for (size_t i = 0; i <= last; ++i) {
        if (first >= 0 && base[i] != uint8_t(first)) continue;
        bool ok = true;
        for (size_t j = 1; j < n; ++j) {
            if (bytes[j] >= 0 && base[i + j] != uint8_t(bytes[j])) { ok = false; break; }
        }
        if (ok) return start + i;
    }
    return 0;
}
bool matchMasked(uintptr_t addr, const char* pat) {
    std::vector<int> bytes;
    if (!parsePat(pat, bytes) || !readable(addr, bytes.size())) return false;
    std::vector<uint8_t> buf(bytes.size());
    if (!peek(addr, buf.data(), buf.size())) return false;
    for (size_t i = 0; i < bytes.size(); ++i)
        if (bytes[i] >= 0 && buf[i] != uint8_t(bytes[i])) return false;
    return true;
}
uintptr_t ripTarget(uintptr_t dispAddr) {
    int32_t rel = 0;
    if (!rd(dispAddr, rel)) return 0;
    return dispAddr + 4 + intptr_t(rel);
}
bool initTextTable() {
    if (g_text.tried) return g_text.ok;
    g_text.tried = true;
    if (!g_base) return false;
    IMAGE_DOS_HEADER dos{};
    if (!peek(g_base, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) {
        util::log("bodyshape: text table init skipped (bad DOS header)");
        return false;
    }
    IMAGE_NT_HEADERS64 nt{};
    if (!peek(g_base + size_t(dos.e_lfanew), &nt, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE) {
        util::log("bodyshape: text table init skipped (bad NT header)");
        return false;
    }
    uintptr_t textStart = 0;
    size_t textSize = 0;
    const uintptr_t secBase = g_base + size_t(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!peek(secBase + size_t(i) * sizeof(sec), &sec, sizeof sec)) break;
        if (memcmp(sec.Name, ".text", 5) == 0) {
            textStart = g_base + sec.VirtualAddress;
            textSize = std::min<size_t>(sec.Misc.VirtualSize, kImageSize - std::min<size_t>(sec.VirtualAddress, kImageSize));
            break;
        }
    }
    if (!textStart || textSize < 0x1000) {
        util::log("bodyshape: text table init skipped (.text section missing)");
        return false;
    }
    const char* pat1 = "56 57 53 48 83 EC 30 48 8D 3D ?? ?? ?? ?? 89 CE 48 89 F9 E8 ?? ?? ?? ?? 48 B8 00 00 00 00 FF FF FF FF";
    const char* pat2 = "48 8B 41 08 C5 F8 57 C0 49 89 40 18 C4 C1 78 11 00 66 41 C7 40 10 00 00 48 83 79 08 00 0F 95 C0 C3";
    const uintptr_t m1 = findPattern(textStart, textSize, pat1);
    const uintptr_t m2 = findPattern(textStart, textSize, pat2);
    if (!m1 || !m2) {
        util::log("bodyshape: text table init skipped (pattern m1=%p m2=%p)", reinterpret_cast<void*>(m1), reinterpret_cast<void*>(m2));
        return false;
    }
    const uintptr_t textObj = ripTarget(m1 + 0x0A);
    const uintptr_t lockAddr = ripTarget(m1 + 0x14);
    const uintptr_t lookupWrapAddr = ripTarget(m1 + 0x30);
    const uintptr_t unlockAddr = ripTarget(m1 + 0x3E);
    const uintptr_t lookupAddr = inImage(lookupWrapAddr) ? ripTarget(lookupWrapAddr + 0x0D) : 0;
    if (!inImage(textObj) || !inImage(lockAddr) || !inImage(lookupWrapAddr) || !inImage(unlockAddr) || !inImage(lookupAddr)) {
        util::log("bodyshape: text table init skipped (RIP target out of image)");
        return false;
    }
    if (!matchMasked(lockAddr, "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48")) {
        util::log("bodyshape: text table init skipped (lock prologue mismatch at %p: %s)", reinterpret_cast<void*>(lockAddr), hexPrefix(lockAddr, 8).c_str());
        return false;
    }
    if (!matchMasked(lookupWrapAddr, "56 57 53 48 83 EC 40 45 31 C9 31 F6 E8 ?? ?? ?? ??")) {
        util::log("bodyshape: text table init skipped (wrap prologue mismatch at %p: %s)", reinterpret_cast<void*>(lookupWrapAddr), hexPrefix(lookupWrapAddr, 8).c_str());
        return false;
    }
    if (!matchMasked(unlockAddr, "48 8B 01 FF 49 10 75 ?? 49 B8 00 00 00 00 FF FF")) {
        util::log("bodyshape: text table init skipped (unlock prologue mismatch at %p: %s)", reinterpret_cast<void*>(unlockAddr), hexPrefix(unlockAddr, 8).c_str());
        return false;
    }
    // We only CALL lookupFn (never patch it), so accept an already-hooked prologue (e.g. VISE text lookup hook).
    const bool lookupOrig = matchMasked(lookupAddr, "41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 78 C5 F9 7F 74 24 60");
    uint8_t lb[2] = {};
    const bool lookupHooked = !lookupOrig && peek(lookupAddr, lb, 2) && (lb[0] == 0xE9 || (lb[0] == 0xFF && lb[1] == 0x25));
    if (!lookupOrig && !lookupHooked) {
        util::log("bodyshape: text table init skipped (lookup prologue mismatch at %p: %s)", reinterpret_cast<void*>(lookupAddr), hexPrefix(lookupAddr, 8).c_str());
        return false;
    }
    char* page = static_cast<char*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!page) {
        util::log("bodyshape: text table init skipped (VirtualAlloc failed)");
        return false;
    }
    memset(page, 0, 0x1000);
    for (int i = 0; i < 14; ++i) {
        strncpy_s(page + size_t(i) * 32, 32, bs_garments::kFatTierLabels[i], _TRUNCATE);
    }
    g_text.textObj = textObj;
    g_text.textVtable = m2;
    g_text.lockFn = reinterpret_cast<void (*)(uintptr_t)>(lockAddr);
    g_text.unlockFn = reinterpret_cast<void (*)(uintptr_t)>(unlockAddr);
    g_text.lookupFn = reinterpret_cast<TextEntry* (*)(uint64_t*, uint32_t, uint8_t, uint32_t)>(lookupAddr);
    g_text.tierPage = page;
    g_text.ok = true;
    util::log("bodyshape: text table ready (obj=%p vt=%p lock=%p lookup=%p%s unlock=%p)",
              reinterpret_cast<void*>(textObj), reinterpret_cast<void*>(m2),
              reinterpret_cast<void*>(lockAddr), reinterpret_cast<void*>(lookupAddr),
              lookupHooked ? " (hooked)" : "",
              reinterpret_cast<void*>(unlockAddr));
    return true;
}
bool isInTierPage(const char* p) {
    return g_text.tierPage && p >= g_text.tierPage && p < g_text.tierPage + 14 * 32;
}
void applyFatLabel(int who, int tier) {
    if (!g_text.ok || (who != JASON && who != LUCIA) || tier < 0 || tier >= 14) return;
    __try {
        g_text.lockFn(g_text.textObj);
        uint64_t handle = 0xFFFFFFFF00000000ull;
        TextEntry* e = g_text.lookupFn(&handle, kFatLabelHash[who], uint8_t(1), uint32_t(0));
        if (e && readable(reinterpret_cast<uintptr_t>(e), sizeof(TextEntry))) {
            uintptr_t vt8 = 0;
            if (e->vtable && rd(e->vtable + 8, vt8) && vt8 == g_text.textVtable && e->str) {
                if (!isInTierPage(e->str)) {
                    g_text.origEntry[who] = e;
                    g_text.origStr[who] = e->str;
                }
                e->str = g_text.tierPage + size_t(tier) * 32;
                g_text.swapped[who] = true;
            }
        }
        g_text.unlockFn(g_text.textObj);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
void restoreFatLabel(int who) {
    if (!g_text.ok || (who != JASON && who != LUCIA) || !g_text.swapped[who]) return;
    __try {
        g_text.lockFn(g_text.textObj);
        TextEntry* e = g_text.origEntry[who];
        if (e && g_text.origStr[who] && readable(reinterpret_cast<uintptr_t>(e), sizeof(TextEntry))) {
            uintptr_t vt8 = 0;
            if (e->vtable && rd(e->vtable + 8, vt8) && vt8 == g_text.textVtable)
                e->str = g_text.origStr[who];
        }
        g_text.unlockFn(g_text.textObj);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_text.swapped[who] = false;
}
void restoreFatLabels() {
    restoreFatLabel(JASON);
    restoreFatLabel(LUCIA);
}
uint64_t fatLabelDetour(uintptr_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    Hook* h = g_sites[H_FATLABEL].h;
    if (!h) return 0;
    InterlockedIncrement(&h->busy);
    __try {
        uintptr_t p1 = 0, p2 = 0;
        uint32_t sig = 0;
        if (g_text.ok && rd(rcx, p1) && rd(p1, p2) && rd(p2 - 0x10, sig) && sig == 0x453BA79Du) {
            int who = g_lastWeightWho.load(std::memory_order_relaxed);
            if (who != JASON && who != LUCIA) who = g_whoAtomic.load(std::memory_order_relaxed);
            if (who == JASON || who == LUCIA) {
                const int tier = g_fatTier[who].load(std::memory_order_relaxed);
                if (tier >= 0 && tier < 14) {
                    applyFatLabel(who, tier);
                    writeU32(p2, kFatLabelHash[who]);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    uint64_t ret = 0;
    using FatLabelFn = uint64_t (*)(uintptr_t, uint64_t, uint64_t, uint64_t);
    __try {
        ret = reinterpret_cast<FatLabelFn>(h->tramp)(rcx, rdx, r8, r9);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ret = 0;
    }
    InterlockedDecrement(&h->busy);
    return ret;
}

// ============================================================================================
//  Skeleton, Math & Sub-Skeleton Inspection Helpers
// ============================================================================================
struct Skel {
    uintptr_t obj = 0, buf = 0;
    int n = 0;
    uint32_t count = 0, n0 = 0;
    uintptr_t slotTab() const { return buf + size_t(2 * n + 1) * 48; }
};
uintptr_t guardedGetter(uintptr_t fn, uintptr_t ctx) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uintptr_t)>(fn)(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
bool openSkel(uintptr_t ped, Skel& s) {
    s = {};
    uintptr_t vt = 0, fn = 0;
    if (!ped || !rd(ped, vt) || !inImage(vt) || !rd(vt + 0xA8, fn) || !inImage(fn)) return false;
    const uintptr_t obj = guardedGetter(fn, ped);
    int32_t n = 0;
    uint32_t p = 0;
    if (obj < 0x10000 || !rd(obj, s.buf) || !rd(obj + 0x14, p) || !rd(obj + 0x1D0, s.n0) || !rd(obj + 0x1D4, s.count) || !rd(obj + 0x1D8, n)) return false;
    if (n <= 0 || n > 2048 || s.count == 0 || s.count > 4096 || p == 0 || p > 48 || s.n0 > s.count) return false;
    s.n = n;
    if (!readable(s.buf, size_t(2 * n + 1) * 48 + size_t(s.count) * 4)) return false;
    s.obj = obj;
    return true;
}
// Verified FNV-1a 64-bit sub-skeleton layout hash (HeavyWeight 0x180024898..0x1800248e8)
uint64_t computeSubHash(uintptr_t skel) {
    uint32_t subCount = 0;
    if (!rd(skel + 0x14, subCount) || subCount > 48) return 0;
    uint64_t h = uint64_t(subCount) ^ 0x14650fb0739d0383ull;
    for (uint32_t i = 0; i < subCount; ++i) {
        uint64_t sd = 0;
        if (!rd(skel + 0x18 + size_t(i) * 8, sd)) return 0;
        h ^= sd;
        h *= 0x100000001b3ull;
    }
    return h;
}
int boneIndex(uintptr_t skel, const char* name) {
    int ix = -1;
    const uint32_t id = util::joaat(name);
    __try {
        if (!reinterpret_cast<bool (*)(uintptr_t, uint32_t, int*)>(g_base + kBoneIndex)(skel, id, &ix)) ix = -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ix = -1;
    }
    return ix;
}
int slotOf(const Skel& s, int bone) {
    int16_t slot = -1;
    if (bone < 0 || bone >= int(s.count) || !rd(s.slotTab() + size_t(bone) * 2, slot) || slot < 0 || slot >= s.n) return -1;
    return slot;
}
int parentOf(const Skel& s, int bone) {
    int16_t parent = -1;
    if (bone < 0) return -1;
    if (bone < int(s.n0)) {
        uintptr_t sd = 0, par0 = 0;
        if (rd(s.obj + 0x18, sd) && sd > 0x10000 && rd(sd + 0x40, par0) && par0 > 0x10000) rd(par0 + size_t(bone) * 2, parent);
    } else {
        uintptr_t par1 = 0;
        if (rd(s.obj + 0x198, par1) && par1 > 0x10000) rd(par1 + size_t(bone - s.n0) * 2, parent);
    }
    return parent;
}
struct alignas(16) V4 { float x = 0, y = 0, z = 0, w = 0; };
bool worldPos(uintptr_t skel, int bone, float* o) {
    V4 v;
    if (bone < 0) return false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, V4*, int)>(g_base + kWorldPos)(skel, &v, bone);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z)) return false;
    o[0] = v.x, o[1] = v.y, o[2] = v.z;
    return true;
}
bool worldRot(uintptr_t skel, int bone, float* q) {
    V4 v;
    if (bone < 0) return false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, V4*, int)>(g_base + kWorldRot)(skel, &v, bone);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z + v.w)) return false;
    q[0] = v.x, q[1] = v.y, q[2] = v.z, q[3] = v.w;
    return true;
}
inline void qrot(const float* q, const float* v, float* o) {
    const float tx = 2 * (q[1] * v[2] - q[2] * v[1]), ty = 2 * (q[2] * v[0] - q[0] * v[2]), tz = 2 * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    o[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    o[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}
inline void qmul(const float* a, const float* b, float* o) {
    const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    o[0] = x, o[1] = y, o[2] = z, o[3] = w;
}
inline float vlen(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
inline void arc(const float* a, const float* b, float* q) {
    const float la = vlen(a), lb = vlen(b);
    q[0] = q[1] = q[2] = 0, q[3] = 1;
    if (la < 1e-5f || lb < 1e-5f) return;
    const float ua[3] = {a[0] / la, a[1] / la, a[2] / la}, ub[3] = {b[0] / lb, b[1] / lb, b[2] / lb};
    const float d = ua[0] * ub[0] + ua[1] * ub[1] + ua[2] * ub[2];
    if (d < -0.999f) return;
    const float c[4] = {ua[1] * ub[2] - ua[2] * ub[1], ua[2] * ub[0] - ua[0] * ub[2], ua[0] * ub[1] - ua[1] * ub[0], 1 + d};
    const float n = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2] + c[3] * c[3]);
    if (n < 1e-6f) return;
    for (int i = 0; i < 4; ++i) q[i] = c[i] / n;
}
using UpdateFn = void (*)(uintptr_t);

// Safe C-string read (POD only, no C++ destructors under SEH)
bool readCStr(uintptr_t addr, char* out, size_t maxLen) {
    if (addr < 0x10000 || maxLen < 2) return false;
    out[0] = 0;
    size_t i = 0;
    while (i + 1 < maxLen) {
        char c = 0;
        if (!peek(addr + i, &c, 1)) break;
        if (!c) { out[i] = 0; return i > 0; }
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) return false;
        out[i++] = c;
    }
    out[i] = 0;
    return i > 0;
}

// Exact restT/restS reader verified against HeavyWeight.asi 0x180005390 (hw_exact3.txt:904-970)
bool findRestPose(uintptr_t skel, int boneIdx, float restT[3], float restS[3]) {
    uint32_t subCount = 0;
    if (boneIdx < 0 || !rd(skel + 0x14, subCount) || subCount > 48) return false;
    int base = 0;
    for (uint32_t i = 0; i < subCount; ++i) {
        uintptr_t sd = 0; uint16_t bcnt = 0; uintptr_t barr = 0;
        if (!rd(skel + 0x18 + size_t(i) * 8, sd) || sd < 0x10000) return false;
        if (!rd(sd + 0x6C, bcnt)) return false;
        if (bcnt > 0 && boneIdx >= base && boneIdx < base + int(bcnt)) {
            if (!rd(sd + 0x28, barr) || barr < 0x10000) return false;
            float tmp[12];  // 0x30 bytes: +0x00 quat, +0x10 restT[3], +0x20 restS[3]
            if (!peek(barr + size_t(boneIdx - base) * 0x50, tmp, sizeof tmp)) return false;
            if (!std::isfinite(tmp[4] + tmp[5] + tmp[6] + tmp[8] + tmp[9] + tmp[10])) return false;
            restT[0] = tmp[4]; restT[1] = tmp[5]; restT[2] = tmp[6];
            restS[0] = tmp[8]; restS[1] = tmp[9]; restS[2] = tmp[10];
            return true;
        }
        base += int(bcnt);
    }
    return false;
}

// Verified drawable name scan behind subData (HeavyWeight.asi @ 0x1800220E0)
bool scanDrawableName(uintptr_t subData, char* out, size_t outCap) {
    out[0] = 0;
    if (subData < 0x11400 || outCap < 4) return false;
    const uintptr_t baseAddr = subData - 0x1400;
    uint8_t buf[0x1500];
    memset(buf, 0, sizeof buf);
    bool any = false;
    for (size_t off = 0; off < 0x1500; off += 0x80) {
        if (peek(baseAddr + off, buf + off, 0x80)) any = true;
    }
    if (!any) return false;
    for (int off = 0x13E0; off >= 8; off -= 8) {
        uintptr_t candPtr = 0;
        memcpy(&candPtr, buf + off + 0x18, 8);
        if (candPtr >= baseAddr + size_t(off) && candPtr <= subData &&
            (subData - candPtr) <= 0x800 && ((subData - candPtr) & 0x7F) == 0) {
            uintptr_t namePtr = 0;
            memcpy(&namePtr, buf + off + 0xA8, 8);
            if (namePtr < 0x10000) continue;
            char tmp[0x60];
            memset(tmp, 0, sizeof tmp);
            size_t len = 0;
            while (len + 1 < sizeof tmp) {
                char ch = 0;
                if (!peek(namePtr + len, &ch, 1) || !ch) break;
                tmp[len++] = ch;
            }
            tmp[len] = 0;
            if (len < 5) continue;
            const char* dot = strstr(tmp, ".#");
            if (!dot) continue;
            bool printable = true;
            for (size_t k = 0; k < len; ++k) {
                const unsigned char c = static_cast<unsigned char>(tmp[k]);
                if (c < 0x21 || c > 0x7E) { printable = false; break; }
            }
            if (!printable) continue;
            const size_t stemLen = size_t(dot - tmp);
            if (stemLen < 3) continue;
            const size_t copyLen = std::min(stemLen, outCap - 1);
            memcpy(out, tmp, copyLen);
            out[copyLen] = 0;
            return true;
        }
    }
    return false;
}

// Inspect live worn garments from subData[] + MetaPed category fallback (UI fiber only)
void inspectWornGarments(const Ped& pedHandle, uintptr_t skel, std::vector<bs_garments::WornGarment>& out) {
    out.clear();
    std::map<std::string, size_t> seenIdx;
    uint32_t subCount = 0;
    if (skel && rd(skel + 0x14, subCount) && subCount <= 48) {
        for (uint32_t i = 0; i < subCount; ++i) {
            uintptr_t sd = 0;
            if (!rd(skel + 0x18 + size_t(i) * 8, sd) || sd < 0x10000) continue;
            uint16_t bcnt = 0;
            uintptr_t barr = 0;
            if (!rd(sd + 0x6C, bcnt) || bcnt == 0 || bcnt > 512 || !rd(sd + 0x28, barr) || barr < 0x10000) continue;
            uint32_t hint = bs_garments::SLOT_NONE;
            bool hasGm = false;
            const uint16_t probe = std::min<uint16_t>(bcnt, 512);
            for (uint16_t b = 0; b < probe; ++b) {
                uintptr_t nptr = 0;
                char bn[64] = {};
                if (!rd(barr + size_t(b) * 0x50 + 0x30, nptr) || !readCStr(nptr, bn, sizeof bn)) continue;
                const std::string bl = bs_garments::toLowerAscii(bn);
                if (bl.compare(0, 3, "gm_") == 0) hasGm = true;
                if (bl.compare(0, 7, "gm_bra_") == 0) hint |= bs_garments::SLOT_BRA;
                else if (bl.compare(0, 7, "gm_u02_") == 0) hint |= bs_garments::SLOT_OUTER | bs_garments::SLOT_UPPER;
                else if (bl.compare(0, 7, "gm_u01_") == 0) hint |= bs_garments::SLOT_UPPER;
                else if (bl.compare(0, 7, "gm_l01_") == 0) hint |= bs_garments::SLOT_LOWER;
            }
            if (!hasGm && i == 0) continue;
            char dn[96] = {};
            if (scanDrawableName(sd, dn, sizeof dn)) {
                const std::string low = bs_garments::toLowerAscii(dn);
                if (!hasGm && hint == bs_garments::SLOT_NONE &&
                    (low.find("_head_") != std::string::npos || low.find("_eyes_") != std::string::npos ||
                     low.find("_hair_") != std::string::npos || low.find("_beard_") != std::string::npos ||
                     low.find("_teeth_") != std::string::npos || low.find("_lashes_") != std::string::npos ||
                     low.find("_brows_") != std::string::npos || low.find("bodygenitals") != std::string::npos ||
                     low.find("bodyuppers") != std::string::npos || low.find("bodylowers") != std::string::npos)) {
                    continue;
                }
                auto it = seenIdx.find(low);
                if (it == seenIdx.end()) {
                    seenIdx[low] = out.size();
                    bs_garments::WornGarment wg;
                    wg.name = low;
                    wg.slots = hint;
                    wg.subSkelIdx = int(i);
                    wg.cls = bs_garments::classifyGarmentName(low, hint);
                    out.push_back(wg);
                } else {
                    bs_garments::WornGarment& wg = out[it->second];
                    wg.slots |= hint;
                    wg.cls = bs_garments::classifyGarmentName(low, wg.slots);
                }
            } else if (hasGm) {
                char synth[32];
                snprintf(synth, sizeof synth, "sub_%u", i);
                if (!seenIdx.count(synth)) {
                    seenIdx[synth] = out.size();
                    bs_garments::WornGarment wg;
                    wg.name = "";
                    wg.slots = hint;
                    wg.subSkelIdx = int(i);
                    wg.cls = bs_garments::classifyGarmentName("", hint);
                    out.push_back(wg);
                }
            }
        }
    }
    // Merge MetaPed category coverage for garments that don't expose gm_* sub-skeletons
    if (game::exists(pedHandle)) {
        std::vector<metaped::Worn> mp;
        if (metaped::worn(pedHandle, &mp)) {
            uint32_t coveredByDrawables = 0;
            for (const auto& wg : out) coveredByDrawables |= wg.cls.slots;
            for (const auto& w : mp) {
                const uint32_t sm = bs_garments::slotMaskFromMetaPedCat(w.cat);
                if (sm == bs_garments::SLOT_NONE) continue;
                if ((coveredByDrawables & sm) == sm) continue;
                bs_garments::WornGarment wg;
                wg.slots = sm;
                wg.cls = bs_garments::classifyGarmentName("", sm);
                out.push_back(wg);
                coveredByDrawables |= sm;
            }
        }
    }
}

// ============================================================================================
//  Unified Multi-Ped PoseWorld (Single Canonical Writer Pass)
// ============================================================================================
constexpr int kMaxPeds = 8;
constexpr int kMaxFaceEnt = 40;
constexpr int kMaxVolEnt = 24;
constexpr int kMaxSkinEnt = 128;
constexpr int kMaxFitEnt = 768;
constexpr int kMaxPh = 6;
constexpr float kHlRate = 0.003f;

struct FaceEnt {
    int slot = -1, bone = -1;
    float t[3] = {}, s[3] = {1, 1, 1};
    float bt[3] = {}, lt[3] = {}, bs[3] = {1, 1, 1}, ls[3] = {};
    bool seen = false;
};
struct VolEnt {
    int slot = -1;
    uint8_t role = 0; // 0=pelvis, 1=sp0, 2=sp1, 3=sp2, 4=sp3, 5=sp4, 6=head, 7=uarm, 8=farm, 9=hand, 10=thigh, 11=calf, 12=foot
    float s[3] = {1, 1, 1};
    float bs[3] = {1, 1, 1}, ls[3] = {};
    bool seen = false;
};
// Unified per-slot skin bone entry: eliminates multi-writer conflicts across sculpt, tuck & physics!
struct SkinBoneEnt {
    int slot = -1, pslot = -1;
    float sculpt[3] = {};
    uint8_t sculptKind = 0; // 0=none, 1=bellyHang, 2=backFill
    bool isHipCrease = false;
    int tuckZone = -1;
    float tuckWeight = 0.f;
    bool hasRest = false;
    float restT[3] = {}, restS[3] = {1, 1, 1};
    int spA = -1, spB = -1;
    float spWeight = 0.f;
    float bt[3] = {}, lt[3] = {}, bs[3] = {1, 1, 1}, ls[3] = {};
    bool seen = false;
};
struct FitEnt {
    int slot = -1, grp = 0, pslot = -1;
    int spA = -1, spB = -1;
    float fw = 0.f;
    int spCloth = -1;
    float clothW = 0.f;
    float sizeFrac = 0.f;
    float bellyFrac = 0.f;
    float hipFrac = 0.f;
    float bellyW = 0.f;
    float hipPuffW = 0.f;
    float layerOff = 0.f;
    float closedLoopRatio = 0.92f;
    uint8_t layer = 0;  // 0=inner upper/bra, 1=outer upper, 2=lower
    int8_t skinRef = -1;
    bool explicitSizeZero = false;
    bool isAccessory = false;   // necklace/chain/belt/holster/bag/...
    bool isBackGear = false;    // backpack/duffel/parachute/satchel/... worn on the back
    bool isWaistGear = false;   // belt/holster/pouch/fannypack/... worn at the waist
    bool isOpenFront = false;
    bool hasRest = false;
    float restT[3] = {}, restS[3] = {1, 1, 1};
    float bt[3] = {}, lt[3] = {}, bs[3] = {1, 1, 1}, ls[3] = {};
    bool seen = false;
};
struct SkinRefEnt {
    static constexpr int kMaxRefBones = 4;
    int count = 0;
    int slot[kMaxRefBones] = {-1, -1, -1, -1};
    bool hasRest[kMaxRefBones] = {};
    float restT[kMaxRefBones][3] = {};
    float restS[kMaxRefBones][3] = {{1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}};
};
struct CollEnt {
    int slot = -1;
    float radius = 0.08f;
    float zBand = 0.14f;
    uint8_t zone = 0;
};
struct HlFr { uintptr_t f; float z, lift; };

struct PoseWorld {
    uintptr_t skel = 0;
    uint64_t subHash = 0;
    int slots = 0;
    int who = -1;

    // Stage 1: Standing height & leg IK (+ always-bound leg slots for geometric crouch/sit detection)
    float hlOff = 0.f;
    int hlSlot = -1;
    int hlLeg[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
    int legSlot[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
    float hlLast[3] = {};
    bool hlSeen = false;

    // Stage 2: Face
    int nFace = 0;
    FaceEnt face[kMaxFaceEnt];

    // Stage 3: Volume & axial
    int nVol = 0;
    VolEnt vol[kMaxVolEnt];
    float volBaseW = 1.f, volBaseD = 1.f, volBaseLo = 1.f;
    float volS3W = 0.90f, volS3D = 1.01f, volTopK = 0.86f, volArmK = 0.84f, volForeK = 0.68f;
    bool volSpineUnderPelvis = false;
    bool volHas[13] = {};

    // Stage 4 & 5: Unified skin bones (sculpt + covered-zone morph-vector tuck + spring physics)
    int nSkin = 0;
    SkinBoneEnt skin[kMaxSkinEnt];
    float tuckFrac[bs_garments::TZ_COUNT] = {};
    bs_physics::PhysicsParams physParams;
    bs_physics::PedMotion motion;
    int spSlot[bs_physics::SP_COUNT] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int spParent[bs_physics::SP_COUNT] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

    // Stage 6: Garment fit + morph-vector sizing + layer separation + cloth bounce follow + closed-loop deficit push
    bool autoPenEnabled = false;
    bool autoPosture = false;   // crouch/sit/vehicle compression + interaction safety (from sh.autoPosture)
    bool autoGearFit = false;   // backpack/duffel/holster/belt/pouch/necklace anti-clip (from sh.autoGearFit)
    float gearOverflow = 0.f;   // effOv = max(fatOverflow, volOverflow) for back-gear standoff formula
    SkinRefEnt skinRef[bs_garments::SR_COUNT];
    float fitOff[2][NFIT] = {};
    float fitDamp[2][NFIT] = {};
    float morphSize[3] = {};   // [0]=inner upper/bra, [1]=outer upper, [2]=lower
    float morphBelly[3] = {};  // [0]=inner upper, [1]=outer upper, [2]=lower
    float hipPuffFrac = 0.f;   // 0..0.60
    float garmentFollow = 1.f;
    int nFit = 0;
    FitEnt fit[kMaxFitEnt];

    // Stage 7: Arms, geometric collision, Phone IK, loose-sleeve frame propagation
    int arm[2] = {-1, -1}, fore[2] = {-1, -1}, hand[2] = {-1, -1};
    int armBone[2] = {-1, -1}, foreBone[2] = {-1, -1};
    int ph[2][kMaxPh] = {{-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}};
    int nph[2] = {0, 0};
    float armRadius = 0.055f;
    float armGapM = 0.f;
    float minOutRad = 0.f;
    float autoWidthRad = 0.f;
    bool armCollOn = false;
    int nColl[2] = {0, 0};
    CollEnt coll[2][bs_arms::kColliderCount];

    // Written rotation backup for Stage 0 restore
    float armBq[2][4] = {}, armLq[2][4] = {};
    float foreBq[2][4] = {}, foreLq[2][4] = {};
    float handBq[2][4] = {}, handLq[2][4] = {};
    bool armQSeen[2] = {}, foreQSeen[2] = {}, handQSeen[2] = {};
    bool phValid = false;
    int phSide = 1;
    float phOrig[kMaxPh][12] = {};
};

template <class T> struct Ring {
    T* sets[3] = {nullptr, nullptr, nullptr};
    std::atomic<T*> live{nullptr};
    int next = 0;
    ~Ring() { for (T* p : sets) delete p; }
    T* fresh() {
        if (!sets[next]) sets[next] = new T();
        T* s = sets[next];
        next = (next + 1) % 3;
        *s = T{};
        return s;
    }
};

struct MotionHist {
    float pos[3] = {};
    float vel[3] = {};
    float velPrev[3] = {};
    float yaw = 0.f;
    double time = 0.0;
    bool init = false;
    bool velInit = false;
};

struct PedSlot {
    std::atomic<uintptr_t> skel{0};
    uintptr_t ped = 0;
    int who = -1;
    bool isPlayer = false;
    bool sizeWritten = false;
    uint64_t boundSubHash = 0;
    int boundSlots = 0;
    Ring<PoseWorld> ring;
    bs_physics::PhysicsRuntime phys;
    bs_arms::ArmSmoothState armSmooth[2];
    bs_arms::ArmSmoothState foreSmooth[2];
    MotionHist mhist;
    bs_physics::PedMotion curMotion;
    float postureFlex = 0.f;

    // Frame propagation state for H_POSEJOB / H_COPY
    std::atomic<uintptr_t> hlOwner{0}, hlMap{0}, hlState{0};
    std::atomic<float> hlNow{0.f};
    uintptr_t hlWork[32] = {};
    std::atomic<int> hlWorkN{0};
    HlFr hlFr[16] = {};
    int hlFrNext = 0;
    std::atomic_flag hlLock = ATOMIC_FLAG_INIT;

    // Loose-sleeve arm transform cache (written by Stage 7, copied by H_COPY)
    int armBone[2] = {-1, -1}, foreBone[2] = {-1, -1};
    std::atomic<bool> sleeveValid{false};
    float sleeveArmQ[2][4] = {};
    float sleeveArmT[2][3] = {};
    float sleeveForeT[2][3] = {};
    float sleeveForeQ[2][4] = {};
    bool  sleeveForeValid[2] = {};
};

PedSlot g_slots[kMaxPeds];
std::atomic<bool> g_phoneUp{false};
std::atomic<bool> g_ragdoll{false};
std::atomic<bool> g_inVehicle{false};
std::atomic<bool> g_ducking{false};
// Object / weapon / prop / NPC interaction state, polled ONLY on the UI fiber (never inside pose hooks).
std::atomic<bool> g_interacting{false};
std::atomic<float> g_npcContact{0.f};  // 0..1 smooth chest-to-chest NPC contact
std::atomic<bool> g_anyJobActive{false};
std::atomic<int> g_poseFault{0};

struct SlotLock {
    std::atomic_flag& f;
    explicit SlotLock(std::atomic_flag& fl) : f(fl) {
        while (f.test_and_set(std::memory_order_acquire)) _mm_pause();
    }
    ~SlotLock() { f.clear(std::memory_order_release); }
};

inline bool slIsWork(const PedSlot& ps, uintptr_t f) {
    const int n = std::min(ps.hlWorkN.load(std::memory_order_acquire), 32);
    for (int i = 0; i < n; ++i)
        if (ps.hlWork[i] == f) return true;
    return false;
}
inline void slNoteWork(PedSlot& ps, uintptr_t f) {
    if (slIsWork(ps, f)) return;
    const int n = ps.hlWorkN.load(std::memory_order_relaxed);
    if (n < 32) {
        ps.hlWork[n] = f;
        ps.hlWorkN.store(n + 1, std::memory_order_release);
    }
}
inline float slFrGet(const PedSlot& ps, uintptr_t f, float z) {
    for (const HlFr& e : ps.hlFr)
        if (e.f == f) return memcmp(&e.z, &z, 4) == 0 ? e.lift : 0.f;
    return 0.f;
}
inline void slFrSet(PedSlot& ps, uintptr_t f, float z, float lift) {
    for (HlFr& e : ps.hlFr)
        if (e.f == f) { e.z = z, e.lift = lift; return; }
    ps.hlFr[ps.hlFrNext] = {f, z, lift};
    ps.hlFrNext = (ps.hlFrNext + 1) % 16;
}
inline float* hlFrameZ(uintptr_t frame, uintptr_t map, size_t lim) {
    if (frame < 0x10000 || map < 0x10000 || (frame & 3)) return nullptr;
    const uint16_t ix = *reinterpret_cast<const uint16_t*>(map);
    if (ix == 0xFFFF || (lim && size_t(ix & 0x7FFF) * 4 + 12 > lim)) return nullptr;
    return reinterpret_cast<float*>(frame + size_t(ix & 0x7FFF) * 4) + 2;
}
// fmap entry stride = 12 bytes (verified 0x180024da7): +0 tOff, +2 qOff, valid iff !(off & 0x8003)
inline float* fmapTransPtr(uintptr_t frame, uintptr_t map, int bi, size_t lim) {
    if (bi < 0 || frame < 0x10000 || map < 0x10000 || (frame & 3)) return nullptr;
    const uint16_t off = *reinterpret_cast<const uint16_t*>(map + size_t(bi) * 12);
    if (off & 0x8003u) return nullptr;
    if (lim && size_t(off) * 4 + 12 > lim) return nullptr;
    return reinterpret_cast<float*>(frame + size_t(off) * 4);
}
inline float* fmapQuatPtr(uintptr_t frame, uintptr_t map, int bi, size_t lim) {
    if (bi < 0 || frame < 0x10000 || map < 0x10000 || (frame & 3)) return nullptr;
    const uint16_t off = *reinterpret_cast<const uint16_t*>(map + size_t(bi) * 12 + 2);
    if (off & 0x8003u) return nullptr;
    if (lim && size_t(off) * 4 + 16 > lim) return nullptr;
    return reinterpret_cast<float*>(frame + size_t(off) * 4);
}

bool hlJobFrame(uintptr_t skel, uintptr_t& frame, uintptr_t& map) {
    const Hook* h = g_sites[H_POSE].h;
    if (!h) return false;
    const uintptr_t stub = reinterpret_cast<uintptr_t>(h->stub);
    CONTEXT c;
    RtlCaptureContext(&c);
    if (!gameCaller(c, stub, stub + sizeof h->stub, g_base, g_base + kImageSize)) return false;
    if (c.Rip != g_base + kPoseJobRet || c.Rbx != skel) return false;
    frame = uintptr_t(c.Rsi);
    map = uintptr_t(c.Rdi);
    return frame > 0x10000 && map > 0x10000 && (frame & 15) == 0;
}

inline void guardBlendBase(const float* d, const float* off, const float* last, float* base, bool& seen) {
    if (!seen) {
        base[0] = d[0], base[1] = d[1], base[2] = d[2];
        return;
    }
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
    if (!blended) { base[0] = d[0], base[1] = d[1], base[2] = d[2]; }
}

// High-resolution monotonic clock for physics dt (safe from any thread)
double qpcNow() {
    static double invFreq = 0.0;
    if (invFreq == 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        invFreq = f.QuadPart > 0 ? 1.0 / double(f.QuadPart) : 0.0;
    }
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) * invFreq;
}

// ============================================================================================
//  Single Canonical Bone-Writer Pass (Runs inside H_POSE)
// ============================================================================================
void runPoseSlot(PedSlot& ps, uintptr_t skel) {
    PoseWorld* W = ps.ring.live.load(std::memory_order_acquire);
    if (!W) return;
    // The game swaps the skeleton object pointer during async clothing
    // application (pointer-only swap, same sub-skeleton layout). Slot indices
    // are layout-relative, so the bound PoseWorld still applies to the new
    // object — match on subHash instead of pointer equality so fits keep
    // writing during the swap instead of skipping a frame or two.
    if (W->skel != skel) {
        if (W->subHash == 0 || computeSubHash(skel) != W->subHash) return;
    }
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    if (!buf || n != W->slots || n <= 0) return;

    const auto L = [&](int sl) { return reinterpret_cast<float*>(buf + size_t(sl) * 48); };
    const auto G = [&](int sl) { return reinterpret_cast<const float*>(buf + size_t(n + 1 + sl) * 48); };
    const auto upd = reinterpret_cast<UpdateFn>(g_base + kSkelUpdate);
    const bool ragdoll = ps.isPlayer && g_ragdoll.load(std::memory_order_relaxed);
    const bool phoneUp = ps.isPlayer && !ragdoll && g_phoneUp.load(std::memory_order_relaxed);
    const bool interacting = W->autoPosture && g_interacting.load(std::memory_order_relaxed);

    // ---- Stage 0: restoreAllWritten (EVERY frame!) + Phone IK capture ----------------------
    bool restored = false;
    for (int k = 0; k < 2; ++k) {
        if (W->arm[k] >= 0 && W->arm[k] < n && W->armQSeen[k]) {
            float* la = L(W->arm[k]);
            if (la[0] == W->armLq[k][0] && la[1] == W->armLq[k][1] && la[2] == W->armLq[k][2] && la[3] == W->armLq[k][3]) {
                memcpy(la, W->armBq[k], 16);
                restored = true;
            }
            if (ragdoll) W->armQSeen[k] = false;
        }
        if (W->fore[k] >= 0 && W->fore[k] < n && W->foreQSeen[k]) {
            float* lf = L(W->fore[k]);
            if (lf[0] == W->foreLq[k][0] && lf[1] == W->foreLq[k][1] && lf[2] == W->foreLq[k][2] && lf[3] == W->foreLq[k][3]) {
                memcpy(lf, W->foreBq[k], 16);
                restored = true;
            }
            if (ragdoll) W->foreQSeen[k] = false;
        }
        if (W->hand[k] >= 0 && W->hand[k] < n && W->handQSeen[k]) {
            float* lh = L(W->hand[k]);
            if (lh[0] == W->handLq[k][0] && lh[1] == W->handLq[k][1] && lh[2] == W->handLq[k][2] && lh[3] == W->handLq[k][3]) {
                memcpy(lh, W->handBq[k], 16);
                restored = true;
            }
            // Keep hand prop sockets (ph/ik/oh/wh/hh) restored while on the phone OR interacting with
            // objects/weapons/props/NPCs so they never drift away from the hand.
            if (!(phoneUp || interacting)) W->handQSeen[k] = false;
        }
    }
    for (int i = 0; i < W->nFace; ++i) {
        FaceEnt& e = W->face[i];
        if (e.slot < 0 || e.slot >= n || !e.seen) continue;
        float* d = L(e.slot);
        if (d[4] == e.lt[0] && d[5] == e.lt[1] && d[6] == e.lt[2]) {
            d[4] = e.bt[0], d[5] = e.bt[1], d[6] = e.bt[2];
            restored = true;
        }
        if (d[8] == e.ls[0] && d[9] == e.ls[1] && d[10] == e.ls[2]) {
            d[8] = e.bs[0], d[9] = e.bs[1], d[10] = e.bs[2];
            restored = true;
        }
    }
    for (int i = 0; i < W->nVol; ++i) {
        VolEnt& e = W->vol[i];
        if (e.slot < 0 || e.slot >= n || !e.seen) continue;
        float* d = L(e.slot);
        if (d[8] == e.ls[0] && d[9] == e.ls[1] && d[10] == e.ls[2]) {
            d[8] = e.bs[0], d[9] = e.bs[1], d[10] = e.bs[2];
            restored = true;
        }
    }
    for (int i = 0; i < W->nSkin; ++i) {
        SkinBoneEnt& e = W->skin[i];
        if (e.slot < 0 || e.slot >= n || !e.seen) continue;
        float* d = L(e.slot);
        if (d[4] == e.lt[0] && d[5] == e.lt[1] && d[6] == e.lt[2]) {
            d[4] = e.bt[0], d[5] = e.bt[1], d[6] = e.bt[2];
            restored = true;
        }
        if (d[8] == e.ls[0] && d[9] == e.ls[1] && d[10] == e.ls[2]) {
            d[8] = e.bs[0], d[9] = e.bs[1], d[10] = e.bs[2];
            restored = true;
        }
    }
    for (int i = 0; i < W->nFit; ++i) {
        FitEnt& e = W->fit[i];
        if (e.slot < 0 || e.slot >= n || !e.seen) continue;
        float* d = L(e.slot);
        if (d[4] == e.lt[0] && d[5] == e.lt[1] && d[6] == e.lt[2]) {
            d[4] = e.bt[0], d[5] = e.bt[1], d[6] = e.bt[2];
            restored = true;
        }
        if (d[8] == e.ls[0] && d[9] == e.ls[1] && d[10] == e.ls[2]) {
            d[8] = e.bs[0], d[9] = e.bs[1], d[10] = e.bs[2];
            restored = true;
        }
    }
    if (phoneUp && restored) upd(skel);

    // Geometric bilateral crouch/sit posture detection (single-leg running strides never false-trigger!)
    const bool inVeh   = ps.isPlayer && g_inVehicle.load(std::memory_order_relaxed);
    const bool ducking = ps.isPlayer && g_ducking.load(std::memory_order_relaxed);
    bs_arms::PostureMetrics pm;
    if (inVeh) {
        pm.flex = 1.0f;
        pm.seated = true;
    } else {
        bool haveLegs = true;
        for (int k = 0; k < 2 && haveLegs; ++k)
            for (int j = 0; j < 3 && haveLegs; ++j)
                if (W->legSlot[k][j] < 0 || W->legSlot[k][j] >= n) haveLegs = false;
        if (haveLegs) {
            pm = bs_arms::computePostureMetrics(
                G(W->legSlot[0][0]) + 4, G(W->legSlot[0][1]) + 4, G(W->legSlot[0][2]) + 4,
                G(W->legSlot[1][0]) + 4, G(W->legSlot[1][1]) + 4, G(W->legSlot[1][2]) + 4,
                inVeh, ducking);
        } else if (ducking) {
            pm.flex = 0.75f;
        }
    }
    if (!std::isfinite(ps.postureFlex)) ps.postureFlex = pm.flex;
    ps.postureFlex += (pm.flex - ps.postureFlex) * 0.14f;
    if (ps.postureFlex < 0.005f) ps.postureFlex = 0.f;
    const float flex = std::min(1.f, std::max(0.f, ps.postureFlex));
    const bool seated = pm.seated || inVeh;

    float H0[3] = {}, Qh0[4] = {};
    int pk = 1;
    W->phValid = false;
    if (phoneUp || interacting) {
        if (W->hand[0] >= 0 && W->hand[1] >= 0 && W->hand[0] < n && W->hand[1] < n) {
            if (G(W->hand[0])[6] > G(W->hand[1])[6] + 0.08f) pk = 0;
        } else if (W->hand[0] >= 0 && W->hand[0] < n && (W->hand[1] < 0 || W->hand[1] >= n)) {
            pk = 0;
        }
        if (W->hand[pk] >= 0 && W->hand[pk] < n) {
            memcpy(H0, G(W->hand[pk]) + 4, 12);
            memcpy(Qh0, G(W->hand[pk]), 16);
            if (std::isfinite(H0[0] + H0[1] + H0[2] + Qh0[0] + Qh0[1] + Qh0[2] + Qh0[3])) {
                W->phSide = pk;
                for (int i = 0; i < W->nph[pk]; ++i) {
                    const int psl = W->ph[pk][i];
                    if (psl >= 0 && psl < n) memcpy(W->phOrig[i], G(psl), 48);
                }
                W->phValid = true;
            }
        }
    }

    // Grab pose job frame if caller is 0x048AB43B (used by Stage 1 lift + Stage 7 loose-sleeve copy)
    uintptr_t frame = 0, fmap = 0;
    float* fz = nullptr;
    if (hlJobFrame(skel, frame, fmap)) {
        slNoteWork(ps, frame);
        fz = hlFrameZ(frame, fmap, 0);
    }

    // ---- Stage 1: Standing height root lift + 2-bone leg IK --------------------------------
    float liftOut = 0.f;
    if (W->hlOff >= 0.01f && W->hlSlot >= 0 && W->hlSlot < n) {
        bool legsOk = true;
        for (auto& lg : W->hlLeg)
            for (int sl : lg)
                if (sl < 0 || sl >= n) legsOk = false;
        if (legsOk) {
            float* d = L(W->hlSlot);
            float pre = 0.f;
            if (fz) {
                const float v = *fz;
                { SlotLock lk(ps.hlLock); pre = slFrGet(ps, frame, v); }
                if (!(pre > 0.f && std::fabs(d[6] - v) < 1e-4f)) pre = 0.f;
            } else if (W->hlSeen && d[4] == W->hlLast[0] && d[5] == W->hlLast[1] && d[6] == W->hlLast[2]) {
                liftOut = ps.hlNow.load(std::memory_order_relaxed);
                pre = -1.f;
            }
            if (pre >= 0.f) {
                if (pre > 0.f) { d[6] -= pre; upd(skel); }
                const float baseZ = d[6];
                float F[2][3], Qf[2][4], T0[2][3];
                for (int k = 0; k < 2; ++k) {
                    memcpy(F[k], G(W->hlLeg[k][2]) + 4, 12);
                    memcpy(Qf[k], G(W->hlLeg[k][2]), 16);
                    memcpy(T0[k], G(W->hlLeg[k][0]) + 4, 12);
                }
                const float hip = std::min(T0[0][2], T0[1][2]) - std::min(F[0][2], F[1][2]);
                float cap = 1e9f, legs = 0.f;
                for (int k = 0; k < 2; ++k) {
                    const float* K = G(W->hlLeg[k][1]) + 4;
                    const float a[3] = {K[0] - T0[k][0], K[1] - T0[k][1], K[2] - T0[k][2]};
                    const float b[3] = {F[k][0] - K[0], F[k][1] - K[1], F[k][2] - K[2]};
                    const float reach = (vlen(a) + vlen(b)) * 0.995f;
                    const float dx = F[k][0] - T0[k][0], dy = F[k][1] - T0[k][1], dz = T0[k][2] - F[k][2];
                    const float room = reach * reach - dx * dx - dy * dy;
                    cap = std::min(cap, room > 0 ? std::sqrt(room) - dz : 0.f);
                    legs = std::max(legs, reach);
                }
                if (legs > 0.05f) {
                    const float up = std::min(1.f, std::max(0.f, (hip * (1.f + W->hlOff) / legs - 0.62f) / 0.14f));
                    const float standAttn = (inVeh || seated) ? 0.f : std::max(0.f, 1.f - flex * 1.6f);
                    float lift = std::min(W->hlOff * hip * up * up * (3 - 2 * up) * standAttn, cap);
                    const float prev = ps.hlNow.load(std::memory_order_relaxed);
                    if (std::isfinite(lift)) lift = prev + std::min(kHlRate, std::max(-kHlRate, lift - prev));
                    if (std::isfinite(lift) && lift >= 0.002f && lift <= 0.5f) {
                        d[6] = baseZ + lift;
                        if (fz && std::fabs(*fz - (baseZ + pre)) < 1e-4f) {
                            *fz = d[6];
                            SlotLock lk(ps.hlLock);
                            slFrSet(ps, frame, d[6], lift);
                        }
                        liftOut = lift;
                        W->hlLast[0] = d[4], W->hlLast[1] = d[5], W->hlLast[2] = d[6];
                        W->hlSeen = true;
                        upd(skel);
                        for (int k = 0; k < 2; ++k) {
                            const int st = W->hlLeg[k][0], sc = W->hlLeg[k][1], sf = W->hlLeg[k][2];
                            float T[3], K[3], E[3], Qt[4], Qc[4];
                            memcpy(T, G(st) + 4, 12), memcpy(K, G(sc) + 4, 12), memcpy(E, G(sf) + 4, 12);
                            memcpy(Qt, G(st), 16), memcpy(Qc, G(sc), 16);
                            const float a[3] = {K[0] - T[0], K[1] - T[1], K[2] - T[2]};
                            const float b[3] = {E[0] - K[0], E[1] - K[1], E[2] - K[2]};
                            const float tf[3] = {F[k][0] - T[0], F[k][1] - T[1], F[k][2] - T[2]};
                            const float l1 = vlen(a), l2 = vlen(b);
                            float dist = vlen(tf);
                            if (l1 < 1e-3f || l2 < 1e-3f || dist < 1e-3f) continue;
                            const float reach = (l1 + l2) * 0.998f;
                            const float dir[3] = {tf[0] / dist, tf[1] / dist, tf[2] / dist};
                            if (dist > reach) dist = reach;
                            const float ad = a[0] * dir[0] + a[1] * dir[1] + a[2] * dir[2];
                            float pole[3] = {a[0] - dir[0] * ad, a[1] - dir[1] * ad, a[2] - dir[2] * ad};
                            float pl = vlen(pole);
                            if (pl < 1e-4f) {
                                const float bd = b[0] * dir[0] + b[1] * dir[1] + b[2] * dir[2];
                                pole[0] = -(b[0] - dir[0] * bd), pole[1] = -(b[1] - dir[1] * bd), pole[2] = -(b[2] - dir[2] * bd);
                                pl = vlen(pole);
                                if (pl < 1e-5f) continue;
                            }
                            const float x = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
                            const float y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
                            const float nk[3] = {dir[0] * x + pole[0] / pl * y, dir[1] * x + pole[1] / pl * y, dir[2] * x + pole[2] / pl * y};
                            const float nf[3] = {dir[0] * dist - nk[0], dir[1] * dist - nk[1], dir[2] * dist - nk[2]};
                            float r1[4], r2[4], b1[3], nQt[4], nQc[4], t[4];
                            arc(a, nk, r1); qrot(r1, b, b1); arc(b1, nf, r2);
                            qmul(r1, Qt, nQt); qmul(r1, Qc, t); qmul(r2, t, nQc);
                            float* lt = L(st); float* lc = L(sc); float* lf = L(sf);
                            float qp[4], inv[4], o[4], oc[4], of[4];
                            const float ltc[4] = {-lt[0], -lt[1], -lt[2], lt[3]};
                            qmul(Qt, ltc, qp);
                            inv[0] = -qp[0], inv[1] = -qp[1], inv[2] = -qp[2], inv[3] = qp[3];
                            qmul(inv, nQt, o);
                            inv[0] = -nQt[0], inv[1] = -nQt[1], inv[2] = -nQt[2], inv[3] = nQt[3];
                            qmul(inv, nQc, oc);
                            inv[0] = -nQc[0], inv[1] = -nQc[1], inv[2] = -nQc[2], inv[3] = nQc[3];
                            qmul(inv, Qf[k], of);
                            if (!std::isfinite(o[0] + o[1] + o[2] + o[3] + oc[0] + oc[1] + oc[2] + oc[3] + of[0] + of[1] + of[2] + of[3])) continue;
                            memcpy(lt, o, 16), memcpy(lc, oc, 16), memcpy(lf, of, 16);
                        }
                        upd(skel);
                    } else {
                        W->hlSeen = false;
                    }
                }
            }
        }
    }
    ps.hlNow.store(liftOut, std::memory_order_relaxed);

    bool wroteAny = false;

    // ---- Stage 2: Face shape (incl. full 0..200% faceFat within safe caps) ------------------
    for (int i = 0; i < W->nFace; ++i) {
        FaceEnt& e = W->face[i];
        if (e.slot < 0 || e.slot >= n) continue;
        float* d = L(e.slot);
        if (!e.seen || d[4] != e.lt[0] || d[5] != e.lt[1] || d[6] != e.lt[2]) e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];
        if (!e.seen || d[8] != e.ls[0] || d[9] != e.ls[1] || d[10] != e.ls[2]) e.bs[0] = d[8], e.bs[1] = d[9], e.bs[2] = d[10];
        const float nt[3] = {e.bt[0] + e.t[0], e.bt[1] + e.t[1], e.bt[2] + e.t[2]};
        const float ns[3] = {e.bs[0] * e.s[0], e.bs[1] * e.s[1], e.bs[2] * e.s[2]};
        if (!std::isfinite(nt[0] + nt[1] + nt[2] + ns[0] + ns[1] + ns[2])) continue;
        d[4] = nt[0], d[5] = nt[1], d[6] = nt[2];
        d[8] = ns[0], d[9] = ns[1], d[10] = ns[2];
        memcpy(e.lt, nt, 12), memcpy(e.ls, ns, 12);
        e.seen = wroteAny = true;
    }

    // ---- Stage 3: Volume scaling (posture-aware depth compression + exact 1.000x head/hands/feet)
    if (W->nVol > 0) {
        float roleS[13][3];
        const bool dynVol = (flex > 0.005f || seated);
        if (dynVol) {
            float dEff = 1.f + (W->volBaseD - 1.f) * std::max(0.45f, 1.f - 0.24f * flex - (seated ? 0.10f : 0.f));
            const float wEff = 1.f + (W->volBaseW - 1.f) * (1.f + (seated ? 0.05f : 0.f));
            // Close NPC / object contact (Auto Posture & Interactions): smoothly compress front depth by
            // up to 18% so the torso yields into the contact instead of poking through it. Head, hands
            // and feet keep their exact counter-scaled 1.000x via the existing roleS accumulation.
            if (W->autoPosture &&
                (g_npcContact.load(std::memory_order_relaxed) > 0.05f || g_interacting.load(std::memory_order_relaxed))) {
                const float contact = std::min(1.f, g_npcContact.load(std::memory_order_relaxed));
                const float interact = g_interacting.load(std::memory_order_relaxed) ? 1.f : 0.f;
                const float c = std::min(0.18f, 0.18f * std::max(contact, interact));
                dEff = 1.f + (dEff - 1.f) * (1.f - c);
            }
            const float loEff = W->volBaseLo;
            const float pw = wEff * loEff, pd = dEff * loEff;
            const float sp0D = 1.f + (dEff - 1.f) * 1.07f;
            roleS[0][0] = 1.f; roleS[0][1] = pd; roleS[0][2] = pw;
            roleS[1][0] = 1.f;
            roleS[1][1] = W->volSpineUnderPelvis ? (sp0D / pd) : sp0D;
            roleS[1][2] = W->volSpineUnderPelvis ? (wEff / pw) : wEff;
            float curW = wEff, curD = sp0D;
            if (W->volHas[2]) {
                const float s1W = 1.f + (wEff - 1.f) * 0.96f, s1D = 1.f + (dEff - 1.f) * 1.09f;
                roleS[2][0] = 1.f; roleS[2][1] = s1D / curD; roleS[2][2] = s1W / curW;
                curW = s1W; curD = s1D;
            }
            if (W->volHas[3]) {
                const float midW = 1.f + (wEff - 1.f) * 0.93f, midD = 1.f + (dEff - 1.f) * 1.06f;
                roleS[3][0] = 1.f; roleS[3][1] = midD / curD; roleS[3][2] = midW / curW;
                curW = midW; curD = midD;
            }
            if (W->volHas[4]) {
                const float s3W = 1.f + (wEff - 1.f) * W->volS3W, s3D = 1.f + (dEff - 1.f) * W->volS3D;
                roleS[4][0] = 1.f; roleS[4][1] = s3D / curD; roleS[4][2] = s3W / curW;
                curW = s3W; curD = s3D;
            }
            if (W->volHas[5]) {
                const float topS = 1.f + ((wEff + dEff) * 0.5f - 1.f) * W->volTopK;
                roleS[5][0] = 1.f; roleS[5][1] = topS / curD; roleS[5][2] = topS / curW;
                curW = topS; curD = topS;
            }
            roleS[6][0] = 1.f; roleS[6][1] = 1.f / curD; roleS[6][2] = 1.f / curW;
            const float chestR = std::sqrt(curW * curD);
            const float armTarget = 1.f + (chestR - 1.f) * W->volArmK;
            const float armKeep = armTarget / chestR;
            roleS[7][0] = 1.f; roleS[7][1] = armKeep; roleS[7][2] = armKeep;
            float wristAccum = armTarget;
            if (W->volHas[8]) {
                const float foreTarget = 1.f + (armTarget - 1.f) * W->volForeK;
                const float foreKeep = foreTarget / armTarget;
                roleS[8][0] = 1.f; roleS[8][1] = foreKeep; roleS[8][2] = foreKeep;
                wristAccum = foreTarget;
            }
            const float handKeep = 1.f / wristAccum;
            roleS[9][0] = 1.f; roleS[9][1] = handKeep; roleS[9][2] = handKeep;
            // Radially uniform leg compression prevents bent-knee affine shear while keeping exact 1.000x feet
            const float lowerR = std::sqrt(pw * pd);
            float ankleAccum = lowerR;
            if (W->volHas[10]) {
                const float thighTarget = 1.f + (lowerR - 1.f) * (0.94f - 0.20f * flex);
                const float thighKeep = thighTarget / lowerR;
                roleS[10][0] = 1.f; roleS[10][1] = thighKeep; roleS[10][2] = thighKeep;
                ankleAccum = thighTarget;
            }
            if (W->volHas[11]) {
                const float calfTarget = 1.f + (lowerR - 1.f) * (0.68f - 0.08f * flex);
                const float calfKeep = calfTarget / ankleAccum;
                roleS[11][0] = 1.f; roleS[11][1] = calfKeep; roleS[11][2] = calfKeep;
                ankleAccum = calfTarget;
            }
            const float footKeep = 1.f / ankleAccum;
            roleS[12][0] = footKeep; roleS[12][1] = 1.f; roleS[12][2] = footKeep;
        }
        for (int i = 0; i < W->nVol; ++i) {
            VolEnt& e = W->vol[i];
            if (e.slot < 0 || e.slot >= n) continue;
            float* d = L(e.slot);
            e.bs[0] = e.bs[1] = e.bs[2] = 1.f;
            const float* src = (dynVol && e.role < 13) ? roleS[e.role] : e.s;
            if (!std::isfinite(src[0] + src[1] + src[2])) continue;
            d[8] = src[0], d[9] = src[1], d[10] = src[2];
            memcpy(e.ls, src, 12);
            e.seen = wroteAny = true;
        }
    }

    // Axial lengthening (shoulder_w / arm_len) from FitEnt entries with grp >= kFitAxial
    for (int i = 0; i < W->nFit; ++i) {
        FitEnt& e = W->fit[i];
        if (e.grp < kFitAxial || e.slot < 0 || e.slot >= n) continue;
        float* d = L(e.slot);
        if (!e.seen || d[4] != e.lt[0] || d[5] != e.lt[1] || d[6] != e.lt[2]) e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];
        const float al = vlen(e.bt);
        const float ao = std::max(0.f, W->fitOff[0][e.grp]) * (e.grp == 7 ? 0.5f : 1.f);
        if (!std::isfinite(al) || al < 0.01f || ao <= 1e-5f) continue;
        const float k = 1.f + ao / al;
        const float at[3] = {e.bt[0] * k, e.bt[1] * k, e.bt[2] * k};
        d[4] = at[0], d[5] = at[1], d[6] = at[2];
        memcpy(e.lt, at, 12);
        e.seen = wroteAny = true;
    }

    // ---- Stage 4a: Unified skin bones (sculpt + covered-zone morph-vector tuck) ------------
    float skinBaseT[kMaxSkinEnt][3] = {};
    if (!ragdoll) {
        for (int i = 0; i < W->nSkin; ++i) {
            SkinBoneEnt& e = W->skin[i];
            if (e.slot < 0 || e.slot >= n) continue;
            float* d = L(e.slot);
            float factor = (e.tuckZone >= 0) ? -(W->tuckFrac[e.tuckZone] * e.tuckWeight) : 0.f;
            if (factor < -1e-4f && e.isHipCrease && flex > 0.01f) {
                const float boost = 1.f + 0.25f * flex + (seated && e.tuckZone == bs_garments::TZ_BUTT ? 0.15f : 0.f);
                factor = std::max(-0.72f, factor * boost);
            }
            float sc[3] = {e.sculpt[0], e.sculpt[1], e.sculpt[2]};
            if (e.sculptKind == 1 && flex > 0.01f) {
                const float att = 1.f - 0.85f * flex;
                sc[0] *= att; sc[1] *= att; sc[2] *= att;
                if (e.sculpt[0] > 0.f) sc[0] -= 0.018f * flex; // rest belly gently on top of lap when seated/crouched
            } else if (e.sculptKind == 2 && (flex > 0.01f || seated)) {
                const float att = std::max(0.f, 1.f - 0.90f * std::max(flex * 0.75f, seated ? 1.f : 0.f));
                sc[0] *= att; sc[1] *= att; sc[2] *= att;
            }
            float offT[3] = {0.f, 0.f, 0.f};
            float offS[3] = {0.f, 0.f, 0.f};
            // Save clean base translation/scale (Stage 0 already restored exact matches!)
            if (!e.seen) {
                e.bt[0] = d[4]; e.bt[1] = d[5]; e.bt[2] = d[6];
                e.bs[0] = d[8]; e.bs[1] = d[9]; e.bs[2] = d[10];
            } else {
                const float estOff[3] = {e.lt[0] - e.bt[0], e.lt[1] - e.bt[1], e.lt[2] - e.bt[2]};
                guardBlendBase(d + 4, estOff, e.lt, e.bt, e.seen);
                if (d[8] != e.ls[0] || d[9] != e.ls[1] || d[10] != e.ls[2]) {
                    e.bs[0] = d[8]; e.bs[1] = d[9]; e.bs[2] = d[10];
                }
            }
            if (e.hasRest && factor < -1e-4f) {
                for (int a = 0; a < 3; ++a) offT[a] = (e.bt[a] - e.restT[a]) * factor;
                const float len = vlen(offT);
                if (std::isfinite(len) && len > 0.10f) {
                    const float sc = 0.10f / len;
                    offT[0] *= sc; offT[1] *= sc; offT[2] *= sc;
                } else if (!std::isfinite(len)) {
                    offT[0] = offT[1] = offT[2] = 0.f;
                }
                const float capS = (e.tuckZone == bs_garments::TZ_ARMS) ? 0.35f : 0.10f;
                for (int a = 0; a < 3; ++a) {
                    const float ds = (e.bs[a] - e.restS[a]) * factor;
                    offS[a] = std::isfinite(ds) ? std::min(capS, std::max(-capS, ds)) : 0.f;
                }
            }
            const float postT[3] = {
                e.bt[0] + sc[0] + offT[0],
                e.bt[1] + sc[1] + offT[1],
                e.bt[2] + sc[2] + offT[2],
            };
            const float postS[3] = {
                e.bs[0] + offS[0],
                e.bs[1] + offS[1],
                e.bs[2] + offS[2],
            };
            skinBaseT[i][0] = postT[0]; skinBaseT[i][1] = postT[1]; skinBaseT[i][2] = postT[2];
            if (!std::isfinite(postT[0] + postT[1] + postT[2] + postS[0] + postS[1] + postS[2])) continue;
            d[4] = postT[0]; d[5] = postT[1]; d[6] = postT[2];
            if (postS[0] > 0.25f && postS[1] > 0.25f && postS[2] > 0.25f) {
                d[8] = postS[0]; d[9] = postS[1]; d[10] = postS[2];
                memcpy(e.ls, postS, 12);
            } else {
                memcpy(e.ls, e.bs, 12);
            }
            memcpy(e.lt, postT, 12);
            e.seen = wroteAny = true;
        }
    }

    if (wroteAny) upd(skel);  // fresh object-space transforms after Stage 2-4a

    // Closed-loop scale-invariant relative skin expansion per anatomical zone (radial YZ + local bone scale, BEFORE Stage 5!)
    float skinRel[bs_garments::SR_COUNT] = {};
    if (W->autoPenEnabled && !ragdoll) {
        for (int r = 0; r < bs_garments::SR_COUNT; ++r) {
            const SkinRefEnt& ref = W->skinRef[r];
            float mx = 0.f;
            for (int j = 0; j < ref.count; ++j) {
                const int sl = ref.slot[j];
                if (!ref.hasRest[j] || sl < 0 || sl >= n) continue;
                const float* d = L(sl);
                const float sr = bs_garments::computeSkinRelWithScale(d + 4, ref.restT[j], d + 8, ref.restS[j]);
                if (sr > mx) mx = sr;
            }
            skinRel[r] = mx;
        }
        skinRel[bs_garments::SR_CHEST_C] = std::max({
            skinRel[bs_garments::SR_CHEST_C],
            skinRel[bs_garments::SR_BREAST_L] * 0.88f,
            skinRel[bs_garments::SR_BREAST_R] * 0.88f,
            skinRel[bs_garments::SR_BELLY_HI] * 0.50f,
        });
    }

    // ---- Stage 5: 12-channel multi-zone body & cloth spring physics (single write per bone) ----
    float swing[bs_physics::SP_COUNT][3] = {};
    bool anySwing = false;
    {
        bs_physics::PhysicsParams pp = W->physParams;
        pp.ragdoll = ragdoll;
        pp.postureFlex = flex;
        pp.seated = seated;
        pp.inVehicle = inVeh;
        const bool needPhys = !ragdoll && (pp.breastAmt > 0.f || pp.buttAmt > 0.f || pp.bellyAmt > 0.f || pp.thighAmt > 0.f || pp.armAmt > 0.f || pp.clothSway > 0.f);
        if (needPhys) {
            float dt = 0.f;
            bool fresh = false;
            if (bs_physics::computeDt(ps.phys, qpcNow(), dt, fresh)) {
                for (int s = 0; s < bs_physics::SP_COUNT; ++s) {
                    const int sl = W->spSlot[s];
                    if (sl < 0 || sl >= n) { ps.phys.sp[s].init = false; continue; }
                    const float* curG = G(sl) + 4;
                    float pt[3] = {curG[0], curG[1], curG[2]};
                    if (W->spParent[s] >= 0 && W->spParent[s] < n) {
                        const float* pG = G(W->spParent[s]) + 4;
                        pt[0] -= pG[0], pt[1] -= pG[1], pt[2] -= pG[2];
                    }
                    bs_physics::stepSpring(ps.phys.sp[s], s, pt, dt, fresh, pp, W->motion, 1.0f);
                }
            }
            for (int s = 0; s < bs_physics::SP_COUNT; ++s) {
                memcpy(swing[s], ps.phys.sp[s].out, 12);
                if (std::fabs(swing[s][0]) + std::fabs(swing[s][1]) + std::fabs(swing[s][2]) > 1e-5f) anySwing = true;
            }
            if (anySwing) {
                bool wrotePhys = false;
                for (int i = 0; i < W->nSkin; ++i) {
                    SkinBoneEnt& e = W->skin[i];
                    if (e.spA < 0 || e.slot < 0 || e.slot >= n || e.pslot < 0 || e.pslot >= n) continue;
                    float wo[3];
                    bs_physics::sampleSpring(swing, e.spA, e.spB, e.spWeight, wo);
                    if (std::fabs(wo[0]) + std::fabs(wo[1]) + std::fabs(wo[2]) < 1e-6f) continue;
                    // Clamp covered-skin spring swing toward garment_follow so skin never overtakes cloth during sprint/jump
                    if (e.tuckZone >= 0 && W->tuckFrac[e.tuckZone] > 1e-4f) {
                        const float covClamp = std::min(1.0f, W->garmentFollow * 0.92f + 0.08f);
                        wo[0] *= covClamp; wo[1] *= covClamp; wo[2] *= covClamp;
                    }
                    const float* P = G(e.pslot);
                    const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
                    float jl[3];
                    qrot(qc, wo, jl);
                    for (int a = 0; a < 3; ++a) jl[a] = std::fabs(P[8 + a]) > 1e-3f ? jl[a] / P[8 + a] : 0.f;
                    if (!std::isfinite(jl[0] + jl[1] + jl[2])) continue;
                    const float finalT[3] = {
                        skinBaseT[i][0] + jl[0],
                        skinBaseT[i][1] + jl[1],
                        skinBaseT[i][2] + jl[2],
                    };
                    float* d = L(e.slot);
                    d[4] = finalT[0]; d[5] = finalT[1]; d[6] = finalT[2];
                    memcpy(e.lt, finalT, 12);
                    e.seen = wrotePhys = true;
                }
                if (wrotePhys) { wroteAny = true; upd(skel); }
            }
        } else {
            for (int s = 0; s < bs_physics::SP_COUNT; ++s) ps.phys.sp[s].init = false;
        }
    }

    // ---- Stage 6: Garments (3-pass strict inter-layer separation: inner/lower -> outer -> Layer-4 accessories)
    bool wroteFit = false;
    {
        struct LayerCell { int pslot; float r[8]; };
        LayerCell innerCells[32]; int nInnerCells = 0;
        LayerCell outerCells[32]; int nOuterCells = 0;
        auto octantOf = [](float by, float bz) -> int {
            float ang = std::atan2(bz, by);
            if (ang < 0.f) ang += 6.2831853f;
            return std::min(7, std::max(0, int(ang * (8.f / 6.2831853f))));
        };
        auto recordCell = [&](LayerCell* cells, int& nCells, int pslot, int oct, float radM) {
            if (pslot < 0 || !std::isfinite(radM) || radM < 0.03f) return;
            for (int c = 0; c < nCells; ++c) {
                if (cells[c].pslot == pslot) {
                    if (radM > cells[c].r[oct]) cells[c].r[oct] = radM;
                    return;
                }
            }
            if (nCells < 32) {
                LayerCell& nc = cells[nCells++];
                nc.pslot = pslot;
                for (int k = 0; k < 8; ++k) nc.r[k] = 0.f;
                nc.r[oct] = radM;
            }
        };
        auto queryCell = [&](const LayerCell* cells, int nCells, int pslot, int oct) -> float {
            for (int c = 0; c < nCells; ++c)
                if (cells[c].pslot == pslot) return cells[c].r[oct];
            return 0.f;
        };

        auto runFitPass = [&](int pass) {
            for (int i = 0; i < W->nFit; ++i) {
                FitEnt& e = W->fit[i];
                if (e.grp >= kFitAxial || e.slot < 0 || e.slot >= n) continue;
                const int ePass = e.isAccessory ? 2 : (e.layer == 1 ? 1 : 0);
                if (ePass != pass) continue;
                float scY = 1.f, scZ = 1.f;
                float woBody[3] = {}, woCloth[3] = {};
                bool haveParent = false;
                const float* P = nullptr;
                if (e.pslot >= 0 && e.pslot < n) {
                    haveParent = true;
                    P = G(e.pslot);
                    if (std::isfinite(P[9]) && P[9] > 0.35f && P[9] < 4.f) scY = P[9];
                    if (std::isfinite(P[10]) && P[10] > 0.35f && P[10] < 4.f) scZ = P[10];
                    if (anySwing && W->garmentFollow > 1e-4f) {
                        if (e.spA >= 0) bs_physics::sampleSpring(swing, e.spA, e.spB, e.fw * W->garmentFollow, woBody);
                        if (e.spCloth >= 0 && e.clothW > 1e-4f)
                            bs_physics::sampleSpring(swing, e.spCloth, -1, e.clothW * W->garmentFollow, woCloth);
                    }
                }
                float* d = L(e.slot);
                if (!e.seen) {
                    e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];
                    e.bs[0] = d[8], e.bs[1] = d[9], e.bs[2] = d[10];
                } else {
                    const float estOff[3] = {e.lt[0] - e.bt[0], e.lt[1] - e.bt[1], e.lt[2] - e.bt[2]};
                    guardBlendBase(d + 4, estOff, e.lt, e.bt, e.seen);
                    if (d[8] != e.ls[0] || d[9] != e.ls[1] || d[10] != e.ls[2])
                        e.bs[0] = d[8], e.bs[1] = d[9], e.bs[2] = d[10];
                }

                // Per-drawable isolated morph-vector garment sizing: size + bellyWeight*belly - hipPuffWeight*hips
                const float factor = e.sizeFrac + e.bellyW * e.bellyFrac - e.hipPuffW * e.hipFrac;
                float mx = e.bt[0], my = e.bt[1], mz = e.bt[2];
                float ns[3] = {e.bs[0], e.bs[1], e.bs[2]};
                if (e.hasRest && std::fabs(factor) > 1e-4f) {
                    float offT[3] = {
                        (e.bt[0] - e.restT[0]) * factor,
                        (e.bt[1] - e.restT[1]) * factor,
                        (e.bt[2] - e.restT[2]) * factor,
                    };
                    const float capT = (factor < 0.f) ? 0.12f : 0.095f;
                    const float lenT = vlen(offT);
                    if (std::isfinite(lenT) && lenT > capT) {
                        const float sc = capT / lenT;
                        offT[0] *= sc; offT[1] *= sc; offT[2] *= sc;
                    } else if (!std::isfinite(lenT)) {
                        offT[0] = offT[1] = offT[2] = 0.f;
                    }
                    mx += offT[0]; my += offT[1]; mz += offT[2];
                    for (int a = 0; a < 3; ++a) {
                        const float ds = (e.bs[a] - e.restS[a]) * factor;
                        const float cs = std::isfinite(ds) ? std::min(0.25f, std::max(-0.25f, ds)) : 0.f;
                        if (e.bs[a] + cs > 0.25f) ns[a] = e.bs[a] + cs;
                    }
                }

                // World-space radial clearance (parent-scale compensated) + layer separation
                const float by = my * scY, bz = mz * scZ;
                const float len = std::sqrt(by * by + bz * bz);
                if (!std::isfinite(len)) continue;
                const int li = (e.layer == 2) ? 1 : 0;
                const float ul = len < 0.01f ? 1.f : len;
                float o = len < 0.01f ? 0.f : W->fitOff[li][e.grp];
                const float thr = (e.layer == 2) ? 0.24f : 0.26f;
                if (W->fitDamp[li][e.grp] > 0.f && len > thr && o > 0.f)
                    o = std::max(0.f, o - (len - thr) * W->fitDamp[li][e.grp]);
                if (len >= 0.01f) o += e.layerOff;
                if (flex > 0.05f && len >= 0.01f && e.layerOff >= -0.002f) {
                    // Extra bend clearance for folded hips/glutes/knees in crouch/sit
                    if (e.layer == 2 && (e.grp == 2 || e.grp == 3)) o += 0.008f * flex;
                    if (!e.explicitSizeZero &&
                        (e.skinRef == bs_garments::SR_BUTT_L || e.skinRef == bs_garments::SR_BUTT_R ||
                         e.skinRef == bs_garments::SR_THIGH_L || e.skinRef == bs_garments::SR_THIGH_R ||
                         e.skinRef == bs_garments::SR_BACK_LO)) {
                        o += 0.005f * flex;
                    }
                    // Trim outer-jacket posterior standoff against chair backrests / car seats
                    if (seated && e.layer == 1 && !e.isAccessory &&
                        (e.skinRef == bs_garments::SR_BACK_LO || e.skinRef == bs_garments::SR_BACK_HI) && o > 0.f) {
                        o *= (1.f - 0.45f * flex);
                    }
                }
                if (W->autoPenEnabled && !e.explicitSizeZero && e.skinRef >= 0 && e.skinRef < bs_garments::SR_COUNT &&
                    e.hasRest && len >= 0.01f) {
                    const float gmRestR = std::sqrt(e.restT[1] * e.restT[1] + e.restT[2] * e.restT[2]);
                    const float gmLocalR = std::sqrt(my * my + mz * mz);
                    const float avgSc = 0.5f * (scY + scZ);
                    const float gmSRest = std::max({0.25f, e.restS[0], e.restS[1], e.restS[2]});
                    const float gmSNow  = std::max({ns[0], ns[1], ns[2]});
                    const float gmSRel  = (gmSNow > gmSRest) ? (gmSNow - gmSRest) / gmSRest : 0.f;
                    const float gmTRel  = (gmLocalR + std::max(0.f, o) / std::max(0.35f, avgSc) - gmRestR) / std::max(0.05f, gmRestR);
                    const float gmRel   = std::max(gmTRel, gmSRel * 0.85f);
                    const float push    = bs_garments::computeClosedLoopDeficitPushRel(skinRel[e.skinRef], gmRel, gmRestR, avgSc, e.closedLoopRatio);
                    o += push;
                    if (push > 0.004f) {
                        const float sAssist = std::min(0.22f, push * 1.4f);
                        ns[1] = std::min(e.bs[1] + 0.30f, ns[1] + sAssist);
                        ns[2] = std::min(e.bs[2] + 0.30f, ns[2] + sAssist);
                    }
                }

                // Strict inter-layer radial ordering (same parent bone, same octant)
                if (len >= 0.03f) {
                    const int oct = octantOf(by, bz);
                    if (pass == 0 && e.layer == 0 && e.layerOff >= -0.002f) {
                        recordCell(innerCells, nInnerCells, e.pslot, oct, len + o);
                    } else if (pass == 1 && e.layerOff >= -0.002f) {
                        const float innerR = queryCell(innerCells, nInnerCells, e.pslot, oct);
                        if (innerR > 0.03f) {
                            const float minGap = e.isOpenFront ? 0.005f : 0.008f;
                            const float need = (innerR + minGap) - (len + o);
                            if (need > 0.f) o += std::min(0.035f, need);
                        }
                        recordCell(outerCells, nOuterCells, e.pslot, oct, len + o);
                    } else if (pass == 2) {
                        const float surfR = std::max(queryCell(innerCells, nInnerCells, e.pslot, oct),
                                                     queryCell(outerCells, nOuterCells, e.pslot, oct));
                        // Layer-4 accessory radial separation: stay strictly outside both inner & outer layers.
                        const float accGap = e.isBackGear ? 0.014f : (e.isWaistGear ? 0.012f : 0.010f);
                        if (surfR > 0.03f) {
                            const float need = (surfR + accGap) - (len + o);
                            if (need > 0.f) o += std::min(0.040f, need);
                        }
                        // Back-gear posterior -Y standoff: center-pivoted backpack roots on skel_spine2/3 shift
                        // backward behind expanded fat backs & outer jackets even when the root is near the body.
                        if (e.isBackGear && len < 0.02f) {
                            const float outerExtra = W->autoPenEnabled ? (0.012f + 0.018f * W->gearOverflow) : 0.f;
                            const float backStandoff = outerExtra + 0.014f + 0.018f * W->gearOverflow +
                                                       skinRel[bs_garments::SR_BACK_HI] * 0.045f;
                            const float seatAttn = seated ? (1.f - 0.55f * flex) : 1.f;
                            my -= backStandoff * seatAttn;  // posterior (-Y) so the backpack sits behind the back
                        }
                    }
                }
                if (o < -len * 0.8f) o = -len * 0.8f;

                float jl[3] = {0.f, 0.f, 0.f};
                if (haveParent && anySwing && W->garmentFollow > 1e-4f) {
                    const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
                    if (std::fabs(woBody[0]) + std::fabs(woBody[1]) + std::fabs(woBody[2]) > 1e-6f) {
                        float jb[3];
                        qrot(qc, woBody, jb);
                        for (int a = 0; a < 3; ++a) jl[a] += std::fabs(P[8 + a]) > 1e-3f ? jb[a] / P[8 + a] : 0.f;
                    }
                    if (std::fabs(woCloth[0]) + std::fabs(woCloth[1]) + std::fabs(woCloth[2]) > 1e-6f) {
                        float jc[3], jcOut[3];
                        qrot(qc, woCloth, jc);
                        for (int a = 0; a < 3; ++a) jc[a] = std::fabs(P[8 + a]) > 1e-3f ? jc[a] / P[8 + a] : 0.f;
                        bs_physics::projectOutwardClothSway(jc, by, bz, jcOut);
                        jl[0] += jcOut[0]; jl[1] += jcOut[1]; jl[2] += jcOut[2];
                    }
                    if (!std::isfinite(jl[0] + jl[1] + jl[2])) jl[0] = jl[1] = jl[2] = 0.f;
                }

                const float nt[3] = {
                    mx + jl[0],
                    my + (by / ul) * o / scY + jl[1],
                    mz + (bz / ul) * o / scZ + jl[2],
                };
                if (!std::isfinite(nt[0] + nt[1] + nt[2] + ns[0] + ns[1] + ns[2])) continue;
                d[4] = nt[0], d[5] = nt[1], d[6] = nt[2];
                d[8] = ns[0], d[9] = ns[1], d[10] = ns[2];
                memcpy(e.lt, nt, 12);
                memcpy(e.ls, ns, 12);
                e.seen = wroteFit = true;
            }
        };
        runFitPass(0);
        runFitPass(1);
        if (W->autoGearFit) runFitPass(2);  // Layer-4 accessory anti-clip only under Auto Gear & Props Fit
    }
    if (wroteFit) { wroteAny = true; upd(skel); }

    // ---- Stage 7: Geometric 26-bone arm collision + natural forearm hang + Phone IK + loose-sleeve fmap write -----
    const bool needArms = !ragdoll && (W->armCollOn || W->minOutRad > 1e-4f || W->autoWidthRad > 1e-4f);
    const bool needPhoneIk = phoneUp && W->phValid;
    bool wroteArms = false;
    if (needArms && W->arm[0] >= 0 && W->arm[0] < n && W->arm[1] >= 0 && W->arm[1] < n &&
        W->fore[0] >= 0 && W->fore[0] < n && W->fore[1] >= 0 && W->fore[1] < n) {
        const float* Pl = G(W->arm[0]) + 4;
        const float* Pr = G(W->arm[1]) + 4;
        float lat[2] = {Pl[0] - Pr[0], Pl[1] - Pr[1]};
        const float ll = std::sqrt(lat[0] * lat[0] + lat[1] * lat[1]);
        if (std::isfinite(ll) && ll >= 0.05f) {
            lat[0] /= ll; lat[1] /= ll;
            const float armDt = ps.phys.prevDt > 0.f ? ps.phys.prevDt : (1.f / 60.f);
            for (int k = 0; k < 2; ++k) {
                if (needPhoneIk && k == pk) { W->armQSeen[k] = false; ps.sleeveForeValid[k] = false; continue; }
                const float* P = G(W->arm[k]) + 4;
                const float* F = G(W->fore[k]) + 4;
                const float* H = (W->hand[k] >= 0 && W->hand[k] < n) ? (G(W->hand[k]) + 4) : F;
                bs_arms::ArmInput in;
                memcpy(in.shoulder, P, 12);
                memcpy(in.elbow, F, 12);
                memcpy(in.hand, H, 12);
                const float sgn = k == 0 ? 1.f : -1.f;
                in.latOut[0] = lat[0] * sgn;
                in.latOut[1] = lat[1] * sgn;
                in.armRadius = W->armRadius;
                in.gapMeters = W->armGapM;
                in.minOutRad = W->minOutRad;
                in.autoWidthRad = W->autoWidthRad;
                in.postureFlex = flex;
                in.inVehicle = inVeh;
                in.interacting = interacting;
                in.enabled = W->armCollOn;

                bs_arms::ColliderSample cs[bs_arms::kColliderCount];
                int ncs = 0;
                if (in.enabled) {
                    for (int c = 0; c < W->nColl[k]; ++c) {
                        const int csl = W->coll[k][c].slot;
                        if (csl < 0 || csl >= n) continue;
                        const float* cg = G(csl) + 4;
                        if (!std::isfinite(cg[0] + cg[1] + cg[2])) continue;
                        cs[ncs].pos[0] = cg[0]; cs[ncs].pos[1] = cg[1]; cs[ncs].pos[2] = cg[2];
                        cs[ncs].radius = W->coll[k][c].radius;
                        cs[ncs].zBand = W->coll[k][c].zBand;
                        cs[ncs].zone = W->coll[k][c].zone;
                        cs[ncs].valid = true;
                        ++ncs;
                    }
                }
                const float ang = bs_arms::solveArmOutRad(in, cs, ncs, ps.armSmooth[k], armDt, ragdoll);
                if (ang <= 1e-4f) {
                    W->armQSeen[k] = false;
                    W->foreQSeen[k] = false;
                    ps.sleeveForeValid[k] = false;
                    continue;
                }

                float* la = L(W->arm[k]);
                memcpy(W->armBq[k], la, 16);
                const float a[3] = {F[0] - P[0], F[1] - P[1], F[2] - P[2]};
                const float al = vlen(a);
                if (!std::isfinite(al) || al < 0.05f) continue;
                const float au[3] = {a[0] / al, a[1] / al, a[2] / al};
                const float sd = std::sin(ang);
                const float tgt[3] = {au[0] + in.latOut[0] * sd, au[1] + in.latOut[1] * sd, au[2]};
                float r[4], Qw[4], lqc[4], qp[4], inv[4], nQw[4], nQl[4];
                arc(au, tgt, r);
                memcpy(Qw, G(W->arm[k]), 16);
                lqc[0] = -la[0], lqc[1] = -la[1], lqc[2] = -la[2], lqc[3] = la[3];
                qmul(Qw, lqc, qp);
                inv[0] = -qp[0], inv[1] = -qp[1], inv[2] = -qp[2], inv[3] = qp[3];
                qmul(r, Qw, nQw);
                qmul(inv, nQw, nQl);
                if (!std::isfinite(nQl[0] + nQl[1] + nQl[2] + nQl[3])) continue;
                memcpy(la, nQl, 16);
                memcpy(W->armLq[k], nQl, 16);
                W->armQSeen[k] = wroteArms = true;

                // Natural forearm gravity counter-relaxation (keeps hands hanging straight down cleanly)
                const bool haveFore = (W->fore[k] >= 0 && W->fore[k] < n);
                const float relax = haveFore ? bs_arms::solveForearmRelaxRad(in, ang, cs, ncs, armDt, ps.foreSmooth[k], ragdoll) : 0.f;
                if (haveFore && relax > 1e-4f) {
                    const float f0[3] = {H[0] - F[0], H[1] - F[1], H[2] - F[2]};
                    const float fl0 = vlen(f0);
                    if (std::isfinite(fl0) && fl0 >= 0.05f) {
                        float f1[3];
                        qrot(r, f0, f1);
                        const float f1l = vlen(f1);
                        if (std::isfinite(f1l) && f1l >= 0.05f) {
                            const float f1u[3] = {f1[0] / f1l, f1[1] / f1l, f1[2] / f1l};
                            const float sf = std::sin(relax);
                            const float tgtF[3] = {f1u[0] - in.latOut[0] * sf, f1u[1] - in.latOut[1] * sf, f1u[2]};
                            float rf[4];
                            arc(f1u, tgtF, rf);
                            float* lf = L(W->fore[k]);
                            memcpy(W->foreBq[k], lf, 16);
                            float Qf0[4];
                            memcpy(Qf0, G(W->fore[k]), 16);
                            const float lfc[4] = {-lf[0], -lf[1], -lf[2], lf[3]};
                            float Qp0[4], Qp1[4], Qp1c[4], Qf1[4], Qf2[4], nFl[4];
                            qmul(Qf0, lfc, Qp0);
                            qmul(r, Qp0, Qp1);
                            Qp1c[0] = -Qp1[0], Qp1c[1] = -Qp1[1], Qp1c[2] = -Qp1[2], Qp1c[3] = Qp1[3];
                            qmul(r, Qf0, Qf1);
                            qmul(rf, Qf1, Qf2);
                            qmul(Qp1c, Qf2, nFl);
                            if (std::isfinite(nFl[0] + nFl[1] + nFl[2] + nFl[3])) {
                                memcpy(lf, nFl, 16);
                                memcpy(W->foreLq[k], nFl, 16);
                                W->foreQSeen[k] = true;
                                memcpy(ps.sleeveForeQ[k], nFl, 16);
                                ps.sleeveForeValid[k] = true;
                                if (frame && fmap) {
                                    if (float* ffq = fmapQuatPtr(frame, fmap, W->foreBone[k], 0))
                                        if (memcmp(ffq, W->foreBq[k], 16) == 0) memcpy(ffq, nFl, 16);
                                }
                            } else {
                                W->foreQSeen[k] = false;
                                ps.sleeveForeValid[k] = false;
                            }
                        } else {
                            W->foreQSeen[k] = false;
                            ps.sleeveForeValid[k] = false;
                        }
                    } else {
                        W->foreQSeen[k] = false;
                        ps.sleeveForeValid[k] = false;
                    }
                } else {
                    W->foreQSeen[k] = false;
                    ps.sleeveForeValid[k] = false;
                }

                // Cache & write into current pose frame for cloth/loose-sleeve propagation
                // (with exact pre-compare guards matching hw_disasm.txt:264-270, 325-341)
                const float preArmT[3] = {la[4], la[5], la[6]};
                float preForeT[3] = {};
                if (haveFore) memcpy(preForeT, L(W->fore[k]) + 4, 12);
                memcpy(ps.sleeveArmQ[k], nQl, 16);
                memcpy(ps.sleeveArmT[k], preArmT, 12);
                if (haveFore) memcpy(ps.sleeveForeT[k], preForeT, 12);
                if (frame && fmap) {
                    if (float* fq = fmapQuatPtr(frame, fmap, W->armBone[k], 0))
                        if (memcmp(fq, W->armBq[k], 16) == 0) memcpy(fq, nQl, 16);
                    if (float* ft = fmapTransPtr(frame, fmap, W->armBone[k], 0))
                        if (std::fabs(ft[0] - preArmT[0]) < 1e-5f && std::fabs(ft[1] - preArmT[1]) < 1e-5f && std::fabs(ft[2] - preArmT[2]) < 1e-5f)
                            memcpy(ft, preArmT, 12);
                    if (haveFore)
                        if (float* ff = fmapTransPtr(frame, fmap, W->foreBone[k], 0))
                            if (std::fabs(ff[0] - preForeT[0]) < 1e-5f && std::fabs(ff[1] - preForeT[1]) < 1e-5f && std::fabs(ff[2] - preForeT[2]) < 1e-5f)
                                memcpy(ff, preForeT, 12);
                }
            }
            if (wroteArms) {
                ps.armBone[0] = W->armBone[0]; ps.armBone[1] = W->armBone[1];
                ps.foreBone[0] = W->foreBone[0]; ps.foreBone[1] = W->foreBone[1];
                ps.sleeveValid.store(true, std::memory_order_release);
                upd(skel);
            } else {
                ps.sleeveValid.store(false, std::memory_order_relaxed);
            }
        }
    } else {
        for (int k = 0; k < 2; ++k) {
            W->armQSeen[k] = false;
            if (!(needPhoneIk && k == pk)) W->foreQSeen[k] = false;
            ps.sleeveForeValid[k] = false;
        }
        ps.sleeveValid.store(false, std::memory_order_relaxed);
    }

    if (needPhoneIk) {
        const int sa = W->arm[pk], sf = W->fore[pk], shnd = W->hand[pk];
        if (sa >= 0 && sa < n && sf >= 0 && sf < n && shnd >= 0 && shnd < n) {
            memcpy(W->armBq[pk], L(sa), 16);
            memcpy(W->foreBq[pk], L(sf), 16);
            memcpy(W->handBq[pk], L(shnd), 16);
            bool solved = false;
            for (int iter = 0; iter < 2; ++iter) {
                float P[3], F[3], E[3], Qp[4], Qf[4];
                memcpy(P, G(sa) + 4, 12), memcpy(F, G(sf) + 4, 12), memcpy(E, G(shnd) + 4, 12);
                memcpy(Qp, G(sa), 16), memcpy(Qf, G(sf), 16);
                const float a[3] = {F[0] - P[0], F[1] - P[1], F[2] - P[2]};
                const float b[3] = {E[0] - F[0], E[1] - F[1], E[2] - F[2]};
                const float th[3] = {H0[0] - P[0], H0[1] - P[1], H0[2] - P[2]};
                const float l1 = vlen(a), l2 = vlen(b);
                float dist = vlen(th);
                if (l1 < 1e-3f || l2 < 1e-3f || dist < 1e-3f) break;
                const float reach = (l1 + l2) * 0.998f;
                const float dir[3] = {th[0] / dist, th[1] / dist, th[2] / dist};
                if (dist > reach) dist = reach;
                const float ad = a[0] * dir[0] + a[1] * dir[1] + a[2] * dir[2];
                float pole[3] = {a[0] - dir[0] * ad, a[1] - dir[1] * ad, a[2] - dir[2] * ad};
                float pl = vlen(pole);
                if (pl < 1e-4f) {
                    const float bd = b[0] * dir[0] + b[1] * dir[1] + b[2] * dir[2];
                    pole[0] = -(b[0] - dir[0] * bd), pole[1] = -(b[1] - dir[1] * bd), pole[2] = -(b[2] - dir[2] * bd);
                    pl = vlen(pole);
                    if (pl < 1e-5f) break;
                }
                const float x = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
                const float y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
                const float nf1[3] = {dir[0] * x + pole[0] / pl * y, dir[1] * x + pole[1] / pl * y, dir[2] * x + pole[2] / pl * y};
                const float nf2[3] = {dir[0] * dist - nf1[0], dir[1] * dist - nf1[1], dir[2] * dist - nf1[2]};
                float r1[4], r2[4], b1[3], nQp[4], nQf[4], t[4];
                arc(a, nf1, r1); qrot(r1, b, b1); arc(b1, nf2, r2);
                qmul(r1, Qp, nQp); qmul(r1, Qf, t); qmul(r2, t, nQf);
                float* la = L(sa); float* lf = L(sf); float* lh = L(shnd);
                float qp[4], inv[4], oa[4], of[4], oh[4];
                const float lac[4] = {-la[0], -la[1], -la[2], la[3]};
                qmul(Qp, lac, qp);
                inv[0] = -qp[0], inv[1] = -qp[1], inv[2] = -qp[2], inv[3] = qp[3];
                qmul(inv, nQp, oa);
                inv[0] = -nQp[0], inv[1] = -nQp[1], inv[2] = -nQp[2], inv[3] = nQp[3];
                qmul(inv, nQf, of);
                inv[0] = -nQf[0], inv[1] = -nQf[1], inv[2] = -nQf[2], inv[3] = nQf[3];
                qmul(inv, Qh0, oh);
                if (!std::isfinite(oa[0] + oa[1] + oa[2] + oa[3] + of[0] + of[1] + of[2] + of[3] + oh[0] + oh[1] + oh[2] + oh[3])) break;
                memcpy(la, oa, 16), memcpy(lf, of, 16), memcpy(lh, oh, 16);
                upd(skel);
                solved = true;
            }
            if (solved) {
                memcpy(W->armLq[pk], L(sa), 16);
                memcpy(W->foreLq[pk], L(sf), 16);
                memcpy(W->handLq[pk], L(shnd), 16);
                W->armQSeen[pk] = W->foreQSeen[pk] = W->handQSeen[pk] = true;
                for (int i = 0; i < W->nph[pk]; ++i) {
                    const int psl = W->ph[pk][i];
                    if (psl >= 0 && psl < n) memcpy(const_cast<float*>(G(psl)), W->phOrig[i], 48);
                }
            }
        }
    }

    // Hand-prop socket protection: preserve ph/ik/oh/wh/hh prop sockets cleanly without drift
    // while interacting with objects/weapons/props/NPCs or on the phone — re-pin them to the
    // captures taken above so pose-job / copy-job blending never walks them off the hand.
    if ((phoneUp || interacting) && W->phValid) {
        bool wroteProps = false;
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < W->nph[k]; ++i) {
                const int psl = W->ph[k][i];
                if (psl >= 0 && psl < n) {
                    memcpy(const_cast<float*>(G(psl)), W->phOrig[i], 48);
                    wroteProps = true;
                }
            }
        if (wroteProps) upd(skel);
    }
}

void poseCallback(uintptr_t skel) {
    __try {
        for (int i = 0; i < kMaxPeds; ++i) {
            if (g_slots[i].skel.load(std::memory_order_acquire) == skel) {
                runPoseSlot(g_slots[i], skel);
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        for (int i = 0; i < kMaxPeds; ++i) {
            g_slots[i].ring.live.store(nullptr, std::memory_order_release);
            g_slots[i].skel.store(0, std::memory_order_release);
        }
        g_anyJobActive.store(false, std::memory_order_release);
        g_poseFault.store(1);
    }
}

void poseJobCallback(uintptr_t job) {
    if (!g_anyJobActive.load(std::memory_order_relaxed)) return;
    __try {
        const uintptr_t skel = *reinterpret_cast<const uintptr_t*>(job + 0x30);
        if (!skel) return;
        for (int i = 0; i < kMaxPeds; ++i) {
            PedSlot& ps = g_slots[i];
            if (ps.skel.load(std::memory_order_acquire) == skel) {
                ps.hlMap.store(*reinterpret_cast<const uintptr_t*>(job + 0x38), std::memory_order_relaxed);
                ps.hlOwner.store(*reinterpret_cast<const uintptr_t*>(job + 0x40), std::memory_order_relaxed);
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_anyJobActive.store(false, std::memory_order_release);
        g_poseFault.store(1);
    }
}

void hlCopyJobImpl(uintptr_t job) {
    const uintptr_t owner = *reinterpret_cast<const uintptr_t*>(job + 0x58);
    if (owner < 0x10000) return;
    if (!*reinterpret_cast<const uint8_t*>(job + 0x40)) return;
    PedSlot* ps = nullptr;
    for (int i = 0; i < kMaxPeds; ++i) {
        if (g_slots[i].hlOwner.load(std::memory_order_relaxed) == owner) { ps = &g_slots[i]; break; }
    }
    if (!ps) return;
    const uintptr_t to = *reinterpret_cast<const uintptr_t*>(job + 0x28);
    const uintptr_t from = *reinterpret_cast<const uintptr_t*>(job + 0x30);
    const uintptr_t map = ps->hlMap.load(std::memory_order_relaxed);
    const size_t lim = *reinterpret_cast<const uint32_t*>(job + 0x50);
    float* zt = hlFrameZ(to, map, lim);
    const float* zf = hlFrameZ(from, map, lim);
    if (!zt || !zf || lim < 16) return;
    const float lift = ps->hlNow.load(std::memory_order_relaxed);
    const float vt = *zt, vf = *zf;
    int role = 1;  // 1 output, 2 stored state, 3 movement input
    if (slIsWork(*ps, to)) {
        role = 3;
        ps->hlState.store(from, std::memory_order_relaxed);
    } else if (to == ps->hlState.load(std::memory_order_relaxed))
        role = 2;
    if (role == 3) {
        float had = 0.f;
        if (memcmp(&vt, &vf, 4) == 0) { SlotLock lk(ps->hlLock); had = slFrGet(*ps, from, vf); }
        if (had > 0.f) *zt = vt - had;
        return;
    }
    if (!slIsWork(*ps, from)) return;
    {
        SlotLock lk(ps->hlLock);
        const float had = memcmp(&vt, &vf, 4) == 0 ? slFrGet(*ps, from, vf) : 0.f;
        if (had > 0.f) slFrSet(*ps, to, vt, had);
        else if (lift >= 0.002f && lift <= 0.5f && std::isfinite(vt)) {
            *zt = vt + lift;
            slFrSet(*ps, to, vt + lift, lift);
        } else slFrSet(*ps, to, vt, 0.f);
    }
    // Always-on loose-sleeve arm propagation into cloth/secondary copies (NEVER role == 3!)
    if (ps->sleeveValid.load(std::memory_order_acquire)) {
        for (int k = 0; k < 2; ++k) {
            if (float* fq = fmapQuatPtr(to, map, ps->armBone[k], lim)) memcpy(fq, ps->sleeveArmQ[k], 16);
            if (float* ft = fmapTransPtr(to, map, ps->armBone[k], lim)) memcpy(ft, ps->sleeveArmT[k], 12);
            if (float* ff = fmapTransPtr(to, map, ps->foreBone[k], lim)) memcpy(ff, ps->sleeveForeT[k], 12);
            if (ps->sleeveForeValid[k])
                if (float* ffq = fmapQuatPtr(to, map, ps->foreBone[k], lim)) memcpy(ffq, ps->sleeveForeQ[k], 16);
        }
    }
}

void copyJobCallback(uintptr_t job) {
    if (!g_anyJobActive.load(std::memory_order_relaxed)) return;
    __try {
        hlCopyJobImpl(job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_anyJobActive.store(false, std::memory_order_release);
        g_poseFault.store(1);
    }
}

// ============================================================================================
//  Binding a PedSlot's PoseWorld (UI fiber only)
// ============================================================================================
bool bindPedWorld(PedSlot& ps, uintptr_t ped, int who, const Shape& sh,
                  const bs_garments::EffectiveFit& ef, bool isPlayer, float hipShare, double now,
                  bool* outIncomplete = nullptr) {
    (void)now;
    if (outIncomplete) *outIncomplete = false;
    Skel s;
    if (!openSkel(ped, s)) return false;
    const uint64_t subHash = computeSubHash(s.obj);
    PoseWorld* live = ps.ring.live.load(std::memory_order_acquire);
    PoseWorld* W = ps.ring.fresh();
    W->skel = s.obj;
    W->subHash = subHash;
    W->slots = s.n;
    W->who = who;
    const bool sameLayout = (live && live->slots == s.n && (live->skel == s.obj || (subHash && live->subHash == subHash)));
    auto idx = [&](const char* nm) { return boneIndex(s.obj, nm); };

    // Always bind leg slots for geometric crouch/sit posture detection (even when hipShare == 0)
    {
        const char* ln[2][3] = {{"skel_l_thigh", "skel_l_calf", "skel_l_foot"}, {"skel_r_thigh", "skel_r_calf", "skel_r_foot"}};
        for (int k = 0; k < 2; ++k)
            for (int j = 0; j < 3; ++j)
                W->legSlot[k][j] = slotOf(s, idx(ln[k][j]));
    }
    // Stage 1: standing height
    if (hipShare >= 0.01f) {
        const int rootSl = slotOf(s, idx("skel_root"));
        const char* ln[2][3] = {{"skel_l_thigh", "skel_l_calf", "skel_l_foot"}, {"skel_r_thigh", "skel_r_calf", "skel_r_foot"}};
        bool ok = rootSl >= 0;
        for (int k = 0; k < 2 && ok; ++k)
            for (int j = 0; j < 3 && ok; ++j)
                if ((W->hlLeg[k][j] = slotOf(s, idx(ln[k][j]))) < 0) ok = false;
        if (ok) {
            W->hlSlot = rootSl;
            W->hlOff = std::min(0.90f, std::max(0.f, hipShare));
            if (sameLayout && live->hlSlot == rootSl && live->hlSeen) {
                W->hlSeen = true;
                memcpy(W->hlLast, live->hlLast, 12);
            }
        }
    }

    // Stage 2: face shape + full 0..200% faceFat (no premature 100% clamp on fat additions!)
    if (anyFace(sh)) {
        float el[3], er[3], hd[3], nk[3];
        if (worldPos(s.obj, idx("fb_l_eyeball"), el) && worldPos(s.obj, idx("fb_r_eyeball"), er) &&
            worldPos(s.obj, idx("skel_head"), hd) && worldPos(s.obj, idx("skel_neck1"), nk)) {
            auto norm = [](float* v) {
                const float l = vlen(v);
                if (!(l > 1e-6f)) return false;
                v[0] /= l, v[1] /= l, v[2] /= l;
                return true;
            };
            float side[3] = {el[0] - er[0], el[1] - er[1], el[2] - er[2]};
            float up[3] = {hd[0] - nk[0], hd[1] - nk[1], hd[2] - nk[2]};
            if (norm(side)) {
                const float du = up[0] * side[0] + up[1] * side[1] + up[2] * side[2];
                for (int i = 0; i < 3; ++i) up[i] -= side[i] * du;
                if (norm(up)) {
                    float fwd[3] = {side[1] * up[2] - side[2] * up[1], side[2] * up[0] - side[0] * up[2], side[0] * up[1] - side[1] * up[0]};
                    const float em[3] = {(el[0] + er[0]) / 2 - hd[0], (el[1] + er[1]) / 2 - hd[1], (el[2] + er[2]) / 2 - hd[2]};
                    if (fwd[0] * em[0] + fwd[1] * em[1] + fwd[2] * em[2] < 0) fwd[0] = -fwd[0], fwd[1] = -fwd[1], fwd[2] = -fwd[2];
                    const float* dir[3] = {side, up, fwd};
                    auto entry = [&](const char* bone) -> FaceEnt* {
                        const int b = idx(bone), slot = slotOf(s, b);
                        if (slot < 0) return nullptr;
                        for (int i = 0; i < W->nFace; ++i)
                            if (W->face[i].slot == slot) return &W->face[i];
                        if (W->nFace >= kMaxFaceEnt) return nullptr;
                        FaceEnt& e = W->face[W->nFace++];
                        e.slot = slot, e.bone = b;
                        if (sameLayout)
                            for (int i = 0; i < live->nFace; ++i)
                                if (live->face[i].slot == slot && live->face[i].seen) {
                                    memcpy(e.lt, live->face[i].lt, 12); memcpy(e.bt, live->face[i].bt, 12);
                                    memcpy(e.ls, live->face[i].ls, 12); memcpy(e.bs, live->face[i].bs, 12);
                                    e.seen = true;
                                }
                        return &e;
                    };
                    const bool hasExplicitFaceFat = (sh.faceFat[0] > 0.01f || sh.faceFat[1] > 0.01f || sh.faceFat[2] > 0.01f);
                    float autoCk = 0.f, autoJw = 0.f, autoCh = 0.f;
                    if (!hasExplicitFaceFat && sh.autoFit) {
                        const float af = avgFat(sh);
                        if (af > 45.f) {
                            const float t = std::min(1.f, (af - 45.f) / 205.f);
                            autoCk = 0.50f * t; // up to 100% cheek fullness when user never touched faceFat
                            autoJw = 0.35f * t; // subtle jowls / neck width
                            autoCh = 0.55f * t; // natural chin fullness
                        }
                    }
                    const float fatCk = hasExplicitFaceFat ? std::min(1.f, std::max(0.f, sh.faceFat[0] / 200.f)) : autoCk;
                    const float fatJw = hasExplicitFaceFat ? std::min(1.f, std::max(0.f, sh.faceFat[1] / 200.f)) : autoJw;
                    const float fatCh = hasExplicitFaceFat ? std::min(1.f, std::max(0.f, sh.faceFat[2] / 200.f)) : autoCh;
                    auto faceValWithFat = [&](int c) -> float {
                        float pct = std::min(100.f, std::max(-100.f, sh.face[c]));
                        const char* k = kFace[c].key;
                        if (!strcmp(k, "cheek_s")) pct += 100.f * fatCk;
                        else if (!strcmp(k, "cheek_o")) pct += 100.f * fatCk;
                        else if (!strcmp(k, "jaw_w")) pct += 85.f * fatJw;
                        else if (!strcmp(k, "jaw_s")) pct += 70.f * fatJw;
                        else if (!strcmp(k, "jaw_u")) pct -= 35.f * fatJw;
                        else if (!strcmp(k, "chin_s")) pct += 80.f * fatCh;
                        else if (!strcmp(k, "chin_f")) pct += 70.f * fatCh;
                        else if (!strcmp(k, "chin_u")) pct -= 60.f * fatCh;
                        else if (!strcmp(k, "throat")) pct += 45.f * fatCh;
                        else if (!strcmp(k, "neck_w")) pct += 40.f * fatJw;
                        // Keep head_* and eye_* strictly within adults-only lo..hi caps;
                        // allow cheeks/jaw/chin/throat/neck_w up to 1.5x when faceFat > 100%.
                        const bool isFatSoft = (strcmp(k, "cheek_s") == 0 || strcmp(k, "cheek_o") == 0 ||
                                                strcmp(k, "jaw_w") == 0 || strcmp(k, "jaw_s") == 0 || strcmp(k, "jaw_u") == 0 ||
                                                strcmp(k, "chin_s") == 0 || strcmp(k, "chin_f") == 0 || strcmp(k, "chin_u") == 0 ||
                                                strcmp(k, "throat") == 0 || strcmp(k, "neck_w") == 0);
                        const float capMult = (isFatSoft && (fatCk > 0.5f || fatJw > 0.5f || fatCh > 0.5f)) ? 1.5f : 1.0f;
                        return std::min(kFace[c].hi * capMult, std::max(kFace[c].lo * capMult, faceValue(c, pct)));
                    };
                    for (int c = 0; c < NF; ++c) {
                        const float v = faceValWithFat(c);
                        if (v == 0.f) continue;
                        for (int k = 0; k < 2; ++k) {
                            if (!kFace[c].bone[k]) continue;
                            FaceEnt* e = entry(kFace[c].bone[k]);
                            if (!e) continue;
                            const int kind = kFace[c].kind;
                            if (kind == F_ALL) {
                                for (float& x : e->s) x *= 1.f + v;
                            } else if (kind <= F_FWD) {
                                float q[4];
                                if (!worldRot(s.obj, e->bone, q)) continue;
                                int best = 0; float bd = -1.f;
                                for (int a = 0; a < 3; ++a) {
                                    const float ax[3] = {a == 0 ? 1.f : 0.f, a == 1 ? 1.f : 0.f, a == 2 ? 1.f : 0.f};
                                    float wv[3]; qrot(q, ax, wv);
                                    const float d = std::fabs(wv[0] * dir[kind][0] + wv[1] * dir[kind][1] + wv[2] * dir[kind][2]);
                                    if (d > bd) bd = d, best = a;
                                }
                                e->s[best] *= 1.f + v;
                            } else {
                                float q[4];
                                if (!worldRot(s.obj, parentOf(s, e->bone), q)) continue;
                                const float* want = dir[kind == F_MBACK ? 2 : kind - F_MSIDE];
                                const float sg = (kind == F_MSIDE && k == 1) || kind == F_MBACK ? -1.f : 1.f;
                                const float wv[3] = {want[0] * v * sg, want[1] * v * sg, want[2] * v * sg};
                                const float qc[4] = {-q[0], -q[1], -q[2], q[3]};
                                float lv[3]; qrot(qc, wv, lv);
                                if (!std::isfinite(lv[0] + lv[1] + lv[2])) continue;
                                for (int i = 0; i < 3; ++i) e->t[i] += lv[i];
                            }
                        }
                    }
                }
            }
        }
    }

    // Stage 3: Volume scaling (moderated spine depth, tapered forearms/calves, exact 1.0x head/hands/feet)
    const float ov = fatOverflow(sh);
    const EffVol ev = effectiveVolume(sh, who);
    const float w = ev.widthPct * 0.01f;
    const float d = ev.depthPct * 0.01f;
    const float lo = ev.lowerPct * 0.01f;
    if (std::fabs(w - 1.f) > 0.002f || std::fabs(d - 1.f) > 0.002f || std::fabs(lo - 1.f) > 0.002f) {
        auto addVol = [&](const char* name, uint8_t role, float sSide, float sFwd, bool footAxes = false) {
            if (W->nVol >= kMaxVolEnt) return;
            const int b = idx(name), slot = slotOf(s, b);
            if (slot < 0) return;
            VolEnt& e = W->vol[W->nVol++];
            e.slot = slot;
            e.role = role;
            if (role < 13) W->volHas[role] = true;
            if (footAxes) { e.s[0] = sFwd; e.s[1] = 1.f; e.s[2] = sSide; }
            else          { e.s[0] = 1.f;  e.s[1] = sFwd; e.s[2] = sSide; }
            if (sameLayout)
                for (int i = 0; i < live->nVol; ++i)
                    if (live->vol[i].slot == slot && live->vol[i].seen) {
                        memcpy(e.ls, live->vol[i].ls, 12); memcpy(e.bs, live->vol[i].bs, 12);
                        e.seen = true;
                    }
        };
        const float pw = w * lo, pd = d * lo;
        const int bPelvis = idx("skel_pelvis"), bSpine0 = idx("skel_spine0");
        const bool spineUnderPelvis = (bPelvis >= 0 && bSpine0 >= 0 && parentOf(s, bSpine0) == bPelvis);
        W->volBaseW = w; W->volBaseD = d; W->volBaseLo = lo;
        W->volSpineUnderPelvis = spineUnderPelvis;
        const float sp0D = 1.f + (d - 1.f) * 1.07f;
        addVol("skel_pelvis", 0, pw, pd);
        addVol("skel_spine0", 1, spineUnderPelvis ? (w / pw) : w, spineUnderPelvis ? (sp0D / pd) : sp0D);
        float curW = w, curD = sp0D;
        if (idx("skel_spine1") >= 0) {
            const float s1W = 1.f + (w - 1.f) * 0.96f, s1D = 1.f + (d - 1.f) * 1.09f;
            addVol("skel_spine1", 2, s1W / curW, s1D / curD);
            curW = s1W, curD = s1D;
        }
        if (idx("skel_spine2") >= 0) {
            const float midW = 1.f + (w - 1.f) * 0.93f, midD = 1.f + (d - 1.f) * 1.06f;
            addVol("skel_spine2", 3, midW / curW, midD / curD);
            curW = midW, curD = midD;
        }
        const float armDrv = std::max({0.f, sh.body[26], sh.body[27] * 0.7f, sh.body[28] * 0.65f, sh.body[29] * 0.65f});
        const float foreDrv = std::max({0.f, sh.body[30], sh.body[31] * 0.7f});
        const float armBoost = std::min(1.f, armDrv / 200.f);
        const float foreBoost = std::min(1.f, foreDrv / 200.f);
        W->volS3W = (who == JASON) ? 0.94f : 0.86f;
        W->volS3D = (who == JASON) ? 1.02f : 0.98f;
        W->volTopK = (who == JASON) ? 0.90f : 0.78f;
        W->volArmK = (who == JASON ? 0.78f : 0.72f) + 0.12f * armBoost;
        W->volForeK = (who == JASON ? 0.56f : 0.48f) + 0.12f * foreBoost;
        if (idx("skel_spine3") >= 0) {
            const float s3W = 1.f + (w - 1.f) * W->volS3W, s3D = 1.f + (d - 1.f) * W->volS3D;
            addVol("skel_spine3", 4, s3W / curW, s3D / curD);
            curW = s3W, curD = s3D;
        }
        if (idx("skel_spine4") >= 0) {
            const float topS = 1.f + ((w + d) * 0.5f - 1.f) * W->volTopK;
            addVol("skel_spine4", 5, topS / curW, topS / curD);
            curW = topS, curD = topS;
        }
        addVol("skel_head", 6, 1.f / curW, 1.f / curD);
        // Smooth arm taper: upperarm -> forearm -> exact 1.00x hand
        const float chestR = std::sqrt(curW * curD);
        const float armTarget = 1.f + (chestR - 1.f) * W->volArmK;
        const float armKeep = armTarget / chestR;
        addVol("skel_l_upperarm", 7, armKeep, armKeep);
        addVol("skel_r_upperarm", 7, armKeep, armKeep);
        float wristAccum = armTarget;
        if (idx("skel_l_forearm") >= 0 && idx("skel_r_forearm") >= 0) {
            const float foreTarget = 1.f + (armTarget - 1.f) * W->volForeK;
            const float foreKeep = foreTarget / armTarget;
            addVol("skel_l_forearm", 8, foreKeep, foreKeep);
            addVol("skel_r_forearm", 8, foreKeep, foreKeep);
            wristAccum = foreTarget;
        }
        const float handKeep = 1.f / wristAccum;
        addVol("skel_l_hand", 9, handKeep, handKeep);
        addVol("skel_r_hand", 9, handKeep, handKeep);
        // Smooth leg taper: pelvis -> thigh -> calf -> exact 1.00x foot
        const float lowerR = std::sqrt(pw * pd);
        float ankleAccum = lowerR;
        if (idx("skel_l_thigh") >= 0 && idx("skel_r_thigh") >= 0) {
            const float thighTarget = 1.f + (lowerR - 1.f) * 0.94f;
            const float thighKeep = thighTarget / lowerR;
            addVol("skel_l_thigh", 10, thighKeep, thighKeep);
            addVol("skel_r_thigh", 10, thighKeep, thighKeep);
            ankleAccum = thighTarget;
        }
        if (idx("skel_l_calf") >= 0 && idx("skel_r_calf") >= 0) {
            const float calfTarget = 1.f + (lowerR - 1.f) * 0.68f;
            const float calfKeep = calfTarget / ankleAccum;
            addVol("skel_l_calf", 11, calfKeep, calfKeep);
            addVol("skel_r_calf", 11, calfKeep, calfKeep);
            ankleAccum = calfTarget;
        }
        const float footKeep = 1.f / ankleAccum;
        addVol("skel_l_foot", 12, footKeep, footKeep, true);
        addVol("skel_r_foot", 12, footKeep, footKeep, true);
    }

    // Stages 4 & 5: Unified per-slot SkinBoneEnt (sculpt + covered-zone tuck + soft-tissue springs)
    for (int z = 0; z < bs_garments::TZ_COUNT; ++z) W->tuckFrac[z] = ef.tuck[z];
    auto getOrAddSkin = [&](int bi, int slot) -> SkinBoneEnt* {
        if (slot < 0) return nullptr;
        for (int i = 0; i < W->nSkin; ++i)
            if (W->skin[i].slot == slot) return &W->skin[i];
        if (W->nSkin >= kMaxSkinEnt) return nullptr;
        SkinBoneEnt& e = W->skin[W->nSkin++];
        e.slot = slot;
        e.pslot = bi >= 0 ? slotOf(s, parentOf(s, bi)) : -1;
        e.hasRest = findRestPose(s.obj, bi, e.restT, e.restS);
        if (sameLayout) {
            for (int j = 0; j < live->nSkin; ++j) {
                if (live->skin[j].slot == slot && live->skin[j].seen) {
                    memcpy(e.bt, live->skin[j].bt, 12);
                    memcpy(e.lt, live->skin[j].lt, 12);
                    memcpy(e.bs, live->skin[j].bs, 12);
                    memcpy(e.ls, live->skin[j].ls, 12);
                    e.seen = true;
                    break;
                }
            }
        }
        return &e;
    };
    auto addSculpt = [&](const char* name, float tx, float ty, float tz, uint8_t kind) {
        if (std::fabs(tx) + std::fabs(ty) + std::fabs(tz) < 1e-4f) return;
        const int bi = idx(name), slot = slotOf(s, bi);
        if (SkinBoneEnt* e = getOrAddSkin(bi, slot)) {
            e->sculpt[0] += tx; e->sculpt[1] += ty; e->sculpt[2] += tz;
            e->sculptKind = kind;
        }
    };
    // Verified spine-local sculpts (X = axial droop, -Y = posterior).
    // Back sculpt attenuates to 0 while covered so rearspine bones never poke through shirts;
    // bellyHang keeps a gentle vertical-only droop (+X) at high fat without pushing forward into fabric.
    const float torsoCovTuck = (ef.covBelly || ef.covChest)
                               ? std::max(ef.tuck[bs_garments::TZ_UNDER], ef.tuck[bs_garments::TZ_CHEST])
                               : 0.f;
    const float backFillRaw  = std::max(ov, std::min(1.f, std::max(0.f, (sh.body[32] - 40.f) / 160.f)));
    const float bellyHangRaw = std::max(ov, std::min(1.f, std::max(0.f, (sh.body[8] - 50.f) / 160.f)));
    const float backAttn     = std::max(0.f, 1.f - torsoCovTuck * 2.6f);
    const float bellyCover   = std::max(0.f, 1.f - ef.tuck[bs_garments::TZ_UNDER] * 2.4f);
    const float bellyAttn    = ef.covBelly ? std::max(0.22f * bellyHangRaw, bellyCover) : 1.f;
    const float backFill     = backFillRaw * backAttn;
    if (backFill > 0.01f) {
        addSculpt("bm_pelvisrear", 0.f, -0.028f * backFill, 0.f, 2);
        addSculpt("bm_rearspine0", 0.f, -0.032f * backFill, 0.f, 2);
        addSculpt("bm_l_rearspine0", 0.f, -0.030f * backFill, 0.f, 2);
        addSculpt("bm_r_rearspine0", 0.f, -0.030f * backFill, 0.f, 2);
        addSculpt("bm_rearspine1", 0.f, -0.045f * backFill, 0.f, 2);
        addSculpt("bm_rearspine2", 0.f, -0.055f * backFill, 0.f, 2);
        addSculpt("bm_rearspine3", 0.f, -0.045f * backFill, 0.f, 2);
        addSculpt("bm_rearspine4", 0.f, -0.026f * backFill, 0.f, 2);
    }
    const float bellyHang = bellyHangRaw * bellyAttn;
    if (bellyHang > 0.01f) {
        addSculpt("bm_stomach_low", 0.040f * bellyHang, 0.f, 0.f, 1);
        addSculpt("bm_stomach", -0.022f * bellyHang, 0.f, 0.f, 1);
    }
    auto isHipCreaseBone = [](const char* nm) -> bool {
        return !strcmp(nm, "bm_stomach_low") || !strcmp(nm, "bm_stomach_l_low") || !strcmp(nm, "bm_stomach_r_low") ||
               !strcmp(nm, "bm_pelvisfront") || !strcmp(nm, "bm_l_quadriceps") || !strcmp(nm, "bm_r_quadriceps") ||
               !strcmp(nm, "bm_l_thigh") || !strcmp(nm, "bm_r_thigh") || !strcmp(nm, "mh_l_hipfront") ||
               !strcmp(nm, "mh_r_hipfront") || !strcmp(nm, "bm_l_butt") || !strcmp(nm, "bm_r_butt") ||
               !strcmp(nm, "bm_pelvisrear") || !strcmp(nm, "mh_l_butt") || !strcmp(nm, "mh_r_butt");
    };
    for (int i = 0; i < bs_garments::kTuckBoneCount; ++i) {
        const auto& tb = bs_garments::kTuckBones[i];
        if (ef.tuck[tb.zone] <= 1e-4f) continue;
        const int bi = idx(tb.name), slot = slotOf(s, bi);
        if (SkinBoneEnt* e = getOrAddSkin(bi, slot)) {
            e->tuckZone = tb.zone;
            e->tuckWeight = tb.weight;
            e->isHipCrease = isHipCreaseBone(tb.name);
        }
    }

    const EffBounce eb = effectiveBounce(sh, who);
    W->physParams.breastAmt     = eb.breast * 0.01f;
    W->physParams.buttAmt       = eb.butt * 0.01f;
    W->physParams.bodySoft      = sh.bounce[2] * 0.01f;
    W->physParams.bodySettle    = sh.bounce[3] * 0.01f;
    W->physParams.bellyAmt      = eb.belly * 0.01f;
    W->physParams.bellySoft     = sh.belly[1] * 0.01f;
    W->physParams.bellySettle   = sh.belly[2] * 0.01f;
    W->physParams.thighAmt      = eb.thigh * 0.01f;
    W->physParams.armAmt        = eb.arm * 0.01f;
    W->physParams.worldImpulse  = sh.worldImpulse * 0.01f;
    W->physParams.braSupport    = sh.braSupport * 0.01f;
    W->physParams.garmentFollow = sh.garmentFollow * 0.01f;
    W->physParams.clothSway      = eb.clothSway * 0.01f;
    W->physParams.fatMassNorm    = std::max(0.f, avgFat(sh) * 0.01f);
    W->physParams.hasBra         = ef.hasBra;
    W->physParams.hasSleeves     = ef.covArms;
    W->physParams.hasTightBottom = ef.hasTightBottom;
    W->motion = ps.curMotion;

    const int rootIdx = idx("skel_root");
    auto bindSp = [&](int sp, std::initializer_list<const char*> cands) {
        if (sp < 0 || sp >= bs_physics::SP_COUNT) return;
        for (const char* nm : cands) {
            const int bi = idx(nm);
            const int sl = slotOf(s, bi);
            if (bi >= 0 && sl >= 0) {
                W->spSlot[sp] = sl;
                if (sp == bs_physics::SP_CLOTH_UPPER || sp == bs_physics::SP_CLOTH_LOWER)
                    W->spParent[sp] = slotOf(s, rootIdx);
                else
                    W->spParent[sp] = slotOf(s, parentOf(s, bi));
                return;
            }
        }
    };
    bindSp(bs_physics::SP_BREAST_L,    {"sec_l_full_breast", "bm_l_breast", "bm_l_pectoralislo"});
    bindSp(bs_physics::SP_BREAST_R,    {"sec_r_full_breast", "bm_r_breast", "bm_r_pectoralislo"});
    bindSp(bs_physics::SP_BUTT_L,      {"bm_l_butt"});
    bindSp(bs_physics::SP_BUTT_R,      {"bm_r_butt"});
    bindSp(bs_physics::SP_BELLY_LO,    {"bm_stomach_low"});
    bindSp(bs_physics::SP_BELLY_HI,    {"bm_stomach"});
    bindSp(bs_physics::SP_THIGH_L,     {"bm_l_thigh"});
    bindSp(bs_physics::SP_THIGH_R,     {"bm_r_thigh"});
    bindSp(bs_physics::SP_CLOTH_UPPER, {"skel_spine2"});
    bindSp(bs_physics::SP_CLOTH_LOWER, {"skel_pelvis"});
    bindSp(bs_physics::SP_ARM_L,       {"bm_l_tricep", "bm_l_upperarmlo", "bm_l_upperarm"});
    bindSp(bs_physics::SP_ARM_R,       {"bm_r_tricep", "bm_r_upperarmlo", "bm_r_upperarm"});
    if (anyBounce(sh)) {
        for (int i = 0; i < bs_physics::kSkinSpringBoneCount; ++i) {
            const auto& sb = bs_physics::kSkinSpringBones[i];
            const int grp = bs_physics::groupOfSpring(sb.spA);
            if (bs_physics::amountOf(W->physParams, grp) <= 1e-4f) continue;
            const int bi = idx(sb.name), slot = slotOf(s, bi);
            if (SkinBoneEnt* e = getOrAddSkin(bi, slot)) {
                if (e->pslot >= 0) {
                    e->spA = sb.spA;
                    e->spB = sb.spB;
                    e->spWeight = sb.weight;
                }
            }
        }
    }

    // Stage 6: Garment sizing (morph-vector), radial clearance, strict layer sep, bounce follow
    for (int li = 0; li < 2; ++li) {
        for (int c = 0; c < NFIT; ++c) {
            const float extra = c <= 6 ? autoFitCm(sh, c, li == 1) : 0.f;
            W->fitOff[li][c] = std::min(kFitHi, std::max(kFit[c].lo, sh.fit[c] + extra)) * 0.01f;
            W->fitDamp[li][c] = c < 6 ? autoFitDamp(sh, c, li == 1) : 0.f;
        }
    }
    W->morphSize[0] = std::max(ef.sizeUpperPct, ef.sizeBraPct) * 0.01f;
    W->morphSize[1] = ef.sizeOuterPct * 0.01f;
    W->morphSize[2] = ef.sizeLowerPct * 0.01f;
    W->morphBelly[0] = ef.bellyUpperPct * 0.01f;
    W->morphBelly[1] = ef.bellyOuterPct * 0.01f;
    W->morphBelly[2] = ef.bellyLowerPct * 0.01f;
    W->hipPuffFrac = ef.hipPuffTamePct * 0.01f;
    W->garmentFollow = sh.garmentFollow * 0.01f;

    // Build per-sub-skeleton drawable tuning table once per bind (isolates explicit 0 overrides & layers)
    W->autoPenEnabled = sh.autoFit;
    W->autoPosture = sh.autoPosture;
    W->autoGearFit = sh.autoGearFit;
    auto bindSkinRef = [&](int id, std::initializer_list<const char*> cands) {
        if (id < 0 || id >= bs_garments::SR_COUNT) return;
        SkinRefEnt& ref = W->skinRef[id];
        ref.count = 0;
        for (const char* nm : cands) {
            if (ref.count >= SkinRefEnt::kMaxRefBones) break;
            const int bi = idx(nm);
            const int sl = slotOf(s, bi);
            if (bi < 0 || sl < 0) continue;
            bool dup = false;
            for (int j = 0; j < ref.count; ++j)
                if (ref.slot[j] == sl) { dup = true; break; }
            if (dup) continue;
            const int k = ref.count;
            ref.slot[k] = sl;
            ref.hasRest[k] = findRestPose(s.obj, bi, ref.restT[k], ref.restS[k]);
            if (ref.hasRest[k]) ++ref.count;
        }
    };
    bindSkinRef(bs_garments::SR_BELLY_LO, {"bm_stomach_low", "bm_pelvisfront"});
    bindSkinRef(bs_garments::SR_BELLY_HI, {"bm_stomach", "bm_stomachupper"});
    bindSkinRef(bs_garments::SR_BREAST_L, {"sec_l_full_breast", "bm_l_breast", "bm_l_pectoralis", "bm_l_pectoralislo"});
    bindSkinRef(bs_garments::SR_BREAST_R, {"sec_r_full_breast", "bm_r_breast", "bm_r_pectoralis", "bm_r_pectoralislo"});
    bindSkinRef(bs_garments::SR_CHEST_C,  {"mh_sternum", "mh_ribupper", "bm_l_pectoralis", "bm_r_pectoralis"});
    bindSkinRef(bs_garments::SR_BUTT_L,   {"bm_l_butt", "mh_l_butt"});
    bindSkinRef(bs_garments::SR_BUTT_R,   {"bm_r_butt", "mh_r_butt"});
    bindSkinRef(bs_garments::SR_BACK_LO,  {"bm_pelvisrear", "bm_rearspine0"});
    bindSkinRef(bs_garments::SR_BACK_HI,  {"bm_rearspine2", "bm_rearspine1"});
    bindSkinRef(bs_garments::SR_THIGH_L,  {"bm_l_thigh", "mh_l_thigh"});
    bindSkinRef(bs_garments::SR_THIGH_R,  {"bm_r_thigh", "mh_r_thigh"});
    bindSkinRef(bs_garments::SR_ARM_L,    {"bm_l_upperarm", "bm_l_upperarmlo", "bm_l_bicep", "bm_l_tricep"});
    bindSkinRef(bs_garments::SR_ARM_R,    {"bm_r_upperarm", "bm_r_upperarmlo", "bm_r_bicep", "bm_r_tricep"});
    bindSkinRef(bs_garments::SR_DELT_L,   {"bm_l_deltoid", "bm_l_deltoidmid", "bm_l_deltoidfront", "bm_l_deltoidback"});
    bindSkinRef(bs_garments::SR_DELT_R,   {"bm_r_deltoid", "bm_r_deltoidmid", "bm_r_deltoidfront", "bm_r_deltoidback"});

    const bs_garments::ZoneFatLevels bindZf = zoneFatOf(sh);
    struct SubInfo {
        int startIdx = 0;
        int endIdx = 0;
        uintptr_t sd = 0;
        uint16_t bcnt = 0;
        uintptr_t barr = 0;
        uint32_t hint = bs_garments::SLOT_NONE;
        bool hasGm = false;
        std::string drawable;
        bs_garments::BoneGarmentTuning tuning;
    };
    std::vector<SubInfo> subInfos;
    bool anyCulledInnerSub = false;
    {
        uint32_t subCount = 0;
        if (rd(s.obj + 0x14, subCount) && subCount <= 48) {
            subInfos.reserve(subCount);
            int baseIdx = 0;
            for (uint32_t si = 0; si < subCount; ++si) {
                uintptr_t sd = 0; uint16_t bcnt = 0; uintptr_t barr = 0;
                if (!rd(s.obj + 0x18 + size_t(si) * 8, sd) || sd < 0x10000) break;
                if (!rd(sd + 0x6C, bcnt)) break;
                SubInfo info;
                info.startIdx = baseIdx;
                info.endIdx = baseIdx + int(bcnt);
                info.sd = sd;
                info.bcnt = bcnt;
                if (bcnt > 0 && rd(sd + 0x28, barr) && barr > 0x10000) {
                    info.barr = barr;
                    const uint16_t probe = std::min<uint16_t>(bcnt, 512);
                    for (uint16_t b = 0; b < probe; ++b) {
                        uintptr_t nptr = 0; char bn[64] = {};
                        if (!rd(barr + size_t(b) * 0x50 + 0x30, nptr) || !readCStr(nptr, bn, sizeof bn)) continue;
                        const std::string bl = bs_garments::toLowerAscii(bn);
                        if (bl.compare(0, 3, "gm_") == 0) info.hasGm = true;
                        if (bl.compare(0, 7, "gm_bra_") == 0) info.hint |= bs_garments::SLOT_BRA;
                        else if (bl.compare(0, 7, "gm_u02_") == 0) info.hint |= bs_garments::SLOT_OUTER | bs_garments::SLOT_UPPER;
                        else if (bl.compare(0, 7, "gm_u01_") == 0) info.hint |= bs_garments::SLOT_UPPER;
                        else if (bl.compare(0, 7, "gm_l01_") == 0) info.hint |= bs_garments::SLOT_LOWER;
                    }
                    if (info.hasGm || si > 0) {
                        char dn[96] = {};
                        if (scanDrawableName(sd, dn, sizeof dn)) info.drawable = bs_garments::toLowerAscii(dn);
                    }
                    info.tuning = bs_garments::computeGarmentBoneTuning(info.drawable, info.hint, bindZf, g_gdb, sh.autoFit, ef.hasOuter);
                    if (info.tuning.isCulledInner) anyCulledInnerSub = true;
                }
                subInfos.push_back(std::move(info));
                baseIdx += int(bcnt);
            }
        }
    }
    auto findSub = [&](int bi) -> const SubInfo* {
        for (const SubInfo& si : subInfos)
            if (bi >= si.startIdx && bi < si.endIdx) return &si;
        return nullptr;
    };

    const float effOv = std::max(ov, volOverflow(sh));
    W->gearOverflow = effOv;
    const float outerExtra = sh.autoFit ? (0.012f + 0.018f * effOv) : 0.f;
    const float lowerExtra = (sh.autoFit && ef.hasDress) ? (0.006f + 0.008f * effOv) : 0.f;
    std::vector<uint8_t> seenSlot(size_t(s.n), 0);

    for (const FitBone& b : kFitBones) {
        if (W->nFit >= kMaxFitEnt) break;
        const int bi = idx(b.name), slot = slotOf(s, bi);
        if (slot < 0) continue;
        seenSlot[slot] = 1;
        const int li = (b.layer == 2) ? 1 : 0;
        int spA = -1, spB = -1;
        float fw = 0.f;
        if (anyBounce(sh) && bs_physics::garmentFollowOf(b.name, spA, spB, fw)) {
            const int grp = bs_physics::groupOfSpring(spA);
            if (bs_physics::amountOf(W->physParams, grp) <= 1e-4f) spA = -1;
        }
        int spCloth = -1;
        float clothW = 0.f;
        if (W->physParams.clothSway > 1e-4f) bs_physics::clothDragOf(b.name, spCloth, clothW);
        const SubInfo* si = findSub(bi);
        const bool useSub = (si && (!si->drawable.empty() || si->hasGm));
        const float sizeFrac  = useSub ? si->tuning.sizeFrac  : W->morphSize[b.layer];
        const float bellyFrac = useSub ? si->tuning.bellyFrac : W->morphBelly[b.layer];
        const float hipFrac   = useSub ? si->tuning.hipFrac   : W->hipPuffFrac;
        const float bellyW = bs_garments::bellyWeightOf(b.name);
        const float hipPuffW = bs_garments::hipPuffWeightOf(b.name);
        const bool isOuter = (b.layer == 1 && (b.grp == 0 || b.grp == 1 || b.grp == 2 || b.grp == 4));
        const int skinRefId = bs_garments::skinRefOfGarmentBone(b.name);
        const bool explicitZero = useSub ? si->tuning.explicitSizeZero : false;
        const bool blockAutoPen = explicitZero && ov <= 0.05f;
        const bool wantAutoPen = sh.autoFit && !blockAutoPen && skinRefId >= 0 && anyBody(sh);
        const bool wantMorph = (b.grp < kFitAxial) && (std::fabs(sizeFrac) > 1e-4f || std::fabs(bellyW * bellyFrac) > 1e-4f || std::fabs(hipPuffW * hipFrac) > 1e-4f);
        const bool wantSep = (isOuter && outerExtra > 0.f) || (b.layer == 2 && lowerExtra > 0.f);
        if (W->fitOff[li][b.grp] == 0.f && W->fitDamp[li][b.grp] == 0.f && spA < 0 && spCloth < 0 && !wantMorph && !wantSep && !wantAutoPen) continue;
        const int pslot = slotOf(s, parentOf(s, bi));
        if (pslot < 0) { spA = -1; spCloth = -1; }
        FitEnt& e = W->fit[W->nFit++];
        if (sameLayout)
            for (int i = 0; i < live->nFit; ++i)
                if (live->fit[i].slot == slot) { e = live->fit[i]; break; }
        const bool isNeckOrTrap = strstr(b.name, "neck1") != nullptr || strstr(b.name, "trap") != nullptr;
        e.slot = slot; e.grp = b.grp; e.pslot = pslot;
        e.spA = spA; e.spB = spB; e.fw = fw;
        e.spCloth = spCloth; e.clothW = clothW;
        e.sizeFrac = sizeFrac; e.bellyFrac = bellyFrac; e.hipFrac = hipFrac;
        e.bellyW = bellyW; e.hipPuffW = hipPuffW; e.layer = b.layer;
        e.skinRef = int8_t(skinRefId);
        e.explicitSizeZero = blockAutoPen;
        e.closedLoopRatio = useSub ? si->tuning.closedLoopRatio : 0.92f;
        e.isAccessory = useSub ? si->tuning.isAccessory : false;
        e.isOpenFront = useSub ? si->tuning.isOpenFront : false;
        e.isBackGear = useSub ? si->tuning.isBackGear : false;
        e.isWaistGear = useSub ? si->tuning.isWaistGear : false;
        e.hasRest = (b.grp < kFitAxial) && findRestPose(s.obj, bi, e.restT, e.restS);
        const float fitClear = useSub ? si->tuning.fitClearanceM : 0.f;
        if (isNeckOrTrap) e.layerOff = -W->fitOff[li][b.grp] * 0.85f;
        else if (isOuter) e.layerOff = outerExtra + fitClear;
        else if (b.layer == 2) e.layerOff = lowerExtra + fitClear;
        else e.layerOff = fitClear;
        if (!isNeckOrTrap && e.isOpenFront && strstr(b.name, "_cf") != nullptr) {
            e.layerOff *= 0.55f;
            e.bellyW *= 0.55f;
        }
    }

    // Full subData[0..subCount-1] gm_* sweep (reuses SubInfo per-drawable tuning + exact restT/restS)
    for (const SubInfo& si : subInfos) {
        if (W->nFit >= kMaxFitEnt) break;
        if (si.bcnt == 0 || si.barr <= 0x10000) continue;
        for (uint16_t b = 0; b < si.bcnt && W->nFit < kMaxFitEnt; ++b) {
            const int bi = si.startIdx + int(b);
            const int slot = slotOf(s, bi);
            if (slot < 0 || seenSlot[slot]) continue;
            uintptr_t nptr = 0;
            char bn[64] = {};
            if (!rd(si.barr + size_t(b) * 0x50 + 0x30, nptr) || !readCStr(nptr, bn, sizeof bn)) continue;
            const std::string low = bs_garments::toLowerAscii(bn);
            if (low.compare(0, 3, "gm_") != 0) continue;
            const bool isBra = low.compare(0, 7, "gm_bra_") == 0;
            const bool isU = (low.size() > 6 && low[3] == 'u' && low[4] == '0' && low[6] == '_');
            const bool isL = (low.size() > 6 && low[3] == 'l' && low[4] == '0' && low[6] == '_');
            const bool isLowerKw = low.find("thigh") != std::string::npos || low.find("knee") != std::string::npos ||
                                   low.find("pelvis") != std::string::npos || low.find("butt") != std::string::npos;
            uint8_t layer = isBra ? 0 : isL ? 2 : isU ? (low.compare(0, 7, "gm_u01_") == 0 ? 0 : 1)
                                                      : isLowerKw ? 2 : (ef.hasOuter ? 1 : 0);
            if (layer == 0 && !isBra && si.tuning.isOpenFront && !si.tuning.isCulledInner && ef.hasOuter && anyCulledInnerSub)
                layer = 1;
            int grp = 0;
            if (isBra || low.find("bust") != std::string::npos) grp = 5;
            else if (low.find("thigh") != std::string::npos || low.find("knee") != std::string::npos) grp = 3;
            else if (low.find("pelvis") != std::string::npos || low.find("butt") != std::string::npos) grp = 2;
            else if (low.find("spine0") != std::string::npos || low.find("spine1") != std::string::npos || low.find("spine2") != std::string::npos) grp = 1;
            else if (low.find("delt") != std::string::npos || low.find("trap") != std::string::npos || low.find("shoulder") != std::string::npos ||
                     low.find("upperarm") != std::string::npos || low.find("clavicle") != std::string::npos ||
                     low.find("forearm") != std::string::npos || low.find("elbow") != std::string::npos ||
                     low.find("bicep") != std::string::npos || low.find("tricep") != std::string::npos ||
                     low.find("sleeve") != std::string::npos || low.find("wrist") != std::string::npos) grp = 4;
            int spA = -1, spB = -1; float fw = 0.f;
            if (anyBounce(sh) && bs_physics::garmentFollowOf(low.c_str(), spA, spB, fw)) {
                if (bs_physics::amountOf(W->physParams, bs_physics::groupOfSpring(spA)) <= 1e-4f) spA = -1;
            }
            int spCloth = -1; float clothW = 0.f;
            if (W->physParams.clothSway > 1e-4f) bs_physics::clothDragOf(low.c_str(), spCloth, clothW);
            const float sizeFrac = si.tuning.sizeFrac;
            const float bellyFrac = si.tuning.bellyFrac;
            const float hipFrac = si.tuning.hipFrac;
            const float bellyW = bs_garments::bellyWeightOf(low.c_str());
            const float hipPuffW = bs_garments::hipPuffWeightOf(low.c_str());
            const int li = (layer == 2) ? 1 : 0;
            const bool isOuter = (layer == 1 && (grp == 0 || grp == 1 || grp == 2 || grp == 4));
            int skinRefId = bs_garments::skinRefOfGarmentBone(low.c_str());
            const bool explicitZero = si.tuning.explicitSizeZero;
            const bool blockAutoPen = explicitZero && ov <= 0.05f;
            const bool wantAutoPen = sh.autoFit && !blockAutoPen && skinRefId >= 0 && anyBody(sh);
            const bool wantMorph = (std::fabs(sizeFrac) > 1e-4f || std::fabs(bellyW * bellyFrac) > 1e-4f || std::fabs(hipPuffW * hipFrac) > 1e-4f);
            const bool wantSep = (isOuter && outerExtra > 0.f) || (layer == 2 && lowerExtra > 0.f);
            if (W->fitOff[li][grp] == 0.f && W->fitDamp[li][grp] == 0.f && spA < 0 && spCloth < 0 && !wantMorph && !wantSep && !wantAutoPen) continue;
            seenSlot[slot] = 1;
            const int pslot = slotOf(s, parentOf(s, bi));
            if (pslot < 0) { spA = -1; spCloth = -1; }
            FitEnt& e = W->fit[W->nFit++];
            if (sameLayout)
                for (int i = 0; i < live->nFit; ++i)
                    if (live->fit[i].slot == slot) { e = live->fit[i]; break; }
            e.slot = slot; e.grp = grp; e.pslot = pslot;
            e.spA = spA; e.spB = spB; e.fw = fw;
            e.spCloth = spCloth; e.clothW = clothW;
            e.sizeFrac = sizeFrac; e.bellyFrac = bellyFrac; e.hipFrac = hipFrac;
            e.bellyW = bellyW; e.hipPuffW = hipPuffW; e.layer = layer;
            e.skinRef = int8_t(skinRefId);
            e.explicitSizeZero = blockAutoPen;
            e.closedLoopRatio = si.tuning.closedLoopRatio;
            e.isAccessory = si.tuning.isAccessory;
            e.isOpenFront = si.tuning.isOpenFront;
            e.isBackGear = si.tuning.isBackGear;
            e.isWaistGear = si.tuning.isWaistGear;
            // Gear-aware skin reference: back gear reads back skin expansion, waist gear reads pelvis/hips/thighs
            if (si.tuning.isBackGear) {
                if (low.find("spine") != std::string::npos || low.find("rearspine") != std::string::npos ||
                    low.find("back") != std::string::npos)
                    skinRefId = bs_garments::SR_BACK_HI;
                else if (low.find("delt") != std::string::npos || low.find("shoulder") != std::string::npos ||
                         low.find("strap") != std::string::npos)
                    skinRefId = (low.find("_l_") != std::string::npos) ? bs_garments::SR_DELT_L :
                                (low.find("_r_") != std::string::npos) ? bs_garments::SR_DELT_R :
                                bs_garments::SR_CHEST_C;
            } else if (si.tuning.isWaistGear) {
                if (low.find("pelvis") != std::string::npos || low.find("butt") != std::string::npos)
                    skinRefId = (low.find("_l_") != std::string::npos) ? bs_garments::SR_BUTT_L :
                                (low.find("_r_") != std::string::npos) ? bs_garments::SR_BUTT_R :
                                bs_garments::SR_BELLY_LO;
                else if (low.find("thigh") != std::string::npos || low.find("knee") != std::string::npos)
                    skinRefId = (low.find("_l_") != std::string::npos) ? bs_garments::SR_THIGH_L :
                                                                bs_garments::SR_THIGH_R;
                else
                    skinRefId = bs_garments::SR_BELLY_LO;
            }
            float tmp[12];
            if (peek(si.barr + size_t(b) * 0x50, tmp, sizeof tmp) &&
                std::isfinite(tmp[4] + tmp[5] + tmp[6] + tmp[8] + tmp[9] + tmp[10])) {
                e.restT[0] = tmp[4]; e.restT[1] = tmp[5]; e.restT[2] = tmp[6];
                e.restS[0] = tmp[8]; e.restS[1] = tmp[9]; e.restS[2] = tmp[10];
                e.hasRest = true;
            }
            const bool isNeckOrTrap = low.find("neck1") != std::string::npos || low.find("trap") != std::string::npos;
            const float fitClear = si.tuning.fitClearanceM;
            if (isNeckOrTrap) e.layerOff = -W->fitOff[li][grp] * 0.85f;
            else if (isOuter) e.layerOff = outerExtra + fitClear;
            else if (layer == 2) e.layerOff = lowerExtra + fitClear;
            else e.layerOff = fitClear;
            if (!isNeckOrTrap && e.isOpenFront && low.find("_cf") != std::string::npos) {
                e.layerOff *= 0.55f;
                e.bellyW *= 0.55f;
            }
        }
    }

    // Dynamic attached bones (garments not listed in kFitBones[])
    const int bPel = idx("skel_pelvis"), bBmPel = idx("bm_pelvis"), bStomLo = idx("bm_stomach_low"),
              bLButt = idx("bm_l_butt"), bRButt = idx("bm_r_butt"),
              bSp0 = idx("skel_spine0"), bSp1 = idx("skel_spine1"), bSp2 = idx("skel_spine2"),
              bBmSp0 = idx("bm_spine0"), bBmSp1 = idx("bm_spine1"), bBmSp2 = idx("bm_spine2"),
              bBmRSp0 = idx("bm_rearspine0"), bBmRSp1 = idx("bm_rearspine1"), bBmRSp2 = idx("bm_rearspine2"),
              bBmLRSp0 = idx("bm_l_rearspine0"), bBmRRSp0 = idx("bm_r_rearspine0"), bStom = idx("bm_stomach"),
              bSp3 = idx("skel_spine3"), bSp4 = idx("skel_spine4"), bSp5 = idx("skel_spine5"), bSp6 = idx("skel_spine6"),
              bBmSp3 = idx("bm_spine3"), bBmSp4 = idx("bm_spine4"), bBmSp5 = idx("bm_spine5"),
              bBmRSp3 = idx("bm_rearspine3"), bBmRSp4 = idx("bm_rearspine4"), bBmRSp5 = idx("bm_rearspine5"),
              bRibLo = idx("mh_riblo"), bRibMid = idx("mh_ribmid"), bRibUp = idx("mh_ribupper"), bStern = idx("mh_sternum"),
              bLPec = idx("bm_l_pectoralis"), bRPec = idx("bm_r_pectoralis"),
              bLPecLo = idx("bm_l_pectoralislo"), bRPecLo = idx("bm_r_pectoralislo"),
              bLT = idx("skel_l_thigh"), bRT = idx("skel_r_thigh"),
              bLTh1 = idx("rb_l_thigh01"), bLTh2 = idx("rb_l_thigh02"), bLTh3 = idx("rb_l_thigh03"),
              bRTh1 = idx("rb_r_thigh01"), bRTh2 = idx("rb_r_thigh02"), bRTh3 = idx("rb_r_thigh03"),
              bLHip = idx("rb_l_hip"), bRHip = idx("rb_r_hip"),
              bLA = idx("skel_l_upperarm"), bRA = idx("skel_r_upperarm"),
              bLC = idx("skel_l_clavicle"), bRC = idx("skel_r_clavicle"),
              bLSc = idx("skel_l_scapula"), bRSc = idx("skel_r_scapula"),
              bLFa = idx("skel_l_forearm"), bRFa = idx("skel_r_forearm"),
              bLSh1 = idx("rb_l_shoulder01"), bLSh2 = idx("rb_l_shoulder02"), bLSh3 = idx("rb_l_shoulder03"),
              bRSh1 = idx("rb_r_shoulder01"), bRSh2 = idx("rb_r_shoulder02"), bRSh3 = idx("rb_r_shoulder03"),
              bLDel = idx("bm_l_deltoid"), bRDel = idx("bm_r_deltoid"),
              bLUA = idx("bm_l_upperarm"), bRUA = idx("bm_r_upperarm"),
              bLUALo = idx("bm_l_upperarmlo"), bRUALo = idx("bm_r_upperarmlo"),
              bLBic = idx("bm_l_bicep"), bRBic = idx("bm_r_bicep"),
              bLTri = idx("bm_l_tricep"), bRTri = idx("bm_r_tricep"),
              bLClv = idx("bm_l_clavicle"), bRClv = idx("bm_r_clavicle"),
              bNeck1 = idx("skel_neck1"), bNeck2 = idx("skel_neck2"), bThroat = idx("bm_throat2");
    auto isIn = [](int v, std::initializer_list<int> xs) {
        if (v < 0) return false;
        for (int x : xs) if (v == x) return true;
        return false;
    };
    for (int b = int(s.n0); b < int(s.count) && W->nFit < kMaxFitEnt; ++b) {
        const int slot = slotOf(s, b);
        if (slot < 0 || seenSlot[slot]) continue;
        int curB = b, hop1 = -1, hops = 0;
        for (int step = 0; step < 12; ++step) {
            const int p = parentOf(s, curB);
            if (p < 0) break;
            if (step == 0) hop1 = p;
            ++hops;
            if (p < int(s.n0)) { curB = p; break; }
            curB = p;
        }
        if (curB >= int(s.n0) || hops == 0) continue;
        const SubInfo* si = findSub(b);
        const bool isAcc = (si && si->tuning.isAccessory);
        if (hops > 1) {
            const int h1sl = slotOf(s, hop1);
            if (h1sl < 0) continue;
            const float* hd = reinterpret_cast<const float*>(s.buf + size_t(h1sl) * 48);
            if (std::sqrt(hd[5] * hd[5] + hd[6] * hd[6]) >= 0.01f) continue;
        }
        int grp = -1;
        uint8_t layer = 1;
        int spA = -1, spB = -1;
        float fw = 0.f;
        int skinRefId = -1;
        if (isAcc && isIn(curB, {bNeck1, bNeck2, bThroat, bLClv, bRClv, bLC, bRC})) {
            grp = 0; layer = 1; skinRefId = bs_garments::SR_CHEST_C;
        } else if (isIn(curB, {bPel, bBmPel, bStomLo, bLButt, bRButt})) {
            grp = 2; layer = isAcc ? 1 : (ef.hasLower && !ef.hasOuter ? 2 : 1);
            if (curB == bLButt) { spA = bs_physics::SP_BUTT_L; fw = 0.70f; skinRefId = bs_garments::SR_BUTT_L; }
            else if (curB == bRButt) { spA = bs_physics::SP_BUTT_R; fw = 0.70f; skinRefId = bs_garments::SR_BUTT_R; }
            else if (curB == bStomLo) { spA = bs_physics::SP_BELLY_LO; fw = 0.70f; skinRefId = bs_garments::SR_BELLY_LO; }
            else skinRefId = bs_garments::SR_BACK_LO;
        } else if (isIn(curB, {bSp0, bSp1, bSp2, bBmSp0, bBmSp1, bBmSp2, bBmRSp0, bBmRSp1, bBmRSp2, bBmLRSp0, bBmRRSp0, bStom})) {
            grp = 1; layer = isAcc ? 1 : (ef.hasOuter ? 1 : 0);
            if (curB == bStom || curB == bSp0 || curB == bSp1 || curB == bSp2 || curB == bBmSp0 || curB == bBmSp1 || curB == bBmSp2) {
                if (curB == bStom) { spA = bs_physics::SP_BELLY_HI; fw = 0.65f; }
                skinRefId = bs_garments::SR_BELLY_HI;
            } else {
                skinRefId = bs_garments::SR_BACK_HI;
            }
        } else if (isIn(curB, {bSp3, bSp4, bSp5, bSp6, bBmSp3, bBmSp4, bBmSp5, bBmRSp3, bBmRSp4, bBmRSp5, bRibLo, bRibMid, bRibUp, bStern, bLPec, bRPec, bLPecLo, bRPecLo})) {
            grp = 0; layer = isAcc ? 1 : (ef.hasOuter ? 1 : 0);
            if (curB == bLPec || curB == bLPecLo) { spA = bs_physics::SP_BREAST_L; fw = 0.60f; skinRefId = bs_garments::SR_BREAST_L; }
            else if (curB == bRPec || curB == bRPecLo) { spA = bs_physics::SP_BREAST_R; fw = 0.60f; skinRefId = bs_garments::SR_BREAST_R; }
            else if (curB == bBmRSp3 || curB == bBmRSp4 || curB == bBmRSp5) skinRefId = bs_garments::SR_BACK_HI;
            else if (curB == bStern || curB == bRibUp || curB == bSp4 || curB == bSp5 || curB == bSp6 || curB == bBmSp4 || curB == bBmSp5) skinRefId = bs_garments::SR_CHEST_C;
            else skinRefId = bs_garments::SR_BELLY_HI;
        } else if (isIn(curB, {bLT, bRT, bLTh1, bLTh2, bLTh3, bRTh1, bRTh2, bRTh3, bLHip, bRHip})) {
            grp = 3; layer = 2;
            if (curB == bLT || curB == bLTh1 || curB == bLTh2 || curB == bLTh3 || curB == bLHip) {
                if (curB == bLT || curB == bLTh1 || curB == bLTh2) { spA = bs_physics::SP_THIGH_L; fw = 0.60f; }
                skinRefId = bs_garments::SR_THIGH_L;
            } else {
                if (curB == bRT || curB == bRTh1 || curB == bRTh2) { spA = bs_physics::SP_THIGH_R; fw = 0.60f; }
                skinRefId = bs_garments::SR_THIGH_R;
            }
        } else if (isIn(curB, {bLA, bRA, bLC, bRC, bLSc, bRSc, bLFa, bRFa, bLSh1, bLSh2, bLSh3, bRSh1, bRSh2, bRSh3, bLDel, bRDel, bLUA, bRUA, bLUALo, bRUALo, bLBic, bRBic, bLTri, bRTri, bLClv, bRClv})) {
            grp = 4; layer = isAcc ? 1 : (ef.hasOuter ? 1 : 0);
            if (curB == bLA || curB == bLUA || curB == bLUALo || curB == bLFa || curB == bLBic || curB == bLTri) skinRefId = bs_garments::SR_ARM_L;
            else if (curB == bRA || curB == bRUA || curB == bRUALo || curB == bRFa || curB == bRBic || curB == bRTri) skinRefId = bs_garments::SR_ARM_R;
            else if (curB == bLDel || curB == bLSh1 || curB == bLSh2 || curB == bLSh3) skinRefId = bs_garments::SR_DELT_L;
            else if (curB == bRDel || curB == bRSh1 || curB == bRSh2 || curB == bRSh3) skinRefId = bs_garments::SR_DELT_R;
        }
        if (grp < 0) continue;
        if (!isAcc && si && !si->drawable.empty()) {
            const uint32_t sl = bs_garments::classifyGarmentName(si->drawable, si->hint).slots;
            if (sl & bs_garments::SLOT_LOWER) layer = 2;
            else if (sl & bs_garments::SLOT_OUTER) layer = 1;
            else if (sl & (bs_garments::SLOT_UPPER | bs_garments::SLOT_BRA)) layer = 0;
        } else if (!isAcc && layer == 1 && !ef.hasOuter) {
            layer = 0;
        }
        const bool useSub = (si && (!si->drawable.empty() || si->hasGm));
        const float sizeFrac  = useSub ? si->tuning.sizeFrac  : W->morphSize[layer];
        const float bellyFrac = useSub ? si->tuning.bellyFrac : W->morphBelly[layer];
        const float hipFrac   = useSub ? si->tuning.hipFrac   : W->hipPuffFrac;
        const bool explicitZero = useSub ? si->tuning.explicitSizeZero : false;
        const bool blockAutoPen = explicitZero && ov <= 0.05f;
        if (spA >= 0 && bs_physics::amountOf(W->physParams, bs_physics::groupOfSpring(spA)) <= 1e-4f) spA = -1;
        const int li = (layer == 2) ? 1 : 0;
        const bool wantAutoPen = sh.autoFit && !blockAutoPen && skinRefId >= 0 && anyBody(sh);
        const bool wantMorph = std::fabs(sizeFrac) > 1e-4f;
        const bool wantSep = isAcc || (layer == 1 && (grp == 0 || grp == 1 || grp == 2 || grp == 4) && outerExtra > 0.f);
        if (W->fitOff[li][grp] == 0.f && W->fitDamp[li][grp] == 0.f && spA < 0 && !wantMorph && !wantSep && !wantAutoPen) continue;
        seenSlot[slot] = 1;
        FitEnt& e = W->fit[W->nFit++];
        if (sameLayout)
            for (int i = 0; i < live->nFit; ++i)
                if (live->fit[i].slot == slot) { e = live->fit[i]; break; }
        e.slot = slot; e.grp = grp; e.pslot = slotOf(s, hop1);
        e.spA = spA; e.spB = spB; e.fw = fw;
        e.spCloth = -1; e.clothW = 0.f;
        e.sizeFrac = sizeFrac; e.bellyFrac = bellyFrac; e.hipFrac = hipFrac;
        e.bellyW = 0.f; e.hipPuffW = 0.f; e.layer = layer;
        e.skinRef = int8_t(skinRefId);
        e.isBackGear = (si && si->tuning.isBackGear);
        e.isWaistGear = (si && si->tuning.isWaistGear);
        // Gear-aware skin reference: back gear reads back skin expansion, waist gear reads pelvis/hips/thighs
        if (si && si->tuning.isBackGear) {
            if (isIn(curB, {bSp1, bSp2, bSp3, bSp4, bBmSp1, bBmSp2, bBmSp3, bBmSp4, bBmSp5,
                            bBmRSp0, bBmRSp1, bBmRSp2, bBmRSp3, bBmRSp4, bBmRSp5, bBmLRSp0, bBmRRSp0}))
                skinRefId = bs_garments::SR_BACK_HI;
            else if (isIn(curB, {bLDel, bRDel, bLSh1, bLSh2, bLSh3, bRSh1, bRSh2, bRSh3,
                                 bLC, bRC, bLClv, bRClv}))
                skinRefId = (curB == bLDel || curB == bLSh1 || curB == bLSh2 || curB == bLSh3 ||
                             curB == bLC || curB == bLClv) ? bs_garments::SR_DELT_L :
                            (curB == bRDel || curB == bRSh1 || curB == bRSh2 || curB == bRSh3 ||
                             curB == bRC || curB == bRClv) ? bs_garments::SR_DELT_R :
                            bs_garments::SR_CHEST_C;
        } else if (si && si->tuning.isWaistGear) {
            if (isIn(curB, {bPel, bBmPel, bLButt, bRButt, bStomLo, bStom, bSp0, bSp1, bSp2,
                            bBmSp0, bBmSp1, bBmSp2})) {
                if (curB == bLButt) skinRefId = bs_garments::SR_BUTT_L;
                else if (curB == bRButt) skinRefId = bs_garments::SR_BUTT_R;
                else skinRefId = bs_garments::SR_BELLY_LO;
            } else if (isIn(curB, {bLT, bRT, bLTh1, bLTh2, bLTh3, bRTh1, bRTh2, bRTh3, bLHip, bRHip})) {
                skinRefId = isIn(curB, {bLT, bLTh1, bLTh2, bLTh3, bLHip}) ? bs_garments::SR_THIGH_L :
                                                                          bs_garments::SR_THIGH_R;
            }
        }
        e.explicitSizeZero = blockAutoPen;
        e.closedLoopRatio = useSub ? si->tuning.closedLoopRatio : (isAcc ? 0.96f : 0.92f);
        e.isAccessory = isAcc;
        e.isOpenFront = useSub ? si->tuning.isOpenFront : false;
        e.hasRest = findRestPose(s.obj, b, e.restT, e.restS);
        if (isAcc) e.layerOff = (ef.hasOuter ? outerExtra + 0.008f : 0.010f) + 0.012f * effOv;
        else e.layerOff = (wantSep ? outerExtra : 0.f) + (useSub ? si->tuning.fitClearanceM : 0.f);
    }

    // Stage 7: Arms, 26-bone geometric collision (incl. chest/rib side colliders) & Phone IK props
    const char* aN[2] = {"skel_l_upperarm", "skel_r_upperarm"};
    const char* fN[2] = {"skel_l_forearm", "skel_r_forearm"};
    const char* hN[2] = {"skel_l_hand", "skel_r_hand"};
    const char* phN[2][kMaxPh] = {
        {"ph_l_hand", "ik_l_hand", "oh_l_hand", "wh_l_hand", "hh_l_hand_root", "hh_l_hand"},
        {"ph_r_hand", "ik_r_hand", "oh_r_hand", "wh_r_hand", "hh_r_hand_root", "hh_r_hand"},
    };
    const float avgFatF = std::max(0.f, avgFat(sh) * 0.01f);
    const float armMassF = std::max({0.f, sh.body[26], sh.body[27] * 0.70f, sh.body[28] * 0.65f, sh.body[29] * 0.65f, sh.body[24] * 0.70f}) * 0.01f;
    const float musRef = std::max({0.f, sh.body[1] * 0.70f, sh.body[25] * 0.65f, sh.body[27] * 0.65f, sh.body[28] * 0.60f, sh.body[29] * 0.60f}) * 0.01f;
    const float heavyRef = std::max({avgFatF, sh.body[0] * 0.01f, sh.body[8] * 0.01f, sh.body[13] * 0.01f, sh.body[17] * 0.01f, sh.body[19] * 0.01f, musRef});
    const float autoOutDeg = (sh.autoFit && sh.armsOut <= 0.01f && heavyRef > 0.65f)
                           ? std::min(14.f, (heavyRef - 0.65f) * 8.0f) : sh.armsOut;
    const float sleeveAdd = ef.hasOuter ? 0.014f : (ef.covArms ? 0.008f : 0.f);
    W->armRadius = 0.052f + sleeveAdd + 0.022f * std::min(2.5f, armMassF + ov);
    W->autoWidthRad = ev.armDeg * (3.14159265f / 180.f);
    W->minOutRad = sh.autoFit ? (autoOutDeg * (3.14159265f / 180.f)) : 0.f;
    const float gapSetting = avgMuscle(sh) >= 20.f ? sh.armGap : sh.armGapNoMuscle;
    const bool needAutoArms = heavyRef > 0.15f || ov > 0.01f || volOverflow(sh) > 0.01f || sh.body[20] > 25.f || gapSetting > -10.99f;
    W->armCollOn = sh.autoFit && sh.armsAvoidHips && needAutoArms;
    W->armGapM = (gapSetting > -10.99f) ? (gapSetting * 0.01f)
               : (0.005f + 0.018f * std::min(1.f, std::max(0.f, (heavyRef - 0.15f) / 1.85f)) + 0.010f * volOverflow(sh));

    for (int k = 0; k < 2; ++k) {
        W->armBone[k] = idx(aN[k]);
        W->foreBone[k] = idx(fN[k]);
        W->arm[k] = slotOf(s, W->armBone[k]);
        W->fore[k] = slotOf(s, W->foreBone[k]);
        W->hand[k] = slotOf(s, idx(hN[k]));
        if (isPlayer) {
            for (int i = 0; i < kMaxPh; ++i) {
                const int psl = slotOf(s, idx(phN[k][i]));
                if (psl < 0) continue;
                bool dup = false;
                for (int j = 0; j < W->nph[k]; ++j)
                    if (W->ph[k][j] == psl) { dup = true; break; }
                if (!dup) W->ph[k][W->nph[k]++] = psl;
            }
        }
        if (W->armCollOn) {
            for (int c = 0; c < bs_arms::kColliderCount; ++c) {
                const auto& cd = bs_arms::kColliders[c];
                const char* cname = (k == 0) ? cd.nameL : cd.nameR;
                const int csl = slotOf(s, idx(cname));
                if (csl < 0) continue;
                const float zf = cd.zone == 0 ? std::max(0.f, sh.body[8] * 0.01f)
                               : cd.zone == 1 ? std::max(0.f, sh.body[13] * 0.01f)
                               : cd.zone == 2 ? std::max(0.f, std::max(sh.body[17], sh.body[19]) * 0.01f)
                               : cd.zone == 3 ? std::max(0.f, sh.body[20] * 0.01f)
                               : std::max({0.f, sh.body[0], sh.body[1] * 0.75f, sh.body[2], sh.body[8] * 0.75f}) * 0.01f;
                const float effF = std::max(zf, avgFatF * 0.85f) + ov * 0.5f;
                CollEnt& ce = W->coll[k][W->nColl[k]++];
                ce.slot = csl;
                ce.radius = cd.baseRadius + cd.fatGain * std::min(2.8f, effF);
                ce.zBand = cd.zBand;
                ce.zone = cd.zone;
            }
        }
        if (sameLayout) {
            if (live->arm[k] == W->arm[k]) {
                memcpy(W->armBq[k], live->armBq[k], 16); memcpy(W->armLq[k], live->armLq[k], 16); W->armQSeen[k] = live->armQSeen[k];
            }
            if (live->fore[k] == W->fore[k]) {
                memcpy(W->foreBq[k], live->foreBq[k], 16); memcpy(W->foreLq[k], live->foreLq[k], 16); W->foreQSeen[k] = live->foreQSeen[k];
            }
            if (live->hand[k] == W->hand[k]) {
                memcpy(W->handBq[k], live->handBq[k], 16); memcpy(W->handLq[k], live->handLq[k], 16); W->handQSeen[k] = live->handQSeen[k];
            }
        }
    }

    // Do not adopt a bind that collapses fit/skin counts for the SAME
    // sub-skeleton layout: that means the game handed us a transient
    // skeleton object (pointer-only swap, same subHash) whose skin/bone
    // arrays are only partially populated. Keeping the last good binding
    // avoids a multi-frame moderate collapse (nFit 194->2, armColl 22->7)
    // until the object is repopulated or swapped back. runPoseSlot matches
    // the new object pointer via subHash, so fits keep applying meanwhile.
    // Legitimate outfit changes have a different subHash and always publish.
    const bool collapsedBind = live && live->subHash && live->subHash == subHash && live->slots == s.n &&
        ((live->nFit >= 8 && W->nFit < live->nFit / 2) ||
         (live->nSkin >= 16 && W->nSkin < live->nSkin / 2));
    const bool lowLodBind = (ef.garmentCount > 0 && W->nFit < 10 && subInfos.size() > 2) ||
                            (W->armCollOn && W->nColl[0] < 14);
    if (outIncomplete) *outIncomplete = collapsedBind || lowLodBind;
    if (!collapsedBind) {
        ps.ring.live.store(W, std::memory_order_release);
    }
    ps.skel.store(s.obj, std::memory_order_release);
    ps.boundSubHash = subHash;
    ps.boundSlots = s.n;

    // One-shot diagnostic summary when player fit configuration changes (zero per-frame spam)
    if (isPlayer) {
        static std::string g_lastFitLog;
        std::string names;
        int nNamed = 0;
        for (const SubInfo& si : subInfos) {
            if (si.drawable.empty()) continue;
            if (nNamed < 6) {
                if (!names.empty()) names += ",";
                names += si.drawable;
            }
            ++nNamed;
        }
        if (names.empty()) names = (ef.garmentCount > 0) ? "(metaped-only)" : "(naked)";
        std::string sampleBones;
        if (W->nFit == 0 && ef.garmentCount > 0 && subInfos.size() > 1) {
            int ns = 0;
            for (size_t i = 1; i < subInfos.size() && ns < 4; ++i) {
                const SubInfo& si = subInfos[i];
                if (!si.barr || si.bcnt == 0) continue;
                const uint16_t lim = std::min<uint16_t>(si.bcnt, 8);
                for (uint16_t b = 0; b < lim && ns < 4; ++b) {
                    uintptr_t nptr = 0; char bn[48] = {};
                    if (!rd(si.barr + size_t(b) * 0x50 + 0x30, nptr) || !readCStr(nptr, bn, sizeof bn)) continue;
                    if (!sampleBones.empty()) sampleBones += ",";
                    sampleBones += bn;
                    ++ns;
                }
            }
        }
        char buf[512];
        snprintf(buf, sizeof buf,
                 "fit [%s fat=%.0f%%] worn=%d [%s] cov=%c%c%c%c tuck=%.0f/%.0f/%.0f/%.0f%% nSkin=%d nFit=%d armColl=%d(%d) sub=%zu slots=%d/%u%s%s%s",
                 whoName(who), double(avgFat(sh)), ef.garmentCount, names.c_str(),
                 ef.covBelly ? 'U' : '-', ef.covChest ? 'C' : '-', ef.covButt ? 'B' : '-', ef.covArms ? 'A' : '-',
                 double(ef.tuck[0] * 100.f), double(ef.tuck[1] * 100.f),
                 double(ef.tuck[2] * 100.f), double(ef.tuck[3] * 100.f),
                 W->nSkin, W->nFit, W->armCollOn ? 1 : 0, W->nColl[0], subInfos.size(), s.n, s.count,
                 collapsedBind ? " (kept prev)" : (lowLodBind ? " (low-lod retry)" : ""),
                 sampleBones.empty() ? "" : " sample=", sampleBones.c_str());
        if (g_lastFitLog != buf) {
            g_lastFitLog = buf;
            util::log("bodyshape: %s", buf);
        }
    }
    return true;
}

void clearSlot(PedSlot& ps) {
    ps.ring.live.store(nullptr, std::memory_order_release);
    ps.skel.store(0, std::memory_order_release);
    ps.hlOwner.store(0, std::memory_order_relaxed);
    ps.hlMap.store(0, std::memory_order_relaxed);
    ps.hlState.store(0, std::memory_order_relaxed);
    ps.hlNow.store(0.f, std::memory_order_relaxed);
    ps.hlWorkN.store(0, std::memory_order_relaxed);
    ps.sleeveValid.store(false, std::memory_order_relaxed);
    ps.ped = 0;
    ps.who = -1;
    ps.isPlayer = false;
    ps.sizeWritten = false;
    ps.boundSubHash = 0;
    ps.boundSlots = 0;
    ps.phys.reset();
    ps.mhist = MotionHist{};
    ps.curMotion = bs_physics::PedMotion{};
    ps.postureFlex = 0.f;
    ps.foreSmooth[0] = bs_arms::ArmSmoothState{};
    ps.foreSmooth[1] = bs_arms::ArmSmoothState{};
    ps.sleeveForeValid[0] = false;
    ps.sleeveForeValid[1] = false;
}
#endif  // _WIN32 && _MSC_VER

// ============================================================================================
//  Applying: UI fiber, every frame
// ============================================================================================
uintptr_t g_ped = 0;
int g_pedWho = -1;
std::map<uint32_t, float> g_written;
std::map<uint32_t, std::pair<int, double>> g_fights;
std::set<uint32_t> g_letGo;
bool g_sizeWritten = false;
bool g_poseOk = false, g_jobsOk = false, g_jobsTried = false, g_setterOk = false, g_setterTried = false, g_weightOk = false, g_weightTried = false, g_fatLabelOk = false, g_fatLabelTried = false;
int g_poseTries = 0;
double g_poseRetryAt = 0;
double g_nextBind = 0, g_nextMultiScan = 0, g_nextGarmentScan = 0, g_extraDofAt = 0;
bool g_said = false;
bool g_baseRead = false;
double g_heldSaid = -100;       // another mod sets the body too: said at most every 10 s
float g_curLoveTrimPct = 0.f;

void wanted(const Shape& sh, int who, const std::vector<std::pair<uint32_t, bool>>& present,
            float loveTrimPct, std::map<uint32_t, float>& out) {
    out.clear();
    auto has = [&](uint32_t id) {
        for (auto& p : present) if (p.first == id) return true;
        return false;
    };
    auto baseOf = [&](uint32_t id) { auto it = sh.base.find(id); return it != sh.base.end() ? it->second : 0.f; };
    auto smooth01 = [](float x) {
        x = std::min(1.f, std::max(0.f, x));
        return x * x * (3.f - 2.f * x);
    };
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (!has(c.more)) continue;
        float pct = sh.body[i];

        // Case A: Subcutaneous muscle burial (gated by Auto Natural Proportions)
        if (sh.autoShape && c.kind == 2 && pct == 0.f) {
            float lf = 0.f, bf = 0.f;
            switch (i) {
                case 1:  lf = sh.body[0]; bf = 0.86f; break;                                      // chest_muscle
                case 9:  lf = sh.body[8]; bf = 0.88f; break;                                      // belly_muscle
                case 12: lf = std::max(sh.body[11], sh.body[8] * 0.85f); bf = 0.82f; break;       // love_handles_muscle
                case 14: lf = sh.body[13]; bf = 0.78f; break;                                     // hip_muscle
                case 18: lf = sh.body[17]; bf = 0.50f; break;                                     // butt_muscle
                case 21: lf = sh.body[20]; bf = 0.72f; break;                                     // thigh_muscle
                case 23: lf = sh.body[22]; bf = 0.60f; break;                                     // calf_muscle
                case 25: lf = sh.body[24]; bf = 0.78f; break;                                     // shoulder_muscle
                case 27: case 28: case 29: lf = sh.body[26]; bf = 0.80f; break;                   // upper_arm/biceps/triceps
                case 31: lf = sh.body[30]; bf = 0.62f; break;                                     // forearm_muscle
                case 33: lf = sh.body[32]; bf = 0.82f; break;                                     // back_muscle
                case 35: lf = sh.body[34]; bf = 0.72f; break;                                     // neck_muscle
                default: break;
            }
            if (lf > 30.f) {
                const float bval = baseOf(c.more);
                if (bval > 0.02f) {
                    const float softT = smooth01((lf - 30.f) / 140.f);
                    out[c.more] = std::min(kCtlMax, std::max(kCtlMin, bval * (1.f - bf * softT)));
                }
            }
            continue;
        }

        // Case B: Anatomical shape coupling (gated by Auto Natural Proportions)
        if (sh.autoShape && c.kind == 0 && pct == 0.f) {
            if (i == 10 && sh.body[8] > 35.f) {                                                   // belly_round
                pct = smooth01((sh.body[8] - 35.f) / 215.f) * 135.f;
            } else if (i == 2) {                                                                  // breast_size
                if (who == LUCIA && sh.body[0] > 40.f)
                    pct = smooth01((sh.body[0] - 40.f) / 210.f) * 48.f;
                else if (who != LUCIA && sh.body[0] > 65.f)
                    pct = smooth01((sh.body[0] - 65.f) / 185.f) * 22.f;
            } else if (i == 3) {                                                                  // breast_height (Lucia gravity settle)
                const float cf = std::max(sh.body[0], sh.body[2]);
                if (who == LUCIA && cf > 55.f) pct = -smooth01((cf - 55.f) / 195.f) * 32.f;
            } else if (i == 4) {                                                                  // breast_spacing (Lucia natural fullness)
                const float cf = std::max(sh.body[0], sh.body[2]);
                if (who == LUCIA && cf > 90.f) pct = -smooth01((cf - 90.f) / 160.f) * 18.f;
            } else if (i == 5) {                                                                  // breast_round
                const float cf = std::max(sh.body[0], sh.body[2]);
                if (who == LUCIA && cf > 35.f)
                    pct = smooth01((cf - 35.f) / 215.f) * 55.f;
                else if (who != LUCIA && sh.body[0] > 65.f)
                    pct = smooth01((sh.body[0] - 65.f) / 185.f) * 28.f;
            } else if (i == 6) {                                                                  // cleavage (Lucia only)
                const float cf = std::max(sh.body[0], sh.body[2]);
                if (who == LUCIA && cf > 50.f) pct = smooth01((cf - 50.f) / 200.f) * 30.f;
            } else if (i == 7) {                                                                  // chest_height
                const float cf = (who == LUCIA) ? std::max(sh.body[0], sh.body[2]) : sh.body[0];
                if (cf > 50.f) pct = -smooth01((cf - 50.f) / 200.f) * (who == LUCIA ? 38.f : 34.f);
            } else if (i == 16) {                                                                 // hip_height
                const float hf = std::max(sh.body[13], sh.body[17]);
                if (hf > 60.f) pct = -smooth01((hf - 60.f) / 190.f) * 24.f;
            } else if (i == 19 && sh.body[17] > 50.f) {                                           // butt_size
                pct = smooth01((sh.body[17] - 50.f) / 200.f) * (who == LUCIA ? 80.f : 48.f);
            }
        }

        if (pct == 0.f) continue;
        // Attenuate love_handles under tight dresses/skirts/jeans per HeavyWeight garments.ini rule
        if (i == 11 && loveTrimPct > 0.f && pct > 0.f) {
            pct *= (1.f - std::min(0.60f, loveTrimPct * 0.01f));
        }
        float s = pct / 100.f;
        // Case C: Biological distal-limb fat restraint above 100% (gated by Auto Natural Proportions)
        if (sh.autoShape && s > 1.0f) {
            if (i == 30) s = 1.0f + (s - 1.0f) * 0.52f;                                           // forearm_fat
            else if (i == 22) s = 1.0f + (s - 1.0f) * 0.62f;                                      // calf_fat
            else if (i == 24) s = 1.0f + (s - 1.0f) * 0.72f;                                      // shoulder_fat
            else if (i == 34) s = 1.0f + (s - 1.0f) * 0.78f;                                      // neck_fat
        }
        const bool pair = c.less && has(c.less);
        out[c.more] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.more) + (pair ? std::max(s, 0.f) : s)));
        if (pair) out[c.less] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.less) + std::max(-s, 0.f)));
    }
}

#if defined(_WIN32) && defined(_MSC_VER)
std::vector<Dof> g_dofs;
uint64_t pedObject() { return metaped::pedObject(game::me()); }

int whoOf(const Ped& p) {
    const uint32_t ch = uint32_t(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(p));
    if (ch == kJasonHash) return JASON;
    if (ch == kLuciaHash) return LUCIA;
    for (int w : {JASON, LUCIA}) {
        const Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(w == JASON ? kJasonHash : kLuciaHash);
        if (pc.valid() && PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc) == p) return w;
    }
    return -1;
}
Ped g_whoPed;
int g_whoCached = -1;
uint64_t g_whoAt = 0;
int playedWho() {
    if (game::transformed()) return -1;
    const Ped me = game::me();
    if (!game::exists(me)) return -1;
    const uint64_t t = GetTickCount64();
    if (me == g_whoPed && t - g_whoAt < 2000) return g_whoCached;
    const int who = whoOf(me);
    if (who != g_whoCached || me != g_whoPed)
        util::log("bodyshape: the ped played is %s", who == JASON ? "Jason" : who == LUCIA ? "Lucia" : "not Jason or Lucia");
    g_whoPed = me, g_whoCached = who, g_whoAt = t;
    return who;
}

bool ours(uint32_t id) {
    for (const Control& c : kControls)
        if (c.more == id || (c.less && c.less == id)) return true;
    return false;
}
void readBase(uintptr_t store, Shape& sh, int who) {
    dofsOf(store, g_dofs);
    int added = 0;
    for (const Dof& d : g_dofs)
        if (d.has && ours(d.id) && !sh.base.count(d.id)) {
            float own = d.value;
            undo::bodyOwn(game::me(), d.id, &own);  // an addon's value on it now isn't the character's: this is saved
            sh.base[d.id] = std::min(kCtlMax, std::max(kCtlMin, own));
            ++added;
        }
    if (added) {
        util::log("bodyshape: %s's own body read: %d control values kept as the base", whoName(who), added);
        touch();
    }
}

void updateMotion(PedSlot& ps, const Ped& pedHandle, double now) {
    ps.curMotion.valid = false;
    if (!game::exists(pedHandle)) return;
    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(pedHandle, TRUE);
    const float yaw = ENTITY::GET_ENTITY_HEADING(pedHandle) * (3.14159265f / 180.f);
    if (!std::isfinite(pos.x + pos.y + pos.z + yaw)) return;
    MotionHist& h = ps.mhist;
    const double dt = now - h.time;
    const float dx = pos.x - h.pos[0], dyP = pos.y - h.pos[1], dz = pos.z - h.pos[2];
    const float dp2 = dx * dx + dyP * dyP + dz * dz;
    if (h.init && dt > 0.004 && dt < 0.25 && dp2 < 25.0f) {
        const float rawV[3] = {float(dx / dt), float(dyP / dt), float(dz / dt)};
        if (h.velInit) {
            const float emaV[3] = {
                h.vel[0] + (rawV[0] - h.vel[0]) * 0.5f,
                h.vel[1] + (rawV[1] - h.vel[1]) * 0.5f,
                h.vel[2] + (rawV[2] - h.vel[2]) * 0.5f,
            };
            const float aw[3] = {
                float((emaV[0] - h.velPrev[0]) / dt),
                float((emaV[1] - h.velPrev[1]) / dt),
                float((emaV[2] - h.velPrev[2]) / dt),
            };
            const float c = std::cos(yaw), sn = std::sin(yaw);
            ps.curMotion.aLocal[0] = aw[0] * c + aw[1] * sn;
            ps.curMotion.aLocal[1] = -aw[0] * sn + aw[1] * c;
            ps.curMotion.aLocal[2] = aw[2];
            float dy = yaw - h.yaw;
            while (dy > 3.14159265f) dy -= 6.2831853f;
            while (dy < -3.14159265f) dy += 6.2831853f;
            ps.curMotion.yawRate = float(dy / dt);
            ps.curMotion.valid = true;
            h.velPrev[0] = h.vel[0]; h.velPrev[1] = h.vel[1]; h.velPrev[2] = h.vel[2];
            h.vel[0] = emaV[0]; h.vel[1] = emaV[1]; h.vel[2] = emaV[2];
        } else {
            h.vel[0] = h.velPrev[0] = rawV[0];
            h.vel[1] = h.velPrev[1] = rawV[1];
            h.vel[2] = h.velPrev[2] = rawV[2];
            h.velInit = true;
        }
    } else {
        h.velInit = false;
    }
    h.pos[0] = pos.x; h.pos[1] = pos.y; h.pos[2] = pos.z;
    h.yaw = yaw; h.time = now; h.init = true;
}

// Whose code runs when the game's body setter is called: its first jumps followed to a module's file name, without .asi.
std::string setterOwner() {
    uintptr_t at = g_base + kSetParam;
    for (int hop = 0; hop < 6; ++hop) {
        uint8_t b[14] = {};
        int32_t rel = 0;
        uintptr_t to = 0;
        if (!peek(at, b, sizeof b)) break;
        if (b[0] == 0xE9) {
            memcpy(&rel, b + 1, 4);
            to = at + 5 + rel;
        } else if (b[0] == 0xFF && b[1] == 0x25) {
            memcpy(&rel, b + 2, 4);
            if (!rd(at + 6 + rel, to)) break;
        } else if (b[0] == 0x48 && b[1] == 0xB8 && b[10] == 0xFF && b[11] == 0xE0) {
            memcpy(&to, b + 2, 8);
        } else {
            break;
        }
        at = to;
        HMODULE mod = nullptr;
        if (inImage(at) || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                               reinterpret_cast<LPCWSTR>(at), &mod))
            continue;  // a stub on the way
        char path[MAX_PATH] = {};
        if (!GetModuleFileNameA(mod, path, MAX_PATH - 1)) break;
        std::string name = path;
        name = name.substr(name.find_last_of("\\/") + 1);
        name = name.substr(0, name.rfind('.'));
        const std::string low = util::lower(name);
        return (low == "vicehook" || low == "kerosene") ? std::string() : name;
    }
    return std::string();
}

bool setterHooked() { return !g_setterOk && !sigOk(kCoreSigs[1]); }
void sayHeld(size_t values, double now) {
    if (now - g_heldSaid < 10.0) return;
    g_heldSaid = now;
    std::string who = setterOwner();
    if (who.empty()) who = i18n::tr("another mod");
    util::log("bodyshape: %d values were replaced, by %s, which has the game's body setter: left to it", int(values), who.c_str());
    util::notify("Body Shape: %s sets this body, so only the size changes. Turn that mod off to use the sliders and presets", who.c_str());
}

void applyBody(uintptr_t ped, int who, const Shape& sh, float loveTrimPct, double now, SetterTable& stbl, int& stblCount) {
    const uintptr_t store = storeOf(ped);
    if (!store) return;
    dofsOf(store, g_dofs);
    std::vector<std::pair<uint32_t, bool>> present;
    present.reserve(g_dofs.size());
    for (const Dof& d : g_dofs) present.emplace_back(d.id, d.has);
    std::map<uint32_t, float> want;
    wanted(sh, who, present, loveTrimPct, want);

    for (auto it = g_written.begin(); it != g_written.end();) {
        if (want.count(it->first)) { ++it; continue; }
        auto b = sh.base.find(it->first);
        if (b != sh.base.end()) guardedSet(store, it->first, b->second);
        it = g_written.erase(it);
    }
    if (stblCount < 16 && !want.empty()) {
        SetterStoreEntry& se = stbl.stores[stblCount++];
        se.store = store;
        se.count = 0;
        for (const auto& w : want) {
            if (g_letGo.count(w.first)) continue;
            if (se.count < 64) {
                se.ids[se.count] = w.first;
                se.vals[se.count] = w.second;
                ++se.count;
            }
        }
    }
    std::vector<std::pair<uint32_t, float>> put;
    size_t lost = 0;
    for (const auto& w : want) {
        if (g_letGo.count(w.first)) continue;
        const Dof* d = nullptr;
        for (const Dof& x : g_dofs) if (x.id == w.first) { d = &x; break; }
        if (!d) continue;
        if (d->has && std::fabs(d->value - w.second) <= 1e-4f) continue;
        if (!g_setterOk) {
            auto& f = g_fights[w.first];
            if (now - f.second > 3.0) f = {0, now};
            if (++f.first > 45) {
                g_letGo.insert(w.first);
                ++lost;
                util::log("bodyshape: game keeps resetting control %08X (%d times in %.1f s): left to game", w.first, f.first, now - f.second);
                continue;
            }
        }
        if (guardedSet(store, w.first, w.second)) {
            g_written[w.first] = w.second;
            put.push_back(w);
        }
    }
    const bool hooked = (lost >= 6 || put.size() >= 6) && setterHooked();
    if (hooked && lost >= 6) return sayHeld(lost, now);
    if (!hooked || put.size() < 6) return;
    dofsOf(store, g_dofs);
    size_t other = 0;
    for (const auto& w : put)
        for (const Dof& d : g_dofs)
            if (d.id == w.first) other += std::fabs(d.value - w.second) > 0.01f;
    if (other * 2 <= put.size()) return;
    for (const auto& w : want) g_letGo.insert(w.first);
    sayHeld(other, now);
}

void ensureHooks(double now) {
    if (!g_setterOk && !g_setterTried) {
        g_setterTried = true;
        const std::string why = installHook(H_SETTER);
        if (why.empty()) { attach(H_SETTER, reinterpret_cast<void*>(&setterDetour)); g_setterOk = true; }
        else util::log("bodyshape: setter hook skipped (%s); falling back to post-write", why.c_str());
    } else if (g_setterOk && g_sites[H_SETTER].h && g_sites[H_SETTER].h->cb != reinterpret_cast<void*>(&setterDetour)) {
        attach(H_SETTER, reinterpret_cast<void*>(&setterDetour));
    }
    if (!g_weightOk && !g_weightTried) {
        g_weightTried = true;
        const std::string why = installHook(H_WEIGHT);
        if (why.empty()) { attach(H_WEIGHT, reinterpret_cast<void*>(&weightDetour)); g_weightOk = true; }
        else util::log("bodyshape: pause-menu weight hook skipped (%s)", why.c_str());
    } else if (g_weightOk && g_sites[H_WEIGHT].h && g_sites[H_WEIGHT].h->cb != reinterpret_cast<void*>(&weightDetour)) {
        attach(H_WEIGHT, reinterpret_cast<void*>(&weightDetour));
    }
    if (!g_fatLabelOk && !g_fatLabelTried) {
        g_fatLabelTried = true;
        if (initTextTable()) {
            const std::string why = installHook(H_FATLABEL);
            if (why.empty()) { attach(H_FATLABEL, reinterpret_cast<void*>(&fatLabelDetour)); g_fatLabelOk = true; }
            else util::log("bodyshape: pause-menu fat label hook skipped (%s)", why.c_str());
        }
    } else if (g_fatLabelOk && g_sites[H_FATLABEL].h && g_sites[H_FATLABEL].h->cb != reinterpret_cast<void*>(&fatLabelDetour)) {
        attach(H_FATLABEL, reinterpret_cast<void*>(&fatLabelDetour));
    }
    if (!g_poseWhy.empty() || g_poseFault.load()) return;
    if (!g_poseOk) {
        if (now < g_poseRetryAt) return;
        const std::string why = installHook(H_POSE);
        if (!why.empty()) {
            if (++g_poseTries < 4 && why.find("stayed inside") != std::string::npos) {
                g_poseRetryAt = now + 5.0;
                return;
            }
            g_poseWhy = why;
            util::log("bodyshape: pose hook failed: %s", why.c_str());
            return;
        }
        attach(H_POSE, reinterpret_cast<void*>(&poseCallback));
        g_poseOk = true;
    } else if (g_sites[H_POSE].h && g_sites[H_POSE].h->cb != reinterpret_cast<void*>(&poseCallback)) {
        attach(H_POSE, reinterpret_cast<void*>(&poseCallback));
    }
    // Always install H_COPY & H_POSEJOB whenever ANY pose/fit/bounce/stance/height feature is active
    if (!g_jobsOk && !g_jobsTried) {
        g_jobsTried = true;
        std::string why = installHook(H_COPY);
        if (why.empty()) why = installHook(H_POSEJOB);
        if (why.empty()) {
            attach(H_COPY, reinterpret_cast<void*>(&copyJobCallback));
            attach(H_POSEJOB, reinterpret_cast<void*>(&poseJobCallback));
            g_jobsOk = true;
        } else {
            util::log("bodyshape: copy/pose job hooks skipped (%s)", why.c_str());
        }
    }
}

// Discover secondary targets (companion lead + pause-menu/cutscene twins from PedPool 0x0ABB6918)
struct ExtraPed { uintptr_t ped = 0; int who = -1; Ped handle{}; };
struct ExtraDofCache { uintptr_t ped = 0; uintptr_t store = 0; std::map<uint32_t, float> want; };
std::vector<ExtraDofCache> g_extraDofCache;
uintptr_t g_modelPtr[2] = {};
void scanExtraPeds(uintptr_t activePed, int activeWho, std::vector<ExtraPed>& out) {
    out.clear();
    // Remember active character's model pointer (+0x20)
    if (activePed && (activeWho == JASON || activeWho == LUCIA)) {
        uintptr_t mp = 0;
        if (rd(activePed + 0x20, mp) && mp > 0x10000) g_modelPtr[activeWho] = mp;
    }
    // 1) Companion lead via PERSCHAR
    const int other = 1 - activeWho;
    if (other == JASON || other == LUCIA) {
        const Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(other == JASON ? kJasonHash : kLuciaHash);
        if (pc.valid()) {
            const Ped op = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
            if (game::exists(op)) {
                const uintptr_t oObj = uintptr_t(metaped::pedObject(op));
                if (oObj && oObj != activePed) {
                    uintptr_t mp = 0;
                    if (rd(oObj + 0x20, mp) && mp > 0x10000) g_modelPtr[other] = mp;
                    out.push_back({oObj, other, op});
                }
            }
        }
    }
    // 2) PedPool scan for Jason/Lucia twins (pause menu, cutscene doubles)
    uintptr_t activeVt = 0, pool = 0, items = 0;
    uint32_t elemSize = 0;
    if (!activePed || !rd(activePed, activeVt) || !inImage(activeVt)) return;
    if (!rd(g_base + kPedPool, pool) || pool < 0x10000) return;
    if (!rd(pool, items) || items < 0x10000 || !rd(pool + 8, elemSize)) return;
    if (elemSize < 0x100 || elemSize > 0x10000) return;
    for (int i = 0; i < 256 && int(out.size()) < kMaxPeds - 1; ++i) {
        const uintptr_t cand = items + size_t(i) * elemSize;
        if (cand == activePed) continue;
        uintptr_t vt = 0, mp = 0;
        if (!rd(cand, vt) || vt != activeVt) continue;
        if (!rd(cand + 0x20, mp) || mp < 0x10000) continue;
        int matchWho = -1;
        if (g_modelPtr[JASON] && mp == g_modelPtr[JASON]) matchWho = JASON;
        else if (g_modelPtr[LUCIA] && mp == g_modelPtr[LUCIA]) matchWho = LUCIA;
        if (matchWho < 0) continue;
        bool dup = false;
        for (const auto& ep : out) if (ep.ped == cand) { dup = true; break; }
        if (!dup) out.push_back({cand, matchWho, Ped{}});
    }
}

std::vector<ExtraPed> g_extraPeds;
#endif

}  // namespace

// ============================================================================================
//  Public
// ============================================================================================
bool supported(std::string* why) {
#if defined(_WIN32) && defined(_MSC_VER)
    const bool ok = check();
    if (!ok && why) *why = g_why;
    return ok;
#else
    if (g_simOn) return true;
    if (why) *why = "needs game build 1.0.2.1";
    return false;
#endif
}
bool poseHookFirst() {
#if defined(_WIN32) && defined(_MSC_VER)
    static double s_again = 0;  // each try holds every thread of the game for a moment: not each frame
    if (util::now() < s_again) return false;
    if (!check() || !g_poseWhy.empty()) return true;
    const std::string why = installHook(H_POSE);
    if (why.find("stayed inside") == std::string::npos) return true;
    s_again = util::now() + 1.0;
    util::log("bodyshape: pose hook not in place yet (%s): no bone is changed until it is", why.c_str());
    return false;
#else
    return true;
#endif
}
bool holdsControl(Ped ped, uint32_t control) {
#if defined(_WIN32) && defined(_MSC_VER)
    if (!(ped == game::me())) return false;
    load();
    if (!check() || g_coreFault.load()) return false;
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (c.more != control && (!c.less || c.less != control)) continue;
        if ((g_written.count(c.more) || g_written.count(c.less)) && g_ped == uintptr_t(pedObject())) return true;
        const int who = playedWho();
        return who >= 0 && g_s[who].body[i] != 0;
    }
#else
    (void)ped, (void)control;
#endif
    return false;
}
bool holdsBone(Ped ped, int tag) {
#if defined(_WIN32) && defined(_MSC_VER)
    if (!(ped == game::me())) return false;
    load();
    if (!check() || !g_poseWhy.empty() || g_poseFault.load()) return false;
    const int who = playedWho();
    if (who < 0) return false;
    const Shape& sh = g_s[who];
    for (int i = 0; i < NF; ++i)
        for (const char* bone : kFace[i].bone)
            if (sh.face[i] != 0 && bone && boneTag(bone) == tag) return true;
    if (anyFit(sh) || anyBounce(sh) || sh.autoFit || sh.autoVolume)
        for (const FitBone& b : kFitBones)
            if (boneTag(b.name) == tag) return true;
    if (sh.stand && sh.size > 100.f)
        for (const char* bone : {"skel_root", "skel_l_thigh", "skel_l_calf", "skel_l_foot", "skel_r_thigh", "skel_r_calf", "skel_r_foot"})
            if (boneTag(bone) == tag) return true;
#else
    (void)ped, (void)tag;
#endif
    return false;
}
void simSet(bool on, int who) {
    g_simOn = on;
    g_simWho = who == JASON ? JASON : LUCIA;
}

void tick(double now) {
    load();
    if (g_dirtySave && now >= g_saveAt) {
        g_dirtySave = false;
        save();
    }
#if defined(_WIN32) && defined(_MSC_VER)
    if (!check()) return;
    if (g_coreFault.load()) {
        static bool told = false;
        if (!told) {
            told = true;
            util::log("bodyshape: a game call faulted: Body Shape is off until restart");
            util::toast("Body Shape: a game call failed; it's off until restart (ViceHook.log)");
        }
        return;
    }
    if (g_poseFault.load() == 1) {
        g_poseFault.store(2);
        util::log("bodyshape: pose callback faulted: pose features off until restart");
        util::toast("Body Shape: face, fit and bounce switched off after a fault (ViceHook.log)");
    }

    // Keep pause-menu weight & fat-tier label hook targets updated even if nothing else changed
    g_weightLb[JASON].store(effectiveWeightLb(g_s[JASON], JASON), std::memory_order_relaxed);
    g_weightLb[LUCIA].store(effectiveWeightLb(g_s[LUCIA], LUCIA), std::memory_order_relaxed);
    for (int w = 0; w < 2; ++w) {
        if (anyBody(g_s[w])) {
            g_fatTier[w].store(bs_garments::fatTierFromAvgPct(avgFat(g_s[w])), std::memory_order_relaxed);
        } else {
            g_fatTier[w].store(-1, std::memory_order_relaxed);
            restoreFatLabel(w);
        }
    }

    bool ours = false;
    if (g_root >= 0 && ui::isOpen()) {
        const int m = ui::currentMenu();
        ours = m == g_root || m == g_bodyPresetMenu || m == g_presetMenu || m == g_faceMenu || m == g_fitMenu ||
               m == g_wornMenu || m == g_garmentEditMenu || m == g_bounceMenu || m == g_stanceMenu;
        for (int g : g_groupMenu) ours = ours || m == g;
        for (int g : g_faceSect) ours = ours || m == g;
    }
    static int shown = -2;
    if (!ours) shown = -2;
    if (!ours && !anyActive(g_s[0]) && !anyActive(g_s[1]) && g_written.empty() && !g_sizeWritten && !g_anyJobActive.load())
        return;

    const int who = playedWho();
    g_who = who;
    g_whoAtomic.store(who, std::memory_order_relaxed);
    if (ours && who != shown) {
        shown = who;
        ui::refresh();
    }
    if (who < 0) {
        for (int i = 0; i < kMaxPeds; ++i) clearSlot(g_slots[i]);
        g_anyJobActive.store(false, std::memory_order_release);
        clearSetterTable();
        g_phoneUp.store(false, std::memory_order_relaxed);
        g_ragdoll.store(false, std::memory_order_relaxed);
        g_inVehicle.store(false, std::memory_order_relaxed);
        g_ducking.store(false, std::memory_order_relaxed);
        return;
    }

    Shape& sh = g_s[who];
    const Ped me = game::me();
    const uintptr_t ped = uintptr_t(pedObject());
    if (!ped) return;

    const bool phoneNow = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) != FALSE;
    const bool phonePrev = g_phoneUp.exchange(phoneNow, std::memory_order_relaxed);
    if (phoneNow != phonePrev) util::log("bodyshape: mobile phone %s", phoneNow ? "up (keeping phone arm & prop)" : "down");
    g_ragdoll.store(PED::IS_PED_RAGDOLL(me) != FALSE, std::memory_order_relaxed);
    const bool inVehNow = (PED::IS_PED_SITTING_IN_ANY_VEHICLE(me) != FALSE) ||
                          (PED::IS_PED_GETTING_INTO_A_VEHICLE(me) != FALSE);
    g_inVehicle.store(inVehNow, std::memory_order_relaxed);
    g_ducking.store(PED::IS_PED_DUCKING(me) != FALSE, std::memory_order_relaxed);

    // --- Object / weapon / prop / NPC interaction polling (UI fiber only, NEVER inside pose hooks) ---
    const bool climbing  = PED::IS_PED_CLIMBING(me) != FALSE;
    const bool ladder    = PED::_IS_PED_CLIMBING_LADDER(me) != FALSE;
    const bool vaulting  = PED::IS_PED_VAULTING(me) != FALSE;
    const bool swimming  = PED::IS_PED_SWIMMING(me) != FALSE;
    const bool melee     = PED::IS_PED_IN_MELEE_COMBAT(me) != FALSE;
    const bool shooting  = PED::IS_PED_SHOOTING(me) != FALSE;
    const bool reloading = PED::IS_PED_RELOADING(me) != FALSE;
    const bool coverAim  = PED::IS_PED_AIMING_FROM_COVER(me) != FALSE;
    const bool freeAim   = PLAYER::IS_PLAYER_FREE_AIMING(0) != FALSE;
    const bool attachedObj = ENTITY::IS_ENTITY_ATTACHED_TO_ANY_OBJECT(me) != FALSE;
    const bool attachedPed = ENTITY::IS_ENTITY_ATTACHED_TO_ANY_PED(me) != FALSE;
    const bool inScenario  = TASK::IS_PED_ACTIVE_IN_SCENARIO(me, TRUE) != FALSE;
    const bool interacting = climbing || ladder || vaulting || swimming || melee || shooting || reloading ||
                             coverAim || freeAim || attachedObj || attachedPed || inScenario;
    g_interacting.store(interacting, std::memory_order_relaxed);

    // Smooth chest-to-chest NPC contact: 1.0 when attached to a ped, else ramp 0..1 as the nearest
    // living non-player ped distance drops 0.85m -> 0.45m.
    float npcTarget = 0.f;
    if (attachedPed) {
        npcTarget = 1.f;
    } else {
        const float nearDist = 0.85f;   // contact begins
        const float touchDist = 0.45f;  // full contact
        float best = nearDist;
        for (const Ped& cp : game::nearbyPeds(nearDist, 8)) {
            if (!ENTITY::DOES_ENTITY_EXIST(cp) || PED::IS_PED_DEAD_OR_DYING(cp, TRUE) != FALSE) continue;
            const float d = game::dist(game::coords(cp), game::coords(me));
            if (d < best) best = d;
        }
        if (best <= touchDist) npcTarget = 1.f;
        else if (best < nearDist) npcTarget = 1.f - (best - touchDist) / (nearDist - touchDist);
    }
    static double npcLastT = 0.0;
    const double npcDt = (npcLastT > 0.0) ? (now - npcLastT) : 0.0;
    npcLastT = now;
    const float npcPrev = g_npcContact.load(std::memory_order_relaxed);
    float npcNow = npcPrev;
    if (npcDt > 0.0 && npcDt < 0.25f) {
        const float alpha = std::min(1.f, float(npcDt) * 6.0f);  // ~0.17 s time constant
        npcNow = npcPrev + (npcTarget - npcPrev) * alpha;
    } else {
        npcNow = npcTarget;
    }
    g_npcContact.store(npcNow, std::memory_order_relaxed);

    if (ped != g_ped || who != g_pedWho) {
        if (ped == g_ped && g_pedWho >= 0 && !g_written.empty()) {
            const uintptr_t store = storeOf(ped);
            for (const auto& w : g_written) {
                auto b = g_s[g_pedWho].base.find(w.first);
                if (store && b != g_s[g_pedWho].base.end()) guardedSet(store, w.first, b->second);
            }
        }
        if (ped == g_ped && g_pedWho >= 0 && g_sizeWritten && g_s[g_pedWho].own > 0) sizeSet(ped, g_s[g_pedWho].own - 1.f);
        g_written.clear();
        g_fights.clear();
        g_letGo.clear();
        g_sizeWritten = false;
        g_ped = ped;
        g_pedWho = who;
        g_slots[0].boundSubHash = 0;
        g_bodyDirty = true;
        g_baseRead = false;
        g_nextGarmentScan = 0;
    }

    // Install all needed hooks (pose, copy/pose jobs, setter, pause weight)
    ensureHooks(now);

    // Read own size & base controls once
    if (sh.own <= 0 && anyActive(sh)) {
        const float s = sizeNow(ped);
        if (s > 0.8f && s < 1.25f) {
            sh.own = s;
            util::log("bodyshape: %s's own size is %.3f", whoName(who), s);
            touch();
        }
    }
    if (!g_baseRead && anyBody(sh)) {
        if (const uintptr_t store = storeOf(ped)) {
            readBase(store, sh, who);
            g_baseRead = true;
        }
    }
    if (g_bodyDirty) { g_letGo.clear(); g_fights.clear(); }

    // Motion sampling for world-space spring impulses
    updateMotion(g_slots[0], me, now);

    // Periodic live garment inspection (every 0.5s or when changed)
    Skel skPlayer;
    const bool haveSkel = openSkel(ped, skPlayer);
    const uint64_t curSubHash = haveSkel ? computeSubHash(skPlayer.obj) : 0;
    const bool skelChanged = haveSkel &&
        (curSubHash != g_slots[0].boundSubHash ||
         skPlayer.n != g_slots[0].boundSlots ||
         skPlayer.obj != g_slots[0].skel.load(std::memory_order_acquire));
    const bool changed = g_bodyDirty || g_faceDirty || g_fitDirty || g_bounceDirty || g_stanceDirty || skelChanged;
    g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = g_stanceDirty = false;

    if (skelChanged || changed || now >= g_nextGarmentScan) {
        g_nextGarmentScan = now + 0.5;
        inspectWornGarments(me, haveSkel ? skPlayer.obj : 0, g_uiWorn);
    }

    // Compute EffectiveFit (strict uncovered-skin rule: tuck == 0 when naked!)
    const bs_garments::ZoneFatLevels zf = zoneFatOf(sh);
    const bs_garments::EffectiveFit ef = bs_garments::computeEffectiveFit(
        g_uiWorn, false, false, false, false, false, false, false, false, zf, g_gdb, sh.autoFit);
    g_curLoveTrimPct = ef.loveTrimPct;

    {
        char buf[160];
        snprintf(buf, sizeof buf, "%d item%s | tuck U%.0f%% C%.0f%% B%.0f%% A%.0f%% | hipTame %.0f%% loveTrim %.0f%%",
                 ef.garmentCount, ef.garmentCount == 1 ? "" : "s",
                 double(ef.tuck[0] * 100.f), double(ef.tuck[1] * 100.f),
                 double(ef.tuck[2] * 100.f), double(ef.tuck[3] * 100.f),
                 double(ef.hipPuffTamePct), double(ef.loveTrimPct));
        g_uiFitSummary = buf;
    }
    {
        float eff[6];
        for (int c = 0; c < 6; ++c)
            eff[c] = std::min(kFitHi, std::max(kFit[c].lo, sh.fit[c] + autoFitCm(sh, c, false)));
        char buf[160];
        snprintf(buf, sizeof buf, "%s | Ch%+.1f Wa%+.1f Hi%+.1f Lg%+.1f Sh%+.1f Bu%+.1f cm",
                 sh.autoFit ? "Auto ON" : "Manual",
                 double(eff[0]), double(eff[1]), double(eff[2]),
                 double(eff[3]), double(eff[4]), double(eff[5]));
        g_uiAutoCmSummary = buf;
    }
    {
        const EffVol ev = effectiveVolume(sh, who);
        char buf[160];
        snprintf(buf, sizeof buf, "%s | W %.0f%% D %.0f%% Lo %.0f%% | Arm +%.0f deg",
                 sh.autoVolume ? "Auto ON" : "Manual",
                 double(ev.widthPct), double(ev.depthPct), double(ev.lowerPct), double(ev.armDeg));
        g_uiVolSummary = buf;
    }
    {
        char buf[160];
        snprintf(buf, sizeof buf, "%s | fat %.0f%% mus %.0f%%",
                 sh.autoShape ? "Auto ON" : "Manual",
                 double(avgFat(sh)), double(avgMuscle(sh)));
        g_uiShapeSummary = buf;
    }
    {
        const float contact = g_npcContact.load(std::memory_order_relaxed);
        char buf[160];
        snprintf(buf, sizeof buf, "%s | interacting %s contact %.0f%%",
                 sh.autoPosture ? "Auto ON" : "Manual",
                 g_interacting.load(std::memory_order_relaxed) ? "yes" : "no",
                 double(contact * 100.f));
        g_uiPostureSummary = buf;
    }
    {
        int nGear = 0;
        for (const auto& wg : g_uiWorn)
            if (wg.cls.isBackGear || wg.cls.isWaistGear || wg.cls.isAccessory) ++nGear;
        char buf[160];
        snprintf(buf, sizeof buf, "%s | %d gear/prop item(s)",
                 sh.autoGearFit ? "Auto ON" : "Manual", nGear);
        g_uiGearSummary = buf;
    }

    // Body controls + double-buffered SetterTable
    SetterTable stbl{};
    int stblCount = 0;
    if ((anyBody(sh) && g_baseRead) || !g_written.empty())
        applyBody(ped, who, sh, ef.loveTrimPct, now, stbl, stblCount);

    // Body size
    const float own = sh.own > 0 ? sh.own : 1.f;
    const float want = std::min(kMaxSize, std::max(own, own * sh.size / 100.f));
    if (sh.own > 0 && want > own + 1e-4f) {
        sizeSet(ped, want - 1.f);
        g_sizeWritten = true;
    } else if (g_sizeWritten) {
        sizeSet(ped, own - 1.f);
        g_sizeWritten = false;
    }

    // Multi-ped scan (companion lead + PedPool twins) every 0.5s
    bool extraChanged = false;
    if (now >= g_nextMultiScan) {
        g_nextMultiScan = now + 0.5;
        const size_t prevN = g_extraPeds.size();
        std::vector<uintptr_t> prevPeds;
        prevPeds.reserve(prevN);
        for (const auto& ep : g_extraPeds) prevPeds.push_back(ep.ped);
        scanExtraPeds(ped, who, g_extraPeds);
        if (g_extraPeds.size() != prevN) extraChanged = true;
        else {
            for (size_t i = 0; i < prevN; ++i)
                if (g_extraPeds[i].ped != prevPeds[i]) { extraChanged = true; break; }
        }
    }

    // Companion/twin body DOFs: read/write throttled to 0.25s or on change; feed SetterTable every tick
    const bool refreshExtraDofs = changed || extraChanged || now >= g_extraDofAt;
    if (refreshExtraDofs) {
        g_extraDofAt = now + 0.25;
        g_extraDofCache.clear();
        for (const auto& ep : g_extraPeds) {
            Shape& esh = g_s[ep.who];
            if (!anyBody(esh) && !(esh.own > 0.f && esh.size > 100.f)) continue;
            const uintptr_t estore = storeOf(ep.ped);
            if (!estore) continue;
            if (anyBody(esh) && esh.base.empty()) readBase(estore, esh, ep.who);
            float eLoveTrim = 0.f;
            if (esh.autoFit) {
                Skel es;
                if (openSkel(ep.ped, es)) {
                    std::vector<bs_garments::WornGarment> ewg;
                    inspectWornGarments(ep.handle, es.obj, ewg);
                    const bs_garments::ZoneFatLevels ezf = zoneFatOf(esh);
                    const bs_garments::EffectiveFit eef = bs_garments::computeEffectiveFit(
                        ewg, false, false, false, false, false, false, false, false, ezf, g_gdb, esh.autoFit);
                    eLoveTrim = eef.loveTrimPct;
                }
            }
            if (anyBody(esh)) {
                std::vector<Dof> edofs;
                dofsOf(estore, edofs);
                std::vector<std::pair<uint32_t, bool>> epres;
                epres.reserve(edofs.size());
                for (const Dof& d : edofs) epres.emplace_back(d.id, d.has);
                ExtraDofCache ec;
                ec.ped = ep.ped;
                ec.store = estore;
                wanted(esh, ep.who, epres, eLoveTrim, ec.want);
                if (!ec.want.empty()) {
                    for (const auto& w : ec.want) {
                        const Dof* liveD = nullptr;
                        for (const Dof& d : edofs) if (d.id == w.first) { liveD = &d; break; }
                        if (liveD && (!liveD->has || std::fabs(liveD->value - w.second) > 1e-4f))
                            guardedSet(estore, w.first, w.second);
                    }
                    g_extraDofCache.push_back(std::move(ec));
                }
            }
            if (esh.own > 0.f && esh.size > 100.f) {
                const float ew = std::min(kMaxSize, std::max(esh.own, esh.own * esh.size / 100.f));
                sizeSet(ep.ped, ew - 1.f);
            }
        }
    }
    for (const ExtraDofCache& ec : g_extraDofCache) {
        if (stblCount >= 16 || !ec.store || ec.want.empty()) continue;
        SetterStoreEntry& se = stbl.stores[stblCount++];
        se.store = ec.store;
        se.count = 0;
        for (const auto& w : ec.want) {
            if (se.count < 64) { se.ids[se.count] = w.first; se.vals[se.count] = w.second; ++se.count; }
        }
    }
    publishSetterTable(stbl);

    // Bind player slot (g_slots[0]) + active secondary slots (g_slots[1..kMaxPeds-1])
    const float onPed = sizeNow(ped);
    const float hipShare = sh.stand && onPed > 0 ? std::max(0.f, onPed / own - 1.f) : 0.f;
    const bool needPose = anyFace(sh) || anyBounce(sh) || anyFit(sh) || anyStance(sh) || hipShare >= 0.01f;
    bool anySlotLive = false;

    static double lastBind = -1.0;
    if (needPose && (changed || now >= g_nextBind)) {
        if (changed || now - lastBind >= 0.1) {
            lastBind = now;
            g_nextBind = now + 1.0;
            g_slots[0].ped = ped;
            g_slots[0].who = who;
            g_slots[0].isPlayer = true;
            bool incompleteBind = false;
            if (!bindPedWorld(g_slots[0], ped, who, sh, ef, true, hipShare, now, &incompleteBind) && !g_said) {
                g_said = true;
                util::log("bodyshape: skeleton not ready yet (loading?); retrying");
            } else if (incompleteBind) {
                g_nextBind = now + 0.15;
            }
        }
    } else if (!needPose) {
        clearSlot(g_slots[0]);
    }
    if (g_slots[0].skel.load(std::memory_order_relaxed) != 0) anySlotLive = true;

    // Update motion + pose bind for extra peds (companion/twins)
    for (int sIdx = 1; sIdx < kMaxPeds; ++sIdx) {
        if (sIdx - 1 < int(g_extraPeds.size())) {
            const auto& ep = g_extraPeds[sIdx - 1];
            const Shape& esh = g_s[ep.who];
            const float eown = esh.own > 0 ? esh.own : 1.f;
            const float eon = sizeNow(ep.ped);
            const float ehip = esh.stand && eon > 0 ? std::max(0.f, eon / eown - 1.f) : 0.f;
            const bool eneed = anyFace(esh) || anyBounce(esh) || anyFit(esh) || anyStance(esh) || ehip >= 0.01f;
            if (eneed) {
                PedSlot& ps = g_slots[sIdx];
                if (game::exists(ep.handle)) updateMotion(ps, ep.handle, now);
                Skel es;
                if (openSkel(ep.ped, es)) {
                    const uint64_t eshHash = computeSubHash(es.obj);
                    if (changed || ps.ped != ep.ped || ps.boundSubHash != eshHash || ps.boundSlots != es.n ||
                        ps.skel.load(std::memory_order_acquire) != es.obj) {
                        std::vector<bs_garments::WornGarment> ewg;
                        inspectWornGarments(ep.handle, es.obj, ewg);
                        const bs_garments::ZoneFatLevels ezf = zoneFatOf(esh);
                        const bs_garments::EffectiveFit eef = bs_garments::computeEffectiveFit(
                            ewg, false, false, false, false, false, false, false, false, ezf, g_gdb, esh.autoFit);
                        ps.ped = ep.ped;
                        ps.who = ep.who;
                        ps.isPlayer = false;
                        bindPedWorld(ps, ep.ped, ep.who, esh, eef, false, ehip, now);
                    }
                    if (ps.skel.load(std::memory_order_relaxed) != 0) anySlotLive = true;
                }
            } else {
                clearSlot(g_slots[sIdx]);
            }
        } else {
            if (g_slots[sIdx].skel.load(std::memory_order_relaxed) != 0) clearSlot(g_slots[sIdx]);
        }
    }
    g_anyJobActive.store(anySlotLive && g_jobsOk, std::memory_order_release);
#else
    (void)now;
#endif
}

void off() {
#if defined(_WIN32) && defined(_MSC_VER)
    clearSetterTable();
    g_extraDofCache.clear();
    g_weightLb[0].store(0.f, std::memory_order_relaxed);
    g_weightLb[1].store(0.f, std::memory_order_relaxed);
    g_fatTier[0].store(-1, std::memory_order_relaxed);
    g_fatTier[1].store(-1, std::memory_order_relaxed);
    restoreFatLabels();
    if (g_state > 0 && g_ped && g_pedWho >= 0) {
        if (const uintptr_t store = storeOf(g_ped))
            for (const auto& w : g_written) {
                auto b = g_s[g_pedWho].base.find(w.first);
                if (b != g_s[g_pedWho].base.end()) guardedSet(store, w.first, b->second);
            }
        if (g_sizeWritten && g_s[g_pedWho].own > 0) sizeSet(g_ped, g_s[g_pedWho].own - 1.f);
        util::log("bodyshape: the character's own body put back");
    }
    g_written.clear();
    g_sizeWritten = false;
    for (int i = 0; i < kMaxPeds; ++i) clearSlot(g_slots[i]);
    g_anyJobActive.store(false, std::memory_order_release);
    g_phoneUp.store(false, std::memory_order_relaxed);
    g_ragdoll.store(false, std::memory_order_relaxed);
    g_inVehicle.store(false, std::memory_order_relaxed);
    g_ducking.store(false, std::memory_order_relaxed);
    g_ped = 0;
    g_pedWho = -1;
#endif
    if (g_dirtySave) { g_dirtySave = false; save(); }
}

void shutdown(bool processExit) {
#if defined(_WIN32) && defined(_MSC_VER)
    clearSetterTable();
    g_extraDofCache.clear();
    g_weightLb[0].store(0.f, std::memory_order_relaxed);
    g_weightLb[1].store(0.f, std::memory_order_relaxed);
    g_fatTier[0].store(-1, std::memory_order_relaxed);
    g_fatTier[1].store(-1, std::memory_order_relaxed);
    if (!processExit) restoreFatLabels();
    for (int i = 0; i < kMaxPeds; ++i) {
        g_slots[i].ring.live.store(nullptr, std::memory_order_release);
        g_slots[i].skel.store(0, std::memory_order_release);
    }
    g_anyJobActive.store(false, std::memory_order_release);
    if (g_state > 0) detachAll(!processExit);
#else
    (void)processExit;
#endif
}

// ============================================================================================
//  The menu: Wardrobe > Body Shape
// ============================================================================================
namespace {
void refreshWho(bool fresh = false) {  // fresh: the game is asked now, not the answer kept for 2 s
#if defined(_WIN32) && defined(_MSC_VER)
    if (fresh) g_whoPed = Ped{};
    if (check()) g_who = playedWho();
#else
    (void)fresh;
    g_who = g_simOn ? g_simWho : -1;
#endif
}
std::string status() {
    std::string why;
    if (!supported(&why)) return why;
    refreshWho();
    if (g_who < 0) return "Only on Jason or Lucia";
    return whoName(g_who);
}
bool usable(std::string* why) {
    if (!supported(why)) return false;
    refreshWho();
    if (g_who < 0) { if (why) *why = "Switch to Jason or Lucia first."; return false; }
    return true;
}
bool header(ui::Menu& m) {
    std::string why;
    if (!usable(&why)) { m.info("Body Shape", why); return false; }
    return true;
}
std::set<uint32_t> presentControls() {
    std::set<uint32_t> out;
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_state > 0 && g_ped) {
        if (const uintptr_t s = storeOf(g_ped)) {
            std::vector<Dof> ds;
            dofsOf(s, ds);
            for (const Dof& d : ds) out.insert(d.id);
        }
    }
#endif
    return out;
}
float avgOf(const Shape& s, int kind) {
    float sum = 0; int n = 0;
    for (int i = 0; i < NC; ++i) if (kControls[i].kind == kind) { sum += s.body[i]; ++n; }
    return n ? sum / float(n) : 0.f;
}
void setAll(Shape& s, int kind, float v) {
    for (int i = 0; i < NC; ++i) if (kControls[i].kind == kind) s.body[i] = v;
}
float rnd(float lo, float hi) { return lo + (hi - lo) * float(rand() % 10001) / 10000.f; }
float snap(float v, float step) { return std::round(v / step) * step; }

void randomBody(Shape& s) {
    const float fat = rnd(-45.f, 70.f), mus = rnd(-10.f, 60.f);
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (c.kind == 1) s.body[i] = snap(fat + rnd(-15.f, 15.f), 5.f);
        else if (c.kind == 2) s.body[i] = snap(mus + rnd(-12.f, 12.f), 5.f);
        else s.body[i] = snap(c.less ? rnd(-40.f, 45.f) : rnd(-15.f, 50.f), 5.f);
    }
}
// Body Presets (0.15.0): ready-made body types. Each sets every fat control to `fat`, every muscle control to `muscle`,
// the shape controls to 0, then the listed controls to their own value, and the size. Face, clothes fit and bounce stay.
struct PresetVal { const char* key; float v; };
struct BodyPreset { const char* label; const char* desc; float fat, muscle, size; std::vector<PresetVal> vals; };
const BodyPreset kBodyPresets[] = {
    {"Slim", "Lean and narrow: little fat, a flat belly.", -40.f, -10.f, 100.f,
     {{"belly_fat", -50.f}, {"love_handles", -40.f}, {"hip_width", -20.f}, {"neck_fat", -30.f}, {"breast_size", -20.f}, {"breast_round", -10.f}}},
    {"Athletic", "Fit and toned: low fat, visible muscle, a flat stomach.", -30.f, 35.f, 100.f,
     {{"belly_fat", -45.f}, {"belly_muscle", 40.f}, {"shoulder_muscle", 45.f}, {"chest_muscle", 40.f}, {"thigh_muscle", 40.f}, {"breast_size", -10.f}, {"breast_round", 10.f}}},
    {"Bodybuilder", "Big, defined muscle everywhere, very low fat, a little bigger.", -60.f, 90.f, 103.f,
     {{"chest_muscle", 110.f}, {"shoulder_muscle", 120.f}, {"back_muscle", 110.f}, {"biceps", 100.f}, {"triceps", 100.f},
      {"thigh_muscle", 100.f}, {"calf_muscle", 80.f}, {"neck_muscle", 70.f}, {"belly_fat", -80.f}, {"love_handles", -80.f},
      {"belly_muscle", 70.f}, {"breast_size", -40.f}, {"breast_round", -20.f}}},
    {"Latina Curves", "Full hips, a big round butt, thick thighs and a small waist.", 0.f, 10.f, 100.f,
     {{"hip_width", 35.f}, {"hip_fat", 15.f}, {"butt_size", 20.f}, {"butt_fat", 15.f}, {"butt_muscle", 20.f}, {"thigh_fat", 10.f}, {"belly_fat", -25.f}, {"love_handles", -15.f}, {"breast_size", 35.f}, {"breast_height", -25.f}, {"breast_round", 10.f}, {"cleavage", 10.f}, {"chest_fat", 10.f}}},
    {"Hourglass", "Bust and hips in balance, a narrow waist.", 5.f, 0.f, 100.f,
     {{"hip_width", 30.f}, {"butt_size", 10.f}, {"belly_fat", -35.f}, {"love_handles", -35.f}, {"belly_muscle", 10.f}, {"breast_size", 40.f}, {"breast_height", -25.f}, {"breast_round", 10.f}, {"cleavage", 10.f}}},
    {"Full Bust", "A large, full, round bust with a defined waist; hips in proportion.", 5.f, 0.f, 100.f,
     {{"breast_size", 60.f}, {"breast_height", -45.f}, {"breast_round", 15.f}, {"cleavage", 15.f}, {"chest_fat", 20.f}, {"hip_width", 10.f}, {"belly_fat", -20.f}, {"love_handles", -15.f}}},
    {"Pear", "Narrow shoulders and chest, wide hips and full thighs.", 5.f, 0.f, 100.f,
     {{"hip_width", 40.f}, {"hip_fat", 15.f}, {"butt_size", 15.f}, {"butt_fat", 10.f}, {"thigh_fat", 25.f}, {"calf_fat", 15.f}, {"shoulder_fat", -20.f}, {"chest_fat", -15.f}, {"breast_size", -15.f}, {"upper_arm_fat", -10.f}}},
    {"Fitness Model", "Gym-toned: a lifted round butt, strong legs, flat abs.", -20.f, 25.f, 100.f,
     {{"butt_muscle", 30.f}, {"butt_size", 15.f}, {"thigh_muscle", 40.f}, {"calf_muscle", 25.f}, {"belly_fat", -45.f}, {"belly_muscle", 35.f}, {"hip_width", 15.f}, {"shoulder_muscle", 25.f}, {"breast_size", 5.f}, {"breast_round", 10.f}}},
    {"Runway Model", "Very slim and long-limbed.", -55.f, -20.f, 101.f,
     {{"belly_fat", -65.f}, {"love_handles", -60.f}, {"hip_width", -15.f}, {"neck_fat", -50.f},
      {"thigh_fat", -50.f}, {"breast_size", -30.f}, {"breast_round", -10.f}}},
    {"Dad Bod", "Soft around the middle, some muscle underneath.", 30.f, 15.f, 100.f,
     {{"belly_fat", 65.f}, {"belly_round", 50.f}, {"love_handles", 50.f}, {"chest_fat", 30.f}, {"neck_fat", 25.f}, {"thigh_fat", 10.f}, {"breast_size", 15.f}}},
    {"Heavyset", "Big and heavy all over.", 80.f, 15.f, 102.f,
     {{"belly_fat", 100.f}, {"belly_round", 85.f}, {"love_handles", 90.f}, {"chest_fat", 80.f}, {"neck_fat", 70.f}, {"thigh_fat", 75.f}, {"upper_arm_fat", 70.f}, {"breast_size", 45.f}, {"breast_height", -40.f}}},
    {"Strongman", "Huge and powerful: lots of muscle under some fat, a bigger frame.", 45.f, 85.f, 106.f,
     {{"belly_fat", 65.f}, {"belly_round", 45.f}, {"chest_muscle", 95.f}, {"shoulder_muscle", 100.f}, {"back_muscle", 100.f},
      {"neck_muscle", 100.f}, {"upper_arm_muscle", 95.f}, {"biceps", 90.f}, {"thigh_muscle", 95.f}, {"calf_muscle", 70.f}, {"breast_size", -20.f}}},
};

void applyBodyPreset(Shape& s, const BodyPreset& p) {
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        float v = c.kind == 1 ? p.fat : c.kind == 2 ? p.muscle : 0.f;
        for (const PresetVal& pv : p.vals)
            if (std::strcmp(pv.key, c.key) == 0) v = pv.v;
        s.body[i] = std::min(250.f, std::max(c.less ? -100.f : -50.f, v));
    }
    const float own = s.own > 0 ? s.own : 1.f;
    s.size = std::min(std::floor(kMaxSize / own * 100.f), std::max(100.f, p.size));
}

void randomFace(Shape& s) {
    for (int i = 0; i < NF; ++i) s.face[i] = kFace[i].random ? snap(rnd(-60.f, 60.f), 5.f) : 0.f;
    for (float& v : s.faceFat) v = 0.f;
}

void groupPage(ui::Menu& m, int g) {
    if (!header(m)) return;
    Shape& s = cur();
    const std::set<uint32_t> have = presentControls();
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (c.group != g || (!have.empty() && !have.count(c.more))) continue;
        const bool pair = c.less != 0;
        std::string desc = c.kind == 1 ? "More (right) or less (left) fat here than the character has. Body Fat moves this with the rest."
                         : c.kind == 2 ? "Muscle here: right is more. Body Muscle moves it with the rest."
                         : pair ? "Right is more, left is less than the character's own."
                                : "Right is more than the character's own.";
        m.real(c.label, &s.body[i], pair ? -100.f : -50.f, 250.f, 5.f, "%+.0f%%", desc, [] { g_bodyDirty = true; touch(); }).exp();
    }
    m.action("Reset This Page", "Every slider on this page back to the character's own.", [g] {
        Shape& s = cur();
        for (int i = 0; i < NC; ++i) if (kControls[i].group == g) s.body[i] = 0;
        g_bodyDirty = true; touch(); ui::refresh();
    });
}

void facePage(ui::Menu& m, int sect) {
    if (!header(m)) return;
    Shape& s = cur();
    for (int i = 0; i < NF; ++i) {
        if (kFace[i].section != sect) continue;
        m.real(kFace[i].label, &s.face[i], -100.f, 100.f, 5.f, "%+.0f%%", "Right is more, left is less. 0 is the character's own.",
               [] { g_faceDirty = true; touch(); }).exp();
    }
}

void loadEditGarment(const std::string& name) {
    g_editGarmentName = name;
    g_gdb.lookup(name, g_editTuning);
    g_editFields[0] = g_editTuning.has(bs_garments::OV_SIZE);
    g_editFields[1] = g_editTuning.has(bs_garments::OV_BELLY);
    g_editFields[2] = g_editTuning.has(bs_garments::OV_UNDER);
    g_editFields[3] = g_editTuning.has(bs_garments::OV_CHEST);
    g_editFields[4] = g_editTuning.has(bs_garments::OV_BUTT);
    g_editFields[5] = g_editTuning.has(bs_garments::OV_ARMS);
    g_editFields[6] = g_editTuning.has(bs_garments::OV_HIPS);
    g_editFields[7] = g_editTuning.has(bs_garments::OV_LOVE);
}

void saveEditGarment() {
    if (g_editGarmentName.empty()) return;
    g_gdb.setUserOverride(g_editGarmentName, g_editTuning);
    g_gdb.saveUserFile(userGarmentsPath());
    g_fitDirty = g_bodyDirty = true;
}

std::string prettyName(const std::wstring& fn) {
    std::string s;
    s.reserve(fn.size());
    for (wchar_t c : fn) s.push_back(c < 128 ? char(c) : '?');
    const size_t dot = s.rfind('.');
    if (dot != std::string::npos) s = s.substr(0, dot);
    bool up = true;
    for (char& c : s) {
        if (c == '_' || c == '-') { c = ' '; up = true; }
        else if (up) { if (c >= 'a' && c <= 'z') c = char(c - 32); up = false; }
    }
    return s;
}
void applyPreset(const std::wstring& path, int w) {
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring fn = slash == std::wstring::npos ? path : path.substr(slash + 1);
    const std::string label = prettyName(fn);
    util::Ini ini;
    if (!ini.load(path)) { util::notify("Body Shape: could not read %s", label.c_str()); return; }
    Shape& s = g_s[w];
    const auto base = s.base;
    const float own = s.own;
    s = Shape{};
    s.base = base, s.own = own;
    const std::string p = std::string(whoKey(w)) + ".";
    int applied = 0;
    for (const auto& kv : ini.kv) {
        if (kv.first.compare(0, p.size(), p) != 0) continue;
        const std::string k = kv.first.substr(p.size());
        const float v = strtof(kv.second.c_str(), nullptr);
        if (!std::isfinite(v)) continue;
        if (k.compare(0, 5, "body.") == 0) {
            const std::string ck = k.substr(5);
            for (int i = 0; i < NC; ++i)
                if (ck == kControls[i].key) { s.body[i] = std::min(250.f, std::max(-100.f, v)); ++applied; break; }
        } else if (k.compare(0, 4, "fit.") == 0) {
            const std::string fk = k.substr(4);
            if (fk == "arms_out") { s.armsOut = std::min(30.f, std::max(0.f, v)); ++applied; }
            else if (fk == "arm_gap") { s.armGap = std::min(15.f, std::max(-11.f, v)); ++applied; }
            else if (fk == "arm_gap_no_muscle") { s.armGapNoMuscle = std::min(15.f, std::max(-11.f, v)); ++applied; }
            else if (fk == "arms_avoid_hips") { s.armsAvoidHips = v != 0.f; ++applied; }
            else for (int i = 0; i < NFIT; ++i)
                if (fk == kFit[i].key) { s.fit[i] = std::min(kFitHi, std::max(kFit[i].lo, v)); ++applied; break; }
        } else if (k.compare(0, 8, "physics.") == 0) {
            const std::string pk = k.substr(8);
            if (pk == "world_impulse") { s.worldImpulse = std::min(200.f, std::max(0.f, v)); ++applied; }
            else if (pk == "bra_support") { s.braSupport = std::min(100.f, std::max(0.f, v)); ++applied; }
            else if (pk == "garment_follow") { s.garmentFollow = std::min(150.f, std::max(0.f, v)); ++applied; }
            else if (pk == "cloth_sway") { s.clothSway = std::min(200.f, std::max(0.f, v)); ++applied; }
            else if (pk == "auto") { s.autoPhysics = v != 0.f; ++applied; }
            else for (int i = 0; i < 3; ++i)
                if (pk == kBelly[i].key) { s.belly[i] = std::min(kBelly[i].hi, std::max(0.f, v)); ++applied; break; }
        } else if (k == "bounce.thigh") { s.thighBounce = std::min(200.f, std::max(0.f, v)); ++applied; }
        else if (k == "face.cheeks") { s.faceFat[0] = std::min(200.f, std::max(0.f, v)); ++applied; }
        else if (k == "face.jaw") { s.faceFat[1] = std::min(200.f, std::max(0.f, v)); ++applied; }
        else if (k == "face.chin") { s.faceFat[2] = std::min(200.f, std::max(0.f, v)); ++applied; }
        else if (k == "stats.weight") { s.weightLb = std::min(1000.f, std::max(0.f, v)); ++applied; }
        else if (k == "vol.auto") { s.autoVolume = v != 0.f; ++applied; }
        else if (k == "vol.width") { s.volWidth = std::min(300.f, std::max(100.f, v)); ++applied; }
        else if (k == "vol.depth") { s.volDepth = std::min(300.f, std::max(100.f, v)); ++applied; }
        else if (k == "vol.lower") { s.volLower = std::min(300.f, std::max(100.f, v)); ++applied; }
        else if (k == "vol.arm_angle") { s.armAngle = std::min(40.f, std::max(0.f, v)); ++applied; }
        else if (k == "stance.auto_fit") { s.autoFit = v != 0.f; ++applied; }
    }
    g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = g_stanceDirty = true;
    touch();
    ui::refresh();
    util::notify("Body Shape: %s's %s loaded", whoName(w), label.c_str());
    util::log("bodyshape: preset %s -> %s (%d values)", label.c_str(), whoName(w), applied);
}
}  // namespace

int buildMenu() {
    load();
    const int firstPage = ui::menuCount();
    g_root = ui::create("Body Shape", "body_shape");
    for (int g = 0; g < G_COUNT; ++g) {
        g_groupMenu[g] = ui::create(kGroupName[g]);
        ui::get(g_groupMenu[g]).rebuild = [g](ui::Menu& m) { groupPage(m, g); };
    }
    g_faceMenu = ui::create("Face Shape");
    for (int f = 0; f < S_COUNT; ++f) {
        g_faceSect[f] = ui::create(kFaceSection[f]);
        ui::get(g_faceSect[f]).rebuild = [f](ui::Menu& m) { facePage(m, f); };
    }
    ui::get(g_faceMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        static const char* const desc[S_COUNT] = {"Head width, height and depth, the back of the head.", "Jaw and chin: size, width, forward, height.",
                                                  "Cheek fullness, out, height.", "Eye size, spacing, height and depth; iris and pupil size.",
                                                  "Ear size, out, height; earlobes, ear tips.", "Teeth size, throat, neck sides."};
        for (int f = 0; f < S_COUNT; ++f) m.link(kFaceSection[f], g_faceSect[f], desc[f]);
        static const char* const fatLabel[3] = {"Cheek Fat", "Jaw Fat (Jowls)", "Chin Fat (Double Chin)"};
        for (int i = 0; i < 3; ++i)
            m.real(fatLabel[i], &s.faceFat[i], 0.f, 200.f, 5.f, "%.0f%%",
                   "Face fat, percent: cheeks, jaw (jowls), chin (double chin). 0 is none, up to 200%.",
                   [] { g_faceDirty = true; touch(); }).exp();
        m.action("Random Face", "A random face shape (again for another one).", [] { randomFace(cur()); g_faceDirty = true; touch(); ui::refresh(); }).exp();
        m.action("Reset Face", "Every face slider back to the character's own.", [] {
            for (float& v : cur().face) v = 0;
            for (float& v : cur().faceFat) v = 0;
            g_faceDirty = true; touch(); ui::refresh();
        });
    };

    // Per-garment editor submenu
    g_garmentEditMenu = ui::create("Edit Garment");
    ui::get(g_garmentEditMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        if (g_editGarmentName.empty()) { m.info("Garment", "Select a garment from Clothes Now Worn."); return; }
        m.info("Drawable", g_editGarmentName.c_str());
        struct Fld { const char* label; uint8_t bit; float* ptr; float hi; const char* desc; };
        Fld flds[8] = {
            {"Garment Size",     bs_garments::OV_SIZE,  &g_editTuning.size,  40.f, "Overall garment morph expansion (0..40%)."},
            {"Belly Room",       bs_garments::OV_BELLY, &g_editTuning.belly, 40.f, "Extra front belly expansion on gm_*_cf/lf/rf bones (0..40%)."},
            {"Belly Skin Tuck",  bs_garments::OV_UNDER, &g_editTuning.under, 60.f, "Tuck stomach/waist skin under this garment (0..60%)."},
            {"Chest Skin Tuck",  bs_garments::OV_CHEST, &g_editTuning.chest, 60.f, "Tuck breast skin under this garment (0..60%)."},
            {"Butt Skin Tuck",   bs_garments::OV_BUTT,  &g_editTuning.butt,  60.f, "Tuck butt/hip/thigh skin under this garment (0..60%)."},
            {"Arm Skin Tuck",    bs_garments::OV_ARMS,  &g_editTuning.arms,  60.f, "Tuck upper arm/deltoid skin under sleeves (0..60%)."},
            {"Hip Puff Trim",    bs_garments::OV_HIPS,  &g_editTuning.hips,  60.f, "Reduce hip-puff inflation on gm_l01 pelvis/thigh bones (0..60%)."},
            {"Love Handle Trim", bs_garments::OV_LOVE,  &g_editTuning.love,  60.f, "Attenuate love_handles control while worn (0..60%)."},
        };
        for (int i = 0; i < 8; ++i) {
            const uint8_t bit = flds[i].bit;
            float* ptr = flds[i].ptr;
            m.real(flds[i].label, ptr, 0.f, flds[i].hi, 1.f, "%.0f%%", flds[i].desc, [bit, ptr] {
                g_editTuning.mask |= bit;
                saveEditGarment();
            }).exp();
        }
        m.action("Reset This Garment", "Remove your override for this garment from Kerosene\\garments.ini.", [] {
            g_gdb.resetUserOverride(g_editGarmentName);
            g_gdb.saveUserFile(userGarmentsPath());
            loadEditGarment(g_editGarmentName);
            g_fitDirty = g_bodyDirty = true;
            ui::refresh();
            util::notify("Garment override reset");
        });
    };

    // Clothes Now Worn submenu
    g_wornMenu = ui::create("Clothes Now Worn");
    ui::get(g_wornMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        m.info("Clothes Fit Now", g_uiFitSummary.c_str());
        int shown = 0;
        for (const auto& wg : g_uiWorn) {
            if (wg.name.empty()) continue;
            bs_garments::GarmentTuning tmp;
            const bool hasOv = g_gdb.lookup(wg.name, tmp);
            std::string label = wg.name;
            if (hasOv) label += " *";
            const std::string name = wg.name;
            m.action(label, std::string(wg.cls.label) + (hasOv ? " (has override)" : " (auto fit)") + " — select to edit in Kerosene\\garments.ini.",
                     [name] {
                         loadEditGarment(name);
                         ui::push(g_garmentEditMenu);
                     }).exp();
            ++shown;
        }
        if (!shown) m.info("No Named Drawables", "Put on clothing with gm_* sub-skeletons (or no clothes worn). Naked skin is never tucked.");
        m.action("Reload Garments File", "Reload addons\\heavy-weight\\garments.ini and Kerosene\\garments.ini.", [] {
            loadGarmentsDB();
            g_fitDirty = g_bodyDirty = true;
            ui::refresh();
            util::notify("Garments DB reloaded (%zu base, %zu user)", g_gdb.baseCount(), g_gdb.userCount());
        });
    };

    g_fitMenu = ui::create("Clothes Fit");
    ui::get(g_fitMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        m.info("Clothes Fit Now", "Live covered-zone skin tuck, hip-puff trim, and love-handles trim.", [] { return g_uiFitSummary; });
        m.info("Auto Fit Offsets", "Live effective clothing clearance per zone (automatic + manual cm).", [] { return g_uiAutoCmSummary; });
        m.link("Clothes Now Worn", g_wornMenu, "Inspect live worn drawables and save per-garment anti-clip overrides to Kerosene\\garments.ini.");
        m.toggle("Auto Clothes Fit", &s.autoFit,
                 "Automatically tucks covered skin zones (never naked skin), expands garment morph bones, separates layers, drives closed-loop anti-clip, and enables 26-bone arm collision.",
                 [] { g_fitDirty = g_bodyDirty = g_stanceDirty = g_faceDirty = true; touch(); }).exp();
        for (int i = 0; i < NFIT; ++i)
            m.real(kFit[i].label, &s.fit[i], kFit[i].lo, kFitHi, 0.5f, "%+.1f cm", kFit[i].desc, [] { g_fitDirty = true; touch(); }).exp();
        m.real("Arms Out", &s.armsOut, 0.f, 30.f, 1.f, "%+.0f deg",
               "Minimum outward arm angle (0..30 deg). Higher animations stay higher.",
               [] { g_fitDirty = g_stanceDirty = true; touch(); }).exp();
        m.toggle("Arms Avoid Hips", &s.armsAvoidHips,
                 "Real 26-bone-per-side geometric collision solver pushing arms cleanly off chest, ribs, hips, butt, belly, and thighs.",
                 [] { g_fitDirty = g_stanceDirty = true; touch(); }).exp();
        m.real("Arm Gap With Muscle", &s.armGap, -11.f, 15.f, 1.f, "%+.0f cm",
               "Extra clearance when muscle is Medium or higher (-11: Auto).",
               [] { g_fitDirty = g_stanceDirty = true; touch(); }).exp();
        m.real("Arm Gap Without Muscle", &s.armGapNoMuscle, -11.f, 15.f, 1.f, "%+.0f cm",
               "Extra clearance when muscle is Low (-11: Auto).",
               [] { g_fitDirty = g_stanceDirty = true; touch(); }).exp();
        m.action("Reload Garments File", "Reload addons\\heavy-weight\\garments.ini and Kerosene\\garments.ini.", [] {
            loadGarmentsDB();
            g_fitDirty = g_bodyDirty = true;
            util::notify("Garments DB reloaded (%zu base, %zu user)", g_gdb.baseCount(), g_gdb.userCount());
        });
        m.action("Reset Clothes Fit", "Everything back to automatic anti-clipping and arm collision defaults.", [] {
            Shape& s = cur();
            for (float& v : s.fit) v = 0;
            s.autoFit = true;
            s.armsOut = 0.f; s.armGap = -11.f; s.armGapNoMuscle = -11.f; s.armsAvoidHips = true;
            g_fitDirty = g_bodyDirty = g_stanceDirty = true; touch(); ui::refresh();
        });
    };

    g_bounceMenu = ui::create("Bounce");
    ui::get(g_bounceMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        m.toggle("Auto Body & Cloth Physics", &s.autoPhysics,
                 "Automatically drives unset breast, butt, belly, thigh and cloth physics from body shape (explicit sliders stay honored).",
                 [] { g_bounceDirty = g_fitDirty = true; touch(); }).exp();
        for (int i = 0; i < 4; ++i)
            m.real(kBounce[i].label, &s.bounce[i], 0.f, kBounce[i].hi, i < 2 ? 10.f : 5.f, "%.0f%%", kBounce[i].desc, [] { g_bounceDirty = true; touch(); }).exp();
        for (int i = 0; i < 3; ++i)
            m.real(kBelly[i].label, &s.belly[i], 0.f, kBelly[i].hi, i < 1 ? 10.f : 5.f, "%.0f%%", kBelly[i].desc, [] { g_bounceDirty = true; touch(); }).exp();
        m.real("Thigh Bounce", &s.thighBounce, 0.f, 200.f, 10.f, "%.0f%%",
               "Independent L/R thigh soft-tissue bounce (0: off, up to 200%). Clothing over thighs follows automatically.",
               [] { g_bounceDirty = true; touch(); }).exp();
        m.real("World Motion Impulse", &s.worldImpulse, 0.f, 200.f, 10.f, "%.0f%%",
               "Strength of world-space acceleration and turn sway impulses (jumps, landings, sprint, turns, vehicles).",
               [] { g_bounceDirty = true; touch(); }).exp();
        m.real("Bra Support", &s.braSupport, 0.f, 100.f, 5.f, "%.0f%%",
               "Attenuates breast bounce and gravity sag while wearing a bra or swimsuit (0% when undressed).",
               [] { g_bounceDirty = true; touch(); }).exp();
        m.real("Garment Bounce Follow", &s.garmentFollow, 0.f, 150.f, 5.f, "%.0f%%",
               "Synchronizes gm_* garment bones to soft-tissue springs so clothes move smoothly with the body.",
               [] { g_bounceDirty = g_fitDirty = true; touch(); }).exp();
        m.real("Cloth Hem & Tail Sway", &s.clothSway, 0.f, 200.f, 10.f, "%.0f%%",
               "Secondary inertia and turn-whip sway on loose hems, jacket tails, skirts and dresses (0: off).",
               [] { g_bounceDirty = g_fitDirty = true; touch(); }).exp();
        m.action("Bounce Off", "Back to the game's own motion (disables Auto Body & Cloth Physics).", [] {
            Shape& s = cur();
            s.autoPhysics = false;
            for (int i = 0; i < 4; ++i) s.bounce[i] = kBounce[i].def;
            for (int i = 0; i < 3; ++i) s.belly[i] = kBelly[i].def;
            s.thighBounce = 0.f; s.worldImpulse = 100.f; s.braSupport = 25.f; s.garmentFollow = 100.f; s.clothSway = 0.f;
            g_bounceDirty = g_fitDirty = true; touch(); ui::refresh();
        });
    };

    g_stanceMenu = ui::create("Body Volume");
    ui::get(g_stanceMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        m.info("Body Volume Now", "Live effective bone-volume width, depth, lower-body thickness, and arm angle.", [] { return g_uiVolSummary; });
        m.toggle("Auto Body Volume", &s.autoVolume,
                 "Automatically scales torso width, depth, lower-body thickness, and arm angle from fat, muscle, and curves (manual sliders fine-tune on top).",
                 [] { g_stanceDirty = g_fitDirty = true; touch(); }).exp();
        m.real("Body Width", &s.volWidth, 100.f, 300.f, 5.f, "%.0f%%",
               "Smooth sideways bone-volume width on torso, hips and thighs (head, hands and feet stay normal).",
               [] { g_stanceDirty = true; touch(); }).exp();
        m.real("Body Depth", &s.volDepth, 100.f, 300.f, 5.f, "%.0f%%",
               "Smooth front-to-back bone-volume thickness on belly, chest, butt and thighs.",
               [] { g_stanceDirty = true; touch(); }).exp();
        m.real("Lower Body Thickness", &s.volLower, 100.f, 300.f, 5.f, "%.0f%%",
               "Extra width and depth on hips, butt and thighs while keeping upper torso proportional.",
               [] { g_stanceDirty = true; touch(); }).exp();
        m.real("Arm Outward Angle", &s.armAngle, 0.f, 40.f, 1.f, "+%.0f deg",
               "Extra outward angle at the shoulders so arms clear the belly/sides cleanly.",
               [] { g_stanceDirty = true; touch(); }).exp();
        m.toggle("Auto Clothes Fit", &s.autoFit,
                 "Automatically tucks covered skin, expands garment morphs, separates layers, and drives 26-bone arm collision.",
                 [] { g_fitDirty = g_bodyDirty = g_stanceDirty = g_faceDirty = true; touch(); }).exp();
        m.action("Reset Body Volume", "Reset Body Width, Depth, Lower Body Thickness, Arm Angle and re-enable Auto Body Volume.", [] {
            Shape& s = cur();
            s.volWidth = 100.f; s.volDepth = 100.f; s.volLower = 100.f; s.armAngle = 0.f; s.autoVolume = true;
            g_stanceDirty = g_fitDirty = true; touch(); ui::refresh();
        });
    };

    g_presetMenu = ui::create("Load a Default");
    ui::get(g_presetMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        const int w = g_who == JASON ? JASON : LUCIA;
        const std::string pre = std::string(whoKey(w)) + "_";
        static const wchar_t* const dirs[] = {L"addons\\heavy-weight\\defaults\\", L"addons\\heavy-weight\\presets\\"};
        int found = 0;
        for (const wchar_t* sub : dirs) {
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW((util::dataDir() + sub + L"*.ini").c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                const std::wstring fn(fd.cFileName);
                std::string n;
                n.reserve(fn.size());
                for (wchar_t c : fn) n.push_back(c < 128 ? char(c) : '?');
                if (n.size() < pre.size() || n.compare(0, pre.size(), pre) != 0) continue;
                const std::wstring path = util::dataDir() + sub + fn;
                m.action(prettyName(fn), "Loads that character's preset values into Body Shape.", [path, w] { applyPreset(path, w); }).exp();
                ++found;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        if (!found) m.info("No Presets", "No Heavy Weight preset files found in Kerosene\\addons\\heavy-weight\\defaults or \\presets.");
    };

    g_bodyPresetMenu = ui::create("Body Presets");
    ui::get(g_bodyPresetMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        const int builtFor = g_who;
        for (const BodyPreset& p : kBodyPresets) {
            const BodyPreset* pp = &p;
            Shape candidate{};
            candidate.own = cur().own;
            applyBodyPreset(candidate, p);
            const bool active = candidate.size == cur().size && std::equal(candidate.body, candidate.body + NC, cur().body);
            m.action(p.label, std::string(i18n::tr(p.desc)) + " " + i18n::tr("Sets the body sliders and size; face, clothes fit and bounce stay. Fine-tune it on the pages after."),
                     [pp, builtFor] {
                         refreshWho(true);
                         std::string why;
                         if (!usable(&why)) return (void)util::notify("%s", i18n::tr(why).c_str());
                         if (g_who != builtFor) return ui::refresh();
                         applyBodyPreset(cur(), *pp);
                         g_bodyDirty = true;
                         touch();
                         ui::refresh();
                         util::log("bodyshape: preset %s on %s", pp->label, whoName(g_who));
                         util::notify("Body Shape: %s", i18n::tr(pp->label).c_str());
                     }).exp();
            if (active) m.val([] { return i18n::tr("Active"); });
        }
    };

    ui::get(g_root).rebuild = [](ui::Menu& m) {
        m.info("Character", "Body Shape works on Jason and Lucia (plus companion & twin models). Separate settings persist automatically.",
               [] { return i18n::tr(status()); });
        if (!header(m)) return;
        Shape& s = cur();
        g_macro[0] = avgOf(s, 1);
        g_macro[1] = avgOf(s, 2);
        m.real("Body Fat", &g_macro[0], -100.f, 250.f, 5.f, "%+.0f%%", "More (right) or less (left) fat everywhere at once.",
               [] { setAll(cur(), 1, g_macro[0]); g_bodyDirty = true; touch(); }).exp();
        m.real("Body Muscle", &g_macro[1], -40.f, 250.f, 5.f, "%+.0f%%", "Muscle on every body part at once.",
               [] { setAll(cur(), 2, g_macro[1]); g_bodyDirty = true; touch(); }).exp();
        const float own = s.own > 0 ? s.own : 1.f;
        const float maxPct = std::floor(kMaxSize / own * 100.f);
        m.real("Body Size", &s.size, 100.f, maxPct, 1.f, "%.0f%%", "Whole body scale (floor is character's own 100%).",
               [] { g_bodyDirty = true; touch(); }).exp();
        m.toggle("Stand Straight When Taller", &s.stand, "Raises hips and straightens legs so taller bodies stay grounded.",
               [] { g_bodyDirty = true; touch(); }).exp();
        m.real("Weight", &s.weightLb, 0.f, 1000.f, 10.f, "%.0f lb",
               "Pause-menu displayed weight in pounds (0: automatic from body shape). Hooked directly into the 1.0.2.1 pause screen.",
               [] { touch(); }).exp();
        m.toggle("Auto Body Volume", &s.autoVolume,
                 "Automatically scales body width, depth, lower-body thickness, and arm angle from body shape.",
                 [] { g_stanceDirty = g_fitDirty = true; touch(); }).exp();
        m.toggle("Auto Clothes Fit", &s.autoFit,
                 "Automatically tucks covered skin, expands garments, separates layers, and drives 26-bone arm collision.",
                 [] { g_fitDirty = g_bodyDirty = g_stanceDirty = g_faceDirty = true; touch(); }).exp();
        m.info("Auto Natural Proportions", "Anatomical Case A/B/C realism and auto face-fat fallback.",
               [&] { return s.autoShape ? "Natural Shape Now" : "Off"; });
        m.toggle("Auto Natural Proportions", &s.autoShape,
                 "Gates anatomical Case A/B/C muscle burial / shape coupling and the auto face-fat fallback.",
                 [] { g_bodyDirty = g_fitDirty = true; touch(); }).exp();
        m.info("Auto Posture & Interactions", "Crouch/sit/vehicle compression + object/weapon/NPC interaction safety.",
               [&] { return s.autoPosture ? "Posture State" : "Off"; });
        m.toggle("Auto Posture & Interactions", &s.autoPosture,
                 "Gates posture compression and object/weapon/NPC interaction safety (arm/forearm release, prop sockets, NPC contact damping).",
                 [] { g_stanceDirty = g_fitDirty = true; touch(); }).exp();
        m.info("Auto Gear & Props Fit", "Backpack/duffel/holster/belt/pouch/necklace anti-clip clearance.",
               [&] { return s.autoGearFit ? "Gear & Props Fit" : "Off"; });
        m.toggle("Auto Gear & Props Fit", &s.autoGearFit,
                 "Gates Layer-4 backpack/duffel/holster/belt/pouch/necklace anti-clip clearance and posterior standoff.",
                 [] { g_fitDirty = g_stanceDirty = true; touch(); }).exp();
        m.link("Body Presets", g_bodyPresetMenu, "Ready-made body types: Slim, Athletic, Bodybuilder, Latina Curves, Hourglass, Full Bust, Pear and more.").markNew("0.15.0");
        for (int g = 0; g < G_COUNT; ++g) m.link(kGroupName[g], g_groupMenu[g], kGroupDesc[g]);
        m.link("Face Shape", g_faceMenu, "Head, jaw, chin, cheeks, eyes, ears, teeth, neck, and 0-200% face fat.");
        m.link("Clothes Fit", g_fitMenu, "Covered-zone skin tuck, closed-loop garment anti-clip, layer sep, and automatic 26-bone arm collision.");
        m.link("Body Volume", g_stanceMenu, "Smooth bone-volume width, depth and lower-body thickness without morph folding.");
        m.link("Bounce", g_bounceMenu, "10-channel automatic body & cloth spring physics with world impulses, bra support & cloth sway.");
        m.link("Load a Default", g_presetMenu, "Load ready-made Heavy Weight preset files.");
        m.action("Random Body", "A random body: fat, muscle and shape.", [] {
            randomBody(cur()); g_bodyDirty = true; touch(); ui::refresh();
        }).exp();
        m.action("Reset Body", "Every body slider and size back to the character's own.", [] {
            Shape& s = cur();
            for (float& v : s.body) v = 0;
            s.size = 100.f;
            g_bodyDirty = true; touch(); ui::refresh();
        });
        m.action("Reset Everything", "Body, size, face, clothes fit, physics and bounce all back to defaults.", [] {
            Shape& s = cur();
            const auto base = s.base;
            const float own = s.own;
            s = Shape{};
            s.base = base, s.own = own;
            g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = g_stanceDirty = true;
            touch(); ui::refresh();
            util::notify("Body Shape: %s's own body is back", i18n::tr(whoName(g_who)).c_str());
        });
    };
    for (int id = firstPage; id < ui::menuCount(); ++id) ui::get(id).remember = false;
    return g_root;
}

void resetAll() {
    for (Shape& s : g_s) {
        const auto base = s.base;
        const float own = s.own;
        s = Shape{};
        s.base = base, s.own = own;
    }
    g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = g_stanceDirty = true;
    g_dirtySave = true;
    g_saveAt = util::now();
}

}  // namespace bodyshape
