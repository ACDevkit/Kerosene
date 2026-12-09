// Kerosene - Focus: Refill Focus and Infinite Focus for the character you play.
//
// GTA VI's Focus meter (the purple bar: slow motion while aiming) is the player's special ability, slot 0. The game's own
// natives read and charge it, so no game code is patched:
//   VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT 0xCB46515410D66217 (ped, 0) -> float  (13 when full at Focus level 1/4)
//   VI_CHARGE_SPECIAL_ABILITY            0x8C63A2329E25363C (ped, 0, amount, TRUE, FALSE)  adds up to about 7 a call
//   IS_SPECIAL_ABILITY_ENABLED           0xA062B76B21937A68 (ped, 0)
// Checked in game on 1.0.2.1 (larp, 2026-12-09): with a charge every 0.5 s the bar stayed full through 45 s of Focus
// (the amount stayed between 13.5 and 18.6 while active). research/focus/NOTES.md. UI fiber (main loop).
#include "kerosene.h"

namespace vfocus {
namespace {
constexpr uint64_t kAmount = 0xCB46515410D66217ull;
constexpr uint64_t kCharge = 0x8C63A2329E25363Cull;
constexpr uint64_t kEnabled = 0xA062B76B21937A68ull;
constexpr int kSlot = 0;  // Focus
constexpr float kChargeBy = 100.0f;  // the game caps each charge (about 7 at level 1/4)
constexpr double kEvery = 0.5;
bool g_infinite = false;
double g_next = 0;
}  // namespace

bool supported() { return game::nativeOk(kAmount) && game::nativeOk(kCharge) && game::nativeOk(kEnabled); }

bool refill() {
    const Ped p = game::me();
    if (!supported() || !game::exists(p) || !vh::invoke<bool>(kEnabled, p, kSlot)) return false;
    for (int i = 0; i < 3; ++i) vh::invoke<void>(kCharge, p, kSlot, kChargeBy, true, false);  // a few charges: from empty to full
    return true;
}

std::string status() {
    const Ped p = game::me();
    if (!supported() || !game::exists(p)) return std::string();
    return util::fmt("%.1f", vh::invoke<float>(kAmount, p, kSlot));
}

bool& infinite() { return g_infinite; }

void tick(double now) {
    if (!g_infinite || now < g_next) return;
    g_next = now + kEvery;
    const Ped p = game::me();
    if (supported() && game::exists(p) && vh::invoke<bool>(kEnabled, p, kSlot))
        vh::invoke<void>(kCharge, p, kSlot, kChargeBy, true, false);
}

}  // namespace vfocus
