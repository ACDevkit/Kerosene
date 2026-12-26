// One key press that reaches the menu twice: from Kerosene's window guard, which kept its message from the game (ui.cpp,
// guardProc), and from the host's key handler, where the host reads the keyboard another way. Which copy comes first
// depends on the host, and one that hears its keys from the window's messages never gives the second. The two are told
// to be one press by the key's state, not by how close they come: a frame can take long.
// Script thread only. Times in ms (GetTickCount, GetMessageTime).
#pragma once
#include <cstdint>

namespace keptkeys {
constexpr uint32_t kLate = 250;  // a copy this long after the other's key was let go is another press
constexpr uint32_t kStep = 20;   // the clock's own steps

// Alt, as a key message itself says it (its lParam): F10 alone is a system key message too, so the kind of message
// doesn't tell.
inline bool messageAlt(uint64_t lParam) { return (lParam >> 29) & 1; }
// The modifiers held with a kept press, as they were when its message came (a frame later they may be let go).
// Ctrl 1, Alt 2, Shift 4, as core.h's kModCtrl, kModAlt and kModShift.
inline int pressMods(uint64_t lParam, bool ctrl, bool shift, bool altKey) {
    return (ctrl ? 1 : 0) | (messageAlt(lParam) || altKey ? 2 : 0) | (shift ? 4 : 0);
}

class Pairing {
    struct Key {
        uint32_t gUpAt = 0, hAt = 0, hUpAt = 0;
        uint8_t gPassed = 0;                // the presses of the key the window had got when the guard kept this one
        bool gOpen = false, gDown = false;  // a press the guard gave, with no copy from the host yet; its key is down
        bool hOpen = false, hDown = false;  // the same for the host's
    };
    Key k_[256];

public:
    // The guard kept a press whose message is from pressedAt. false: the host gave this very press already.
    // passed: a count of the key's presses the guard let through to the window, as it was then. held: the guard has
    // no release of this press yet, so a press the host has let go already is an earlier one, unless the host showed
    // it once this key was down (the window's release message may be a frame behind the host).
    bool guardPress(int vk, uint32_t pressedAt, uint32_t now, uint8_t passed = 0, bool held = false) {
        Key& k = k_[vk & 0xFF];
        // The host's press is this one if it came no earlier than the key went down, and is still held or just let go.
        const bool since = int32_t(k.hAt - pressedAt) >= 0;  // the host's press came once this one was down
        const bool same = k.hOpen && int32_t(k.hAt + kStep - pressedAt) >= 0 &&
                          (k.hDown || ((!held || since) && now - k.hUpAt < kLate));
        k.hOpen = false;
        k.gDown = true;
        k.gPassed = passed;
        k.gOpen = !same;
        return !same;
    }
    void guardRelease(int vk, uint32_t now) {
        Key& k = k_[vk & 0xFF];
        k.gDown = false;
        k.gUpAt = now;
    }
    // The host's handler gave a press. false: the guard gave this very press already. passed: that count now.
    // A press the window got since the kept one is the one the host shows here, whichever way it hears
    // its keys (one that reads the keyboard itself and missed the kept tap sees the key as it is now): its own.
    bool hostPress(int vk, uint32_t now, uint8_t passed = 0) {
        Key& k = k_[vk & 0xFF];
        const bool same = k.gOpen && passed == k.gPassed && (k.gDown || now - k.gUpAt < kLate);
        k.gOpen = false;
        k.hDown = true;
        k.hOpen = !same;
        k.hAt = now;
        return !same;
    }
    void hostRelease(int vk, uint32_t now) {
        Key& k = k_[vk & 0xFF];
        k.hDown = false;
        k.hUpAt = now;
    }
    // The host gave a press of the key at `at` or after, still held: a release the guard kept at `at` is an older
    // press's.
    bool hostPressedSince(int vk, uint32_t at) const {
        const Key& k = k_[vk & 0xFF];
        return k.hDown && int32_t(k.hAt - at) >= 0;
    }
};
// How long each key has been down without a break. One down for longer than `most` lost its release: it is no press
// of the menu's any more, until it is let go or pressed anew (a host that missed the release still shows that press).
class HeldLimit {
    double since_[256] = {};
    bool held_[256] = {};
public:
    // Whether the key, down now, still counts. pressed: a new press of it was seen this frame.
    bool within(int slot, bool down, bool pressed, double now, double most) {
        if (!down) return held_[slot & 0xFF] = false;
        if (!held_[slot & 0xFF] || pressed) held_[slot & 0xFF] = true, since_[slot & 0xFF] = now;
        return now - since_[slot & 0xFF] <= most;
    }
};
}  // namespace keptkeys
