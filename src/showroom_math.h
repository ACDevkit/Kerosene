// 3D Workshops (showroom.cpp): the camera's sums, which need no game. Angles in radians. For showroom.cpp and
// test/roomtest.cpp.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace room {
constexpr float kPi = 3.14159265f;

struct P3 { float x = 0.f, y = 0.f, z = 0.f; };
inline P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline P3 operator*(P3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float length(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

// The game's cameras: yaw 0 looks along +Y and grows to the left, pitch up is positive.
inline P3 forward(float yaw, float pitch) {
    return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
}
inline P3 right(float yaw) { return {std::cos(yaw), std::sin(yaw), 0.f}; }
inline float wrap(float a) {
    if (!std::isfinite(a)) return 0.f;
    a = std::fmod(a, 2.f * kPi);
    return a > kPi ? a - 2.f * kPi : a < -kPi ? a + 2.f * kPi : a;
}
// The share of the way left to go covered in DT, the same at any frame rate.
inline float ease(float dt, float tau) { return tau <= 0.f ? 1.f : 1.f - std::exp(-std::max(0.f, dt) / tau); }

// Where a thing is seen from. from: where the camera stands round it, 0 in front, a quarter turn is its left side, half a turn
// behind. fx, fy, fz: the point looked at, in halves of its size from its middle. zoom: how near, 1 shows all of it.
struct View { float from = 0.65f, pitch = -0.2f, zoom = 1.f, fx = 0.f, fy = 0.f, fz = 0.f; };

inline std::string low(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline bool has(const std::string& s, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (s.find(w) != std::string::npos) return true;
    return false;
}

// NAME: a slot as the Mod Shop calls it (English). WHEEL: it's in Wheels & Tires.
inline View carView(const std::string& name, bool wheel) {
    const std::string n = low(name);
    if (has(n, {"suspension", "ride height"})) return {kPi / 2, -0.04f, 0.95f, 0.f, 0.f, -0.2f};
    if (wheel || has(n, {"rim light"})) {
        if (has(n, {"rear"})) return {kPi / 2 + 0.35f, -0.08f, 0.5f, -0.8f, -0.6f, -0.5f};
        return {kPi / 2 - 0.35f, -0.08f, 0.5f, -0.8f, 0.6f, -0.5f};
    }
    if (has(n, {"interior", "seat", "steering wheel", "speaker", "radio", "in the doors", "inner door", "things inside", "dashboard", "console",
                "carpet", "pedal", "shifter", "roll cage", "stitching", "roof lining", "upholstery", "cabin"})) return {kPi / 2 - 0.25f, -0.22f, 0.45f, 0.f, 0.f, 0.3f};
    if (has(n, {"front plate", "skid plate"})) return {0.45f, -0.15f, 0.65f, 0.f, 0.7f, -0.2f};
    if (has(n, {"roof cargo", "roof & bed"})) return {0.7f, -0.55f, 0.8f, 0.f, 0.f, 0.8f};
    if (has(n, {"rear", "trunk", "spoiler", "exhaust", "tail light", "truck bed", "bed light", "tow", "plate", "cargo", "truck back", "truck nuts",
                "diffuser", "drag chute", "wheelie", "sissy bar", "learner"}))
        return {kPi - 0.5f, -0.2f, 0.65f, 0.f, -0.7f, 0.f};
    if (has(n, {"front bumper", "hood", "bull bar", "headlight", "snorkel", "engine", "intake", "air filter", "camshaft", "cylinder",
                "manifold", "induction", "windscreen", "windshield", "sun strip", "badge", "front splitter", "canard", "grille", "wiper",
                "handlebar", "fork", "front mudguard", "front fairing", "front guard", "indicator", "sump guard"}))
        return {0.45f, -0.25f, 0.65f, 0.f, 0.7f, 0.f};
    if (has(n, {"roof", "light bar", "siren", "aerial", "soft top"})) return {0.7f, -0.55f, 0.8f, 0.f, 0.f, 0.8f};
    if (has(n, {"side", "door", "fender", "window", "curb", "mirror", "skirt", "fuel cap", "wheel arch", "body trim", "frame color"})) return {kPi / 2, -0.12f, 0.85f, 0.f, 0.f, 0.f};
    return {};
}

// A gun: fy is along it, 1 the muzzle, -1 the other end.
inline View gunView(const std::string& name) {
    const std::string n = low(name);
    if (has(n, {"muzzle", "barrel", "suppressor", "compensator"})) return {0.35f, -0.08f, 0.6f, 0.f, 0.7f, 0.f};
    if (has(n, {"foregrip", "handguard", "forend", "laser", "light"})) return {0.2f, -0.08f, 0.6f, 0.f, 0.35f, 0.f};
    if (has(n, {"optic", "sight", "scope"})) return {0.f, -0.4f, 0.6f, 0.f, 0.f, 0.f};
    if (has(n, {"stock"})) return {-0.3f, -0.12f, 0.65f, 0.f, -0.6f, 0.f};
    if (has(n, {"magazine", "grip", "trigger"})) return {0.f, -0.05f, 0.65f, 0.f, 0.f, 0.f};
    View all;
    all.from = 0.f, all.pitch = -0.12f;
    return all;
}

// How far the camera goes to its right for the thing to show at SCREENX (0 left, 1 right) instead of the middle: the menu
// covers one side. FOV is the vertical one, ASPECT the screen's width / height.
inline float sideShift(float screenX, float fov, float aspect, float dist) {
    return -(screenX - 0.5f) * 2.f * std::tan(fov / 2.f) * aspect * dist;
}
// The middle of what the menu leaves free.
inline float freeMiddle(float menuX, float menuWidth) {
    const float l = std::clamp(menuX, 0.f, 1.f), r = std::clamp(menuX + menuWidth, 0.f, 1.f);
    return 1.f - r >= l ? (r + 1.f) / 2.f : l / 2.f;
}
inline P3 place(P3 target, float yaw, float pitch, float dist, float shift) {
    return target - forward(yaw, pitch) * dist + right(yaw) * shift;
}

// Which way to look at a thing whose length runs along AXIS from its side, the side away from BODY (the one holding it).
inline float sideYaw(P3 axis, P3 middle, P3 body, float fallback) {
    const float l = std::sqrt(axis.x * axis.x + axis.y * axis.y);
    if (l < 0.2f * length(axis) || l < 1e-4f) return fallback;  // it points up or down
    float px = -axis.y / l, py = axis.x / l;
    if (px * (middle.x - body.x) + py * (middle.y - body.y) < 0.f) px = -px, py = -py;
    return std::atan2(px, -py);  // the way from there back to it
}

// Looking that way at it, the camera is on the left of AXIS: a turn towards its front is the other way there.
inline bool onLeft(P3 axis, float yaw) {
    const P3 c = P3{} - forward(yaw, 0.f);
    return axis.x * c.y - axis.y * c.x > 0.f;
}

// The camera's round trip: what you turned (goal) and where it is now.
struct Orbit {
    float yaw = 0.f, pitch = 0.f, dist = 3.f;     // now
    float gYaw = 0.f, gPitch = 0.f, gDist = 3.f;  // going to
    P3 at, gAt;                                   // the point looked at, as View's fx, fy, fz
    void aim(const View& v, float yawOfFront, float whole, bool jump) {
        gYaw = wrap(yawOfFront + v.from + kPi), gPitch = v.pitch, gDist = whole * v.zoom, gAt = {v.fx, v.fy, v.fz};
        if (jump) yaw = gYaw, pitch = gPitch, dist = gDist, at = gAt;
    }
    void turn(float dy, float dp) {
        gYaw = wrap(gYaw + dy);
        gPitch = std::clamp(gPitch + dp, -1.35f, 0.6f);
    }
    void zoom(float notches, float nearest, float farthest) {
        gDist = std::clamp(gDist * std::pow(0.88f, notches), nearest, farthest);
    }
    void step(float dt) {
        const float k = ease(dt, 0.13f);
        yaw = wrap(yaw + wrap(gYaw - yaw) * k);
        pitch += (gPitch - pitch) * k;
        dist += (gDist - dist) * k;
        at = at + (gAt - at) * k;
    }
};

// A row has to be rested on before it's shown: running down a list fits nothing.
struct Rest {
    long long key = -1;
    double since = 0.;
    bool on(long long k, double now, double delay) {
        if (k != key) key = k, since = now;
        return now - since >= delay;
    }
};
}  // namespace room
