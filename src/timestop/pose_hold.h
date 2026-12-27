// Stop Time Except You: a ped's skeleton held in the pose it has. No game and no Windows here: tests/pose_hold_test.cpp.
//
// Once a frame the game builds each skeleton's pose from its animation (build 1.0.2.1 game+0x4DA5740: skeleton, animation
// output, the bones' places in it). It returns nothing and writes only the skeleton's own rows, so a held skeleton gets the rows
// it had back instead. Read in the function itself: the skeleton's rows start at [+0], how many there are is at [+0x1D8],
// its parts are counted at [+0x14] with a pointer each from +0x18, and a part's bone count is the u16 at +0x6C. The rows are
// 48 bytes each: every bone's local pose, the root's, every bone's pose in the ped, then a u16 for each bone that says
// which row it has (-1: none, for a bone left out far away).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace posehold {
constexpr int kRow = 0x30, kMostRows = 2048, kMostBones = 4096, kMostParts = 48, kMost = 640;

struct Layout {
    uint8_t* data = nullptr;
    int rows = 0, bones = 0;
    uint8_t* locals() const { return data; }
    uint8_t* poses() const { return data + size_t(rows + 1) * kRow; }
    const uint8_t* places() const { return poses() + poseBytes(); }
    size_t poseBytes() const { return size_t(rows) * kRow; }
    size_t placeBytes() const { return size_t(bones) * 2; }
};

// False for a skeleton without bones, or numbers no skeleton has.
inline bool read(const void* skeleton, Layout* out) {
    const auto* s = static_cast<const uint8_t*>(skeleton);
    if (!s) return false;
    int parts = 0;
    std::memcpy(&out->data, s, sizeof(out->data));
    std::memcpy(&out->rows, s + 0x1D8, sizeof(out->rows));
    std::memcpy(&parts, s + 0x14, sizeof(parts));
    if (!out->data || out->rows <= 0 || out->rows > kMostRows || parts <= 0 || parts > kMostParts) return false;
    out->bones = 0;
    for (int i = 0; i < parts; ++i) {
        const uint8_t* part = nullptr;
        std::memcpy(&part, s + 0x18 + size_t(i) * 8, sizeof(part));
        if (!part) return false;
        uint16_t count = 0;
        std::memcpy(&count, part + 0x6C, sizeof(count));
        out->bones += count;
    }
    return out->bones > 0 && out->bones <= kMostBones;
}

// One skeleton's pose, taken once and put back each frame.
struct Still {
    const void* skeleton = nullptr;
    bool taken = false;
    int rows = 0, bones = 0;
    std::vector<uint8_t> locals, poses, places;

    void take(const Layout& at) {
        rows = at.rows, bones = at.bones;
        locals.assign(at.locals(), at.locals() + at.poseBytes());
        poses.assign(at.poses(), at.poses() + at.poseBytes());
        places.assign(at.places(), at.places() + at.placeBytes());
        taken = true;
    }
    // False when the skeleton has other rows now (it went to another detail level, or it's another ped's): nothing is written.
    bool put(const Layout& at) const {
        if (!taken || at.rows != rows || at.bones != bones || std::memcmp(at.places(), places.data(), places.size())) return false;
        std::memcpy(at.locals(), locals.data(), locals.size());
        std::memcpy(at.poses(), poses.data(), poses.size());
        return true;
    }
};

class Stills {
public:
    Still* find(const void* skeleton) {
        for (int i = 0; i < count_; ++i)
            if (keys_[i] == skeleton) return all_[i].get();
        return nullptr;
    }
    bool add(const void* skeleton) {
        if (!skeleton) return false;
        if (find(skeleton)) return true;
        if (count_ == kMost) return false;
        all_[count_] = std::make_unique<Still>();
        all_[count_]->skeleton = keys_[count_] = skeleton;
        ++count_;
        return true;
    }
    void remove(const void* skeleton) {
        for (int i = 0; i < count_; ++i)
            if (keys_[i] == skeleton) {
                --count_;
                keys_[i] = keys_[count_];
                all_[i] = std::move(all_[count_]);
                keys_[count_] = nullptr;
                all_[count_].reset();
                return;
            }
    }
    void clear() {
        while (count_) remove(keys_[0]);
    }
    int count() const { return count_; }

private:
    const void* keys_[kMost] = {};
    std::unique_ptr<Still> all_[kMost];
    int count_ = 0;
};
}  // namespace posehold
