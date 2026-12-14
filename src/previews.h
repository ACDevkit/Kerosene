// Optional local thumbnails. Independent of translated labels, row actions and game state.
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace previews {
enum class Kind { Vehicle, Prop, Inventory, Animal };

inline std::string key(Kind kind, std::string stem) {
    if (stem.empty() || stem.size() > 128) return {};
    for (char& c : stem) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_' && c != '-') return {};
    }
    if (kind == Kind::Animal) return "animals\\" + stem;
    if (kind == Kind::Inventory) {
        if (stem.size() != 8 || stem.find_first_not_of("0123456789abcdef") != std::string::npos) return {};
        return "weapons\\" + stem;
    }
    return (kind == Kind::Vehicle ? "vehicles\\" : "props\\") + stem;
}

// Keep one ID per path, including misses. ViceHook owns the decoded images and can
// reload an evicted bitmap from its ID. Re-registering IDs leaks entries on older hooks.
class Cache {
    std::map<std::string, int> loaded;
    std::string pending;
    double due = 0;

public:
    template<class Load>
    int texture(const std::string& stem, double now, Load load) {
        if (stem != pending) {
            pending = stem;
            due = now + .09;
        }
        if (stem.empty()) return -1;
        auto found = loaded.find(stem);
        if (found != loaded.end()) return found->second;
        if (now < due) return -1;
        int id = load(stem + ".webp");
        if (id < 0) id = load(stem + ".png");
        loaded.emplace(stem, id);
        return id;
    }
};

struct Panel { float x, y, w, h; };  // image in pixels, below the caption
inline Panel place(float screenW, float screenH, float x, float top, float width, float caption) {
    constexpr float gap = 12.f, margin = 6.f;
    const float left = x - gap - margin;
    const float right = screenW - margin - x - width - gap;
    const bool before = right < std::min(width, 400.f) && left > right;
    const float room = std::min({400.f, width, before ? left : right, (screenH - caption - 2 * margin) * 16 / 9});
    if (room < 128.f) return {};
    const float w = std::floor(room), h = std::round(w * 9 / 16);
    const float y = std::clamp(top, margin, std::max(margin, screenH - margin - caption - h));
    return {std::round(before ? x - gap - w : x + width + gap), std::round(y) + caption, w, h};
}
}  // namespace previews
