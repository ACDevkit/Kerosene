// Auto Teleport to Objective (0.15.1): when it goes, and to which objective. Twice a second it's told how you are and the main
// objectives on the map; bookmarks.cpp does the rest.
//
//   It goes    to an objective you haven't been to, the nearest first, once that has been on the map for a second and you've
//              been in control for a second (three after it took you somewhere).
//   It stays   while you're at any objective (nearer than the distance picked), or not far from the last one it took you to:
//              with several on the map, the next comes when that one's done.
//   Once each  while it's on the map: you follow someone who drives off yourself. A mark made anew in the same place is the same
//              objective, a fixed one that's put elsewhere is a new one.
//   Nowhere    is a mark that comes along as you drive: it's on your own vehicle, or on a passenger.
//   Not again  A mission that failed because of the teleport puts the same objective up again, and going there at once would
//              fail it again. So never straight back to the last place within two minutes, nor to any place a third time in
//              five: that one is left to you.
//
// No game, no Windows: tests/goal_watch_test.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace goals {

struct Goal {
    int id = 0;          // its blip
    float x = 0, y = 0;
    float dist = 0;      // from you; an area: from its edge
    bool moves = false;  // it's on someone or something, not a fixed place
};
struct You {
    double now = 0;
    bool free = false;     // in control: your own camera, on foot or at the wheel, no teleport running
    bool driving = false;  // at the wheel
    float x = 0, y = 0;
    float from = 50.f;     // nearer than this is being there
    float keep = 150.f;    // nearer than this to the last one it took you to: still there
};
enum class Do { Nothing, Go, Leave };  // Leave: it was there a moment ago, so that one is left to you (said once)

constexpr double kShown = 1.0, kFree = 1.0, kLanded = 3.0;     // s: on the map; in control; in control after a teleport
constexpr double kThere = 2.0;                                 // s near one before you've been there (not driving past)
constexpr double kGone = 10.0, kLast = 120.0, kOften = 300.0;  // s: a mark is forgotten; the last place again; a third time
constexpr float kSamePlace = 15.f, kSameMover = 60.f;          // m: the same place; the same someone
constexpr float kOnBoard = 8.f, kRide = 2.5f, kLeap = 150.f;   // m: on your vehicle; driven since the last look; a teleport
constexpr int kRefused = 3;                                    // teleports that couldn't start, before it's left to you

class Watch {
public:
    // Switched on by hand: what's on the map now is new. Without this (Remember Options brought it back) it isn't.
    void byHand() {
        *this = Watch{};
        m_leave = false;
    }

    // Go: to goals[*which], and went() says what came of it.
    Do look(const You& you, const std::vector<Goal>& goals, size_t* which) {
        if (!you.free) m_freeSince = -1;
        else if (m_freeSince < 0) m_freeSince = you.now;
        forget(you.now);
        const float dx = m_placed ? you.x - m_x : 0.f, dy = m_placed ? you.y - m_y : 0.f, moved = std::hypot(dx, dy);
        const bool drove = you.driving && moved > kRide && moved < kLeap;
        m_x = you.x;
        m_y = you.y;
        m_placed = true;

        std::vector<size_t> known;  // each one's place in m_known
        for (const Goal& g : goals) {
            known.push_back(entry(g, goals, you.now));
            Known& k = m_known[known.back()];
            const bool along = std::hypot(g.x - k.x - dx, g.y - k.y - dy) < moved * 0.5f;  // it went where you drove
            if (!g.moves && !samePlace(k, g)) k = Known{g.id, g.x, g.y, false, you.now};
            k.id = g.id;
            k.x = g.x;
            k.y = g.y;
            k.moves = g.moves;
            k.seen = you.now;
            if (!g.moves || g.dist >= kOnBoard) k.along = 0;
            else if (drove) k.along = along ? std::min(k.along + 1, 2) : 0;
            if (g.dist >= you.from) k.nearSince = -1;
            else if (k.nearSince < 0) k.nearSince = you.now;
            if (m_leave || k.along > 1 || (k.nearSince >= 0 && you.now - k.nearSince >= kThere)) k.been = true;
        }
        m_leave = false;

        if (!you.free || you.now - m_freeSince < (m_landed ? kLanded : kFree)) return Do::Nothing;
        m_landed = false;
        Known* best = nullptr;
        for (size_t i = 0; i < goals.size(); ++i) {
            Known& k = m_known[known[i]];
            if (k.along > 1) continue;
            if (goals[i].dist < you.from || (k.last && goals[i].dist < you.keep)) return Do::Nothing;  // you're at one
            if (k.been || you.now - k.since < kShown || (best && goals[i].dist >= goals[*which].dist)) continue;
            best = &k;
            *which = i;
        }
        if (!best) return Do::Nothing;
        if (!again(goals[*which], you.now)) return Do::Go;
        best->been = true;
        return Do::Leave;
    }

    // What came of Go: the teleport started, or it couldn't.
    void went(bool started, const Goal& g, double now) {
        m_freeSince = -1;
        for (Known& k : m_known) {
            const bool it = k.id == g.id;
            if (it && (started || ++k.refused >= kRefused)) k.been = true;
            if (started) k.last = it;
        }
        if (!started) return;
        m_landed = true;
        m_jumps.push_back({g.x, g.y, now});
    }

private:
    struct Known {
        int id = 0;
        float x = 0, y = 0;
        bool moves = false;
        double since = 0, seen = 0, nearSince = -1;
        bool been = false, last = false;  // you were there or it's left to you; the last one it took you to
        int along = 0, refused = 0;       // looks in a row that it came along; teleports that couldn't start
    };
    struct Jump { float x, y; double at; };
    std::vector<Known> m_known;
    std::vector<Jump> m_jumps;
    bool m_leave = true, m_landed = false, m_placed = false;
    float m_x = 0, m_y = 0;
    double m_freeSince = -1;

    template <class T> static bool samePlace(const T& a, const Goal& g) {
        return std::hypot(a.x - g.x, a.y - g.y) <= (g.moves ? kSameMover : kSamePlace);
    }
    // The one it knows by this mark; else one like it in the same place whose mark is gone (made anew); else a new one.
    size_t entry(const Goal& g, const std::vector<Goal>& goals, double now) {
        auto onMap = [&](int id) { return std::any_of(goals.begin(), goals.end(), [&](const Goal& o) { return o.id == id; }); };
        for (size_t k = 0; k < m_known.size(); ++k) if (m_known[k].id == g.id) return k;
        for (size_t k = 0; k < m_known.size(); ++k)
            if (m_known[k].moves == g.moves && samePlace(m_known[k], g) && !onMap(m_known[k].id)) return k;
        m_known.push_back(Known{g.id, g.x, g.y, g.moves, now});
        return m_known.size() - 1;
    }
    void forget(double now) {
        m_known.erase(std::remove_if(m_known.begin(), m_known.end(), [&](const Known& k) { return now - k.seen > kGone; }), m_known.end());
        m_jumps.erase(std::remove_if(m_jumps.begin(), m_jumps.end(), [&](const Jump& j) { return now - j.at > kOften; }), m_jumps.end());
    }
    bool again(const Goal& g, double now) const {
        const auto times = std::count_if(m_jumps.begin(), m_jumps.end(), [&](const Jump& j) { return samePlace(j, g); });
        return times > 1 || (times && samePlace(m_jumps.back(), g) && now - m_jumps.back().at < kLast);
    }
};

}  // namespace goals
