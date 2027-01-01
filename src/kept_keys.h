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

class Pairing {
    // A press one side gave, with no copy from the other yet. Several can wait: quick taps, or a copy that comes late.
    struct Press {
        uint32_t at = 0, upAt = 0;
        uint8_t passed = 0;  // the guard's: the presses of the key the window had got when it kept this one
        bool down = false;
    };
    struct Open {
        static constexpr int kMax = 8;
        Press p[kMax];
        int n = 0;
        void drop(int count) {  // the oldest ones
            n -= count;
            for (int i = 0; i < n; ++i) p[i] = p[i + count];
        }
        void add(const Press& x) {
            if (n == kMax) drop(1);
            p[n++] = x;
        }
        void release(uint32_t now) {
            for (int i = 0; i < n; ++i)
                if (p[i].down) p[i].down = false, p[i].upAt = now;
        }
        void expire(uint32_t now) {
            int gone = 0;
            while (gone < n && !p[gone].down && now - p[gone].upAt >= kLate) ++gone;
            drop(gone);
        }
    };
    struct Key {
        Open guard, host;
        uint32_t hAt = 0;    // the host's last press
        bool hDown = false;  // and whether it's still held
        bool gDown = false;  // the guard's last press is still held
    };
    Key k_[256];

public:
    // The guard kept a press whose message is from pressedAt. false: the host gave this very press already.
    // passed: a count of the key's presses the guard let through to the window, as it was then. held: the guard has
    // no release of this press yet, so a press the host has let go already is an earlier one, unless the host showed
    // it once this key was down (the window's release message may be a frame behind the host).
    bool guardPress(int vk, uint32_t pressedAt, uint32_t now, uint8_t passed = 0, bool held = false) {
        Key& k = k_[vk & 0xFF];
        k.gDown = true;
        k.host.expire(now);
        for (int i = 0; i < k.host.n; ++i) {
            const Press& h = k.host.p[i];
            // The host's press is this one if it came no earlier than the key went down (but for the clock's step), and is
            // still held or was let go after that: one over before this key went down is an earlier press.
            const bool since = int32_t(h.at - pressedAt) >= 0;
            if (int32_t(h.at + kStep - pressedAt) < 0 || !(h.down || (int32_t(h.upAt - pressedAt) >= 0 && (!held || since)))) continue;
            k.host.drop(i + 1);  // the ones before it have no copy to come
            return false;
        }
        k.guard.expire(now);
        k.guard.add({pressedAt, 0, passed, true});
        return true;
    }
    void guardRelease(int vk, uint32_t now) {
        Key& k = k_[vk & 0xFF];
        k.gDown = false;
        k.guard.release(now);
    }
    // The host's handler gave a press. false: the guard gave this very press already. passed: that count now.
    // A press the window got since the kept one is the one the host shows here, whichever way it hears
    // its keys (one that reads the keyboard itself and missed the kept tap sees the key as it is now): its own.
    bool hostPress(int vk, uint32_t now, uint8_t passed = 0) {
        Key& k = k_[vk & 0xFF];
        k.hAt = now;
        k.hDown = true;
        k.guard.expire(now);
        int older = 0;
        while (older < k.guard.n && k.guard.p[older].passed != passed) ++older;
        k.guard.drop(older);
        if (k.guard.n) {
            k.guard.drop(1);
            return false;
        }
        k.gDown = false;  // the key is the host's now
        k.host.expire(now);
        k.host.add({now, 0, passed, true});
        return true;
    }
    // The host's handler gave a release. false: the guard has the key down, so its own release says when that ends: this one
    // can be of an earlier press.
    bool hostRelease(int vk, uint32_t now) {
        Key& k = k_[vk & 0xFF];
        k.hDown = false;
        k.host.release(now);
        return !k.gDown;
    }
    // The host gave a press of the key at `at` or after, still held: a release the guard kept at `at` is an older
    // press's.
    bool hostPressedSince(int vk, uint32_t at) const {
        const Key& k = k_[vk & 0xFF];
        return k.hDown && int32_t(k.hAt - at) >= 0;
    }
};
}  // namespace keptkeys
