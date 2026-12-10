// Larp's shared pad page (LARP_TRAINER=1): larp maps it at kPageAddress and writes every host pad's buttons there,
// PlayStation pads read over HID included (ViceHook's getPadState doesn't see those). While menuOpen is 1 and the
// heartbeat keeps changing, larp keeps the d-pad, A, B, LB and RB from the game.
#pragma once
#include <cstdint>

namespace larppad {

constexpr uintptr_t kPageAddress = 0x5A524F580000ull;
constexpr uint32_t kMagic = 0x5A524F58u;

struct Page {
    uint32_t magic, version, buttons, menuOpen, heartbeat;
};

// larp's button bits (GameInput's) as XINPUT_GAMEPAD_* bits; larp's PS and mute bits have none.
uint16_t toXInput(uint32_t buttons);
// The page is larp's (magic and a version).
bool valid(const Page& p);
// Says whether Kerosene's menu has the pad, once per frame.
void hold(Page& p, bool open);

}  // namespace larppad
