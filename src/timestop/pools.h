// Stop Time Except You: every ped and vehicle the game has, straight from its two pools. ViceHook's worldGetAll lists only what has
// a script handle (in one game: 397 of 569 vehicles), and what has none drove on. tests/pose_hold_test.cpp has made-up pools.
//
// A pool's header (seen in ViceHook's src/spawn.cpp, MIT, Ethan Aldrich, and VISE, MIT): the storage, a slot's size, how many slots there are and
// how many are used, and a u32 for each slot at [+0x28]: used when all bits of [+0x30] are set. The other bits change
// when the slot goes to another entity. An entity's place is at +0x70: three floats, then x and y in cells of 32 m.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pools {
struct Header {
    uint64_t storage;
    uint32_t stride, capacity, used, reserved;
    uint64_t pages, freeHead, slots;
    uint32_t mask, pad;
};
static_assert(sizeof(Header) == 0x38);

struct Handle {
    uint64_t a = 0, b = 0;
};
inline bool good(const Handle& h) {
    for (const uint64_t c : {h.a, h.b})
        if (c == 0 || uint32_t(c) == 0xFFFFFFFFu || uint32_t(c >> 32) == 0xFFFFFFFFu) return false;
    return true;
}

// The game's own handle function: void(entity, out, mode). Mode 0 looks a handle up, 2 makes one too, as the game's script calls do.
using HandleOf = void (*)(uint64_t entity, uint64_t* out, int mode);

inline bool sane(const Header& h) {
    constexpr uint64_t kEnd = 1ull << 47;
    return h.storage >= 0x10000 && h.storage < kEnd && h.slots >= 0x10000 && h.slots < kEnd && h.stride >= 0x80 && h.stride <= 0x8000 &&
           h.capacity && h.capacity <= 8192 && h.mask && h.used <= h.capacity;
}
// Making a handle takes a slot of another pool, and the game stops dead when that one is full: a good part of it stays free.
inline int spare(const Header& h) {
    if (!h.capacity || h.used > h.capacity) return 0;
    const int keep = int(h.capacity / 8 > 256 ? h.capacity / 8 : 256), left = int(h.capacity - h.used);
    return left > keep ? left - keep : 0;
}

struct Place {
    float x = 0, y = 0, z = 0;
};
inline Place placeOf(uint64_t entity) {
    float f[3];
    int16_t cell[2];
    std::memcpy(f, reinterpret_cast<const void*>(entity + 0x70), sizeof(f));
    std::memcpy(cell, reinterpret_cast<const void*>(entity + 0x7C), sizeof(cell));
    return {f[0] + 32.f * float(cell[0]), f[1] + 32.f * float(cell[1]), f[2]};
}
inline float apart(const Place& a, const Place& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

struct One {
    Handle handle;
    Place at;
};
// One pool, looked at every frame. A slot's handle is asked for once and kept while the slot has the same entity.
class Watch {
public:
    int kind = -1;  // the type byte its entities have at +0x30; -1: not checked (vehicles have several)
    // All it has now, into OUT. BUDGET: how many handles may still be made; it goes down by those that are, and only who is within
    // REACH metres of YOU (0: anywhere) gets one. Faults are the caller's.
    void look(const Header& h, HandleOf handleOf, int* budget, const Place& you, float reach, std::vector<One>* out) {
        if (slots_.size() != h.capacity || storage_ != h.storage) slots_.assign(h.capacity, {}), storage_ = h.storage;
        without = 0;
        const auto* flags = reinterpret_cast<const uint32_t*>(h.slots);
        for (uint32_t i = 0; i < h.capacity; ++i) {
            Slot& s = slots_[i];
            const uint32_t f = flags[i];
            if ((f & h.mask) != h.mask) { s = {}; continue; }
            const uint64_t entity = h.storage + uint64_t(i) * h.stride;
            if (!s.seen || s.flags != f) {  // new here: it may still be in the making, so it's left for one frame
                s = {f, true, {}};
                ++without;
                continue;
            }
            if (!good(s.handle)) {
                uint8_t type = 0;
                std::memcpy(&type, reinterpret_cast<const void*>(entity + 0x30), 1);
                if (kind >= 0 && type != kind) continue;
                alignas(16) uint64_t is[2] = {};
                handleOf(entity, is, 0);
                if (!good({is[0], is[1]}) && reach > 0 && apart(placeOf(entity), you) > reach) continue;
                if (!good({is[0], is[1]}) && *budget > 0) {
                    --*budget, ++made;
                    is[0] = is[1] = 0;
                    handleOf(entity, is, 2);
                }
                s.handle = {is[0], is[1]};
                if (!good(s.handle)) { ++without; continue; }
            }
            out->push_back({s.handle, placeOf(entity)});
        }
    }
    int made = 0, without = 0;  // handles made so far; entities left out in the last look

private:
    struct Slot {
        uint32_t flags = 0;
        bool seen = false;
        Handle handle;
    };
    std::vector<Slot> slots_;
    uint64_t storage_ = 0;
};
}  // namespace pools
