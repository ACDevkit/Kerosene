// The room under the map (testroom.cpp): where its panels, lamps and lights go for a vehicle of a given size.
// Sums only, no game: for testroom.cpp and test/roomtest.cpp. Metres; the middle of the floor's surface is 0, 0, 0.
//
// The panel is one side of an industrial door, measured in game on 2026-12-26: smooth and white, 16.1 m wide and 5.88 m high,
// its face at local +Y, 0.105 m in front of the origin. A frame stands 4 cm out of the face all round it: 6 cm along the bottom
// and over the top edge, 15 cm along both sides. So the frames lie behind the walls or on each other: a usual car stands on one
// clean panel, with a thin strip on the floor 2.9 m to its left and right. The door's motor is at the back, up to 7.6 m out:
// outside the room. Angles in radians.
#pragma once
#include "showroom_math.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace roomplan {
using room::P3;
constexpr float kHalfPi = 1.57079633f;
constexpr float kFace = 0.105f;                   // the face before the origin
constexpr float kStepX = 5.88f, kStepY = 16.25f;  // from one panel to the next: frame on frame
constexpr float kLeastX = 8.f;                    // a wall of one panel
constexpr float kUsual = 5.5f;                   // the usual height: the walls end a little over the ceiling, or the sun comes in
constexpr float kMostAround = 12.f;              // free floor before and behind a big vehicle

struct Piece { bool floor = false; P3 at; float rx = 0.f, rz = 0.f; };
struct Light { P3 at; float range = 0.f, power = 0.f; bool cabin = false; };
enum class Lamps { Panels, Bells, Beams };  // flat panels; a hall's bells; searchlights from a very high ceiling
struct Plan {
    float hx = 0.f, hy = 0.f, high = 0.f;  // half the width and length, and the height
    std::vector<Piece> pieces;             // the floor first
    std::vector<P3> lamps;                 // objects of the game with a light of their own
    Lamps kind = Lamps::Panels;
    std::vector<Light> lights;             // drawn every frame: the cabin's; all of them if the game makes no lamps
};

// SIZE: the vehicle's width, length and height; all 0: nobody but you. It stands along Y.
inline Plan make(P3 size) {
    Plan p;
    const bool car = size.y > 0.f;
    const float x = size.x / 2, y = size.y / 2;
    const float seen = std::max(x, y) * 2.3f + 1.2f;  // how far the workshop's camera stands (showroom.cpp)
    const float needX = x + 4.f, needY = y + std::clamp(seen * 1.05f - y, 4.f, kMostAround);
    int rows = 3;  // odd: the vehicle stands in the middle of one
    while (needX > kLeastX && float(rows) * kStepX / 2 - 0.1f < needX) rows += 2;
    const int cols = y + 3.9f <= 8.f ? 1 : std::max(1, int(std::ceil((needY + 0.125f) * 2.f / kStepY)));
    p.hx = needX > kLeastX ? float(rows) * kStepX / 2 - 0.1f : kLeastX, p.hy = float(cols) * kStepY / 2 - 0.125f;
    p.high = std::max(kUsual, size.z + 2.4f);

    const auto mid = [](int i, int n) { return (float(i) - float(n - 1) / 2) * kStepY; };
    // Floor and ceiling: rows of panels beside each other. Where two frames meet one is on top by a hair.
    for (const bool floor : {true, false})
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                const float under = kFace + 0.002f * float(2 * (r % 2) + c % 2);
                Piece q;  // it runs from its bottom edge towards -X
                q.floor = floor, q.rx = floor ? kHalfPi : -kHalfPi, q.rz = floor ? -kHalfPi : kHalfPi;
                q.at = {(float(r) - float(rows) / 2 + 1.f) * kStepX, mid(c, cols), floor ? -under : p.high + under};
                p.pieces.push_back(q);
            }
    std::stable_partition(p.pieces.begin(), p.pieces.end(), [](const Piece& q) { return q.floor; });
    const int across = std::max(1, int(std::ceil(2.f * (p.hx + 0.075f) / kStepY))), up = std::max(1, int(std::ceil((p.high + 0.15f) / kStepX)));
    for (int r = 0; r < up; ++r) {
        const float z = -0.1f + float(r) * kStepX;
        const auto out = [&](int i) { return kFace + 0.002f * float(2 * r + i % 2); };
        const auto wall = [&](float px, float py, float rz) {
            Piece w;
            w.rz = rz, w.at = {px, py, z};
            p.pieces.push_back(w);
        };
        for (int i = 0; i < across; ++i) wall(mid(i, across), p.hy + out(i), 2 * kHalfPi), wall(mid(i, across), -p.hy - out(i), 0.f);
        for (int i = 0; i < cols; ++i) wall(p.hx + out(i), mid(i, cols), kHalfPi), wall(-p.hx - out(i), mid(i, cols), -kHalfPi);
    }

    // Lamps. Flat panels 4 m apart up to a truck's room: one lights the floor under it evenly from 4.7 m, and hardly at all
    // from more than 6. In a bigger one a hall's bells: a cone that is even at 0.7 of its height apart, from 8 m at most; sixty
    // of them all shine, of a hundred panels only some did. Over that searchlights, straight down (all tried in game).
    constexpr float kApart = 4.f, kHang = 4.7f, kTallest = 6.6f, kTallestBells = 8.6f;
    constexpr int kMostPanels = 40, kMostHall = 72;
    int nx = std::max(1, int(2.f * p.hx / kApart + 0.05f)), ny = std::max(1, int(2.f * p.hy / kApart + 0.05f));
    p.kind = p.high > kTallestBells ? Lamps::Beams : p.high > kTallest || nx * ny > kMostPanels ? Lamps::Bells : Lamps::Panels;
    const float under = p.kind == Lamps::Panels ? 0.8f : p.kind == Lamps::Bells ? 0.65f : 0.9f;
    if (p.kind != Lamps::Panels) {
        float apart = 0.7f * (p.high - under);
        do {
            nx = std::max(1, int(2.f * p.hx / apart + 0.5f)), ny = std::max(1, int(2.f * p.hy / apart + 0.5f));
            apart *= 1.04f;
        } while (nx * ny > kMostHall);
    }
    const float spread = p.kind == Lamps::Panels ? 0.925f : 0.95f;
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j) {
            const float ax = p.hx * spread * (2.f * (float(i) + 0.5f) / float(nx) - 1.f), ay = p.hy * spread * (2.f * (float(j) + 0.5f) / float(ny) - 1.f);
            const bool low = p.kind == Lamps::Panels && (std::fabs(ax) >= x + 1.2f || std::fabs(ay) >= y + 1.2f);
            p.lamps.push_back({ax, ay, low ? std::min(kHang, p.high - under) : p.high - under});
        }

    // Even light from all of the ceiling, 16 at most; lower ones round the vehicle, so its sides aren't dark; and in the cabin.
    const float step = std::max(5.4f, std::sqrt(4.f * p.hx * p.hy / 14.f));
    const int lx = std::clamp(int(std::lround(2.f * p.hx / step)), 1, 4), ly = std::clamp(int(std::lround(2.f * p.hy / step)), 1, 16 / lx);
    const float gap = std::max(p.hx / float(lx), p.hy / float(ly));
    for (int i = 0; i < lx; ++i)
        for (int j = 0; j < ly; ++j)
            p.lights.push_back({{p.hx * (2.f * (float(i) + 0.5f) / float(lx) - 1.f), p.hy * (2.f * (float(j) + 0.5f) / float(ly) - 1.f), p.high - 1.4f},
                                std::min(38.f, gap * 1.6f + p.high + 2.f), 15000.f * std::max(1.f, gap / 2.8f), false});
    const float z = std::clamp(size.z * 0.6f + 0.5f, 1.2f, p.high - 0.5f), range = 8.f + size.z;
    const float sx = std::min(p.hx - 0.6f, x + 2.8f), sy = std::min(p.hy - 0.6f, y + 2.8f);
    const int along = car ? std::clamp(int(std::ceil(size.y / 9.f)), 1, 3) : 1;
    for (int i = 0; i < along; ++i) {
        const float at = along == 1 ? 0.f : y * (2.f * (float(i) + 0.5f) / float(along) - 1.f);
        for (float s : {-1.f, 1.f}) p.lights.push_back({{s * sx, at, z}, range, 6000.f, false});
    }
    for (float s : {-1.f, 1.f}) p.lights.push_back({{0.f, s * sy, z}, range, 6000.f, false});
    if (car && size.x > 1.2f) {  // a motorcycle has no cabin
        const int cabins = std::clamp(int(size.y / 4.5f), 1, 4);  // two lights each: over the dashboard and over the seats
        for (int i = 0; i < cabins; ++i)
            for (float s : {-1.f, 1.f}) {
                const float at = (cabins == 1 ? 0.f : y * (2.f * (float(i) + 0.5f) / float(cabins) - 1.f) * 0.9f) + s * std::min(0.45f, y * 0.2f);
                p.lights.push_back({{0.f, at, size.z * 0.75f}, 2.6f + size.x * 0.5f, 3000.f, true});
            }
    }
    return p;
}

// A vehicle of the one size may use the other's room.
inline bool same(const Plan& a, const Plan& b) {
    return std::fabs(a.hx - b.hx) < 1.f && std::fabs(a.hy - b.hy) < 1.f && std::fabs(a.high - b.high) < 0.3f;
}
// The floor of a second room, HIGH, clear of the one at FLOOR that is WAS high: under it, or, that deep already, right under
// TOP again. Whoever is 165 m under the map is put back up by the game (seen in game; 150 is still fine).
constexpr float kLowest = -145.f;
inline float nextFloor(float floor, float was, float high, float top) {
    constexpr float kGap = 17.f;  // the motors stand out of both, 7.6 m each
    const float under = floor - kGap - high;
    return under >= kLowest || top - high < floor + was + 1.f ? under : top - high;
}

// How much of the way FROM (inside) to TO stays inside the walls: 0 to 1.
inline float inside(const Plan& p, P3 from, P3 to) {
    constexpr float kGap = 0.35f;
    float t = 1.f;
    const auto axis = [&](float a, float b, float lo, float hi) {
        if (b > hi && b > a) t = std::min(t, (hi - a) / (b - a));
        if (b < lo && b < a) t = std::min(t, (lo - a) / (b - a));
    };
    axis(from.x, to.x, -p.hx + kGap, p.hx - kGap);
    axis(from.y, to.y, -p.hy + kGap, p.hy - kGap);
    axis(from.z, to.z, 0.2f, p.high - kGap);
    return std::isfinite(t) ? std::clamp(t, 0.f, 1.f) : 1.f;
}

// Two vehicles from above: whether their boxes lie over each other. HALF: half the width and length; YAW as the game's.
struct Ground { P3 middle, half; float yaw = 0.f; };
inline bool overlap(const Ground& a, const Ground& b) {
    constexpr float kTouch = 0.1f;  // parked bumper to bumper isn't in the way
    const float dx = b.middle.x - a.middle.x, dy = b.middle.y - a.middle.y;
    for (float yaw : {a.yaw, a.yaw + kHalfPi, b.yaw, b.yaw + kHalfPi}) {
        const float ux = std::cos(yaw), uy = std::sin(yaw);
        const auto reach = [&](const Ground& g) { return std::fabs(std::cos(g.yaw) * ux + std::sin(g.yaw) * uy) * g.half.x + std::fabs(-std::sin(g.yaw) * ux + std::cos(g.yaw) * uy) * g.half.y; };
        if (std::fabs(dx * ux + dy * uy) > reach(a) + reach(b) - kTouch) return false;
    }
    return true;
}

// You, seen from the middle of the floor while the room is there.
enum class Where { In, Fell, Away };
inline Where where(const Plan& p, P3 at) {
    if (std::max(std::fabs(at.x) - p.hx, std::fabs(at.y) - p.hy) > 25.f || at.z > p.high + 15.f) return Where::Away;  // another save, a teleport, a hospital
    if (at.z < -4.f || std::fabs(at.x) > p.hx + 1.f || std::fabs(at.y) > p.hy + 1.f || at.z > p.high + 1.f) return Where::Fell;
    return Where::In;
}
// A note of a way back was left on disk (a crash, a reload, a save made in the room). True: you're down there, go back.
// A vehicle's place on the floor, turned by HEADING: clear of the walls.
inline bool standsIn(const Plan& p, P3 at, float heading, float halfLen, float halfWid) {
    const float s = std::fabs(std::sin(heading)), c = std::fabs(std::cos(heading)), gap = 0.2f;
    return std::fabs(at.x) + halfLen * s + halfWid * c + gap <= p.hx && std::fabs(at.y) + halfLen * c + halfWid * s + gap <= p.hy;
}
// False: you're somewhere else, or it's another save: the note is of no use.
inline bool stillBelow(P3 me, P3 floor) {
    return std::hypot(me.x - floor.x, me.y - floor.y) < 150.f && me.z < floor.z + 40.f;
}
}  // namespace roomplan
