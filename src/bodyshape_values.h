// Kerosene - Body Shape's arithmetic: what a slider shows, how far it goes, and how Body Fat and Body Muscle move every
// part at once. No game, no menu, no Windows: tests/bodyshape_values_test.cpp runs it as it is.
//
// All values are percent (100 is 1.0 in the game's control). A body part's value is its "more" input minus its "less"
// input. bodyshape.ini keeps the difference from the character's own value (the delta), as it always has.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace bodyvalues {

constexpr float kStep = 5.f;  // one press on a slider

// What a control may hold in the game (1.0 = 100%), and how far below their own a part with a "less" input goes.
struct Limits { float min, max, less; };

// The character's own inputs for one part. pair: it has a "less" input.
struct Own { float more = 0.f, less = 0.f; bool pair = false; };

struct Range { float lo, hi; };

inline float clampTo(float v, const Range& r) { return std::min(r.hi, std::max(r.lo, v)); }
inline float value(const Own& o) { return (o.more - (o.pair ? o.less : 0.f)) * 100.f; }

// The slider's steps are counted from its low end (ui.cpp), so the low end is a whole number of steps from the
// character's own value: however far a slider was moved, their own value is always one of its stops.
inline float stepsBelow(float own, float lo, float step = kStep) { return own - step * std::floor(std::max(0.f, own - lo) / step + 1e-3f); }

inline Range range(const Own& o, const Limits& l) {
    const float own = value(o);
    const float hi = o.pair ? (l.max - o.less) * 100.f : l.max * 100.f;
    const float lo = o.pair ? std::max(own - l.less * 100.f, (o.more - l.max) * 100.f) : l.min * 100.f;
    return {stepsBelow(own, lo), std::max(own, hi)};
}

// One part under Body Fat or Body Muscle. delta: how far from the character's own it is set.
struct Part { float own = 0.f; Range r{0.f, 0.f}; float delta = 0.f; };

inline float shown(const Part& p) { return clampTo(p.own + p.delta, p.r); }
// The delta for a value picked on a slider; the character's own value is exactly 0 (nothing to hold in the game).
inline float deltaFor(const Part& p, float v) {
    const float d = std::round((clampTo(v, p.r) - p.own) * 100.f) / 100.f;
    return std::fabs(d) < 0.02f ? 0.f : d;
}

inline float average(const std::vector<Part>& parts) {
    double sum = 0;
    for (const Part& p : parts) sum += shown(p);
    return parts.empty() ? 0.f : float(sum / double(parts.size()));
}
inline float averageOwn(const std::vector<Part>& parts) {
    double sum = 0;
    for (const Part& p : parts) sum += p.own;
    return parts.empty() ? 0.f : float(sum / double(parts.size()));
}
inline Range averageRange(const std::vector<Part>& parts) {
    if (parts.empty()) return {0.f, 0.f};
    double lo = 0, hi = 0;
    for (const Part& p : parts) lo += p.r.lo, hi += p.r.hi;
    const float own = averageOwn(parts), n = float(parts.size());
    return {stepsBelow(own, float(lo) / n), float(hi) / n};
}

// A control a reset still has to put back to the character's own value, as it is on the body now.
struct Debt {
    bool setAgain = false;  // its slider was moved since: that holds it now
    bool ownKnown = false;  // without their own value there's nothing to put back
    bool onBody = false;    // the body has it (one that's still loading, or another look, can lack it for now)
    bool isOwn = false;     // their own value is on it, or was just written
};
inline bool hasToWrite(const Debt& d) { return !d.setAgain && d.ownKnown && d.onBody && !d.isOwn; }
inline bool paid(const Debt& d) { return d.setAgain || !d.ownKnown || (d.onBody && d.isOwn); }

// The game gave the character another body (a new Weight Tier): a control nothing of ours is on, and which holds still.
inline bool ownChanged(float own, float before, float now) {
    return std::fabs(now - before) <= 1e-4f && std::fabs(now - own) > 5e-3f;
}

// Body Fat / Body Muscle: every part moves by the same amount, so what makes a body its own stays. A part at the end of
// its scale waits there; the shape it all started from is remembered, so on the way back it falls in where it left.
// Anything else that changes a part (its own slider, a reset, a random body, a preset) starts a new shape: seen here by
// the parts no longer being as this left them, so nobody has to say so.
class Together {
public:
    // Moves the parts until their average is `target`.
    void moveTo(std::vector<Part>& parts, float target) {
        if (parts.empty()) return;
        bool same = last_.size() == parts.size();
        for (size_t i = 0; same && i < parts.size(); ++i) same = last_[i].delta == parts[i].delta && last_[i].own == parts[i].own;
        if (!same) {
            start_.clear();
            for (const Part& p : parts) start_.push_back(double(shown(p)));
        }
        double lo = 0, hi = 0;  // the shift that puts every part at its low / high end
        for (size_t i = 0; i < parts.size(); ++i) {
            lo = std::min(lo, double(parts[i].r.lo) - start_[i]);
            hi = std::max(hi, double(parts[i].r.hi) - start_[i]);
        }
        for (int k = 0; k < 60; ++k) {  // the average only grows with the shift
            const double mid = (lo + hi) / 2;
            (averageAt(parts, mid) < double(target) ? lo : hi) = mid;
        }
        const double shift = std::round((lo + hi) / 2 * 100.0) / 100.0;
        for (size_t i = 0; i < parts.size(); ++i) parts[i].delta = deltaFor(parts[i], float(start_[i] + shift));
        last_ = parts;
    }

private:
    double averageAt(const std::vector<Part>& parts, double shift) const {
        double sum = 0;
        for (size_t i = 0; i < parts.size(); ++i)
            sum += std::min(double(parts[i].r.hi), std::max(double(parts[i].r.lo), start_[i] + shift));
        return sum / double(parts.size());
    }
    std::vector<double> start_;  // the values the shift counts from
    std::vector<Part> last_;     // as this left them
};

// Another body's inputs for one part, put on a body whose own are `own`: what goes in the game, and how far the part's
// value ends up from their own. A part without a "less" input takes the other body's value as one.
struct Pasted { float more = 0.f, less = 0.f, delta = 0.f; };
inline Pasted paste(const Own& own, float more, float less, const Limits& l) {
    const Range r{l.min, l.max};
    Pasted p;
    p.more = clampTo(own.pair ? more : more - less, r);
    p.less = own.pair ? clampTo(less, r) : 0.f;
    p.delta = value({p.more, p.less, own.pair}) - value(own);
    return p;
}

// The body of a ped that isn't a story character comes with the look it's in, so its own values are what the game put
// there last. Controls by id: `now` in the game, `own` as known, `ours` what Kerosene wrote (and hasn't taken back).
using Values = std::map<uint32_t, float>;
inline bool sameValue(float a, float b) { return std::fabs(a - b) <= 1e-4f; }
// The game put a body of its own on since: a control isn't as it was left.
inline bool gameChanged(const Values& now, const Values& own, const Values& ours) {
    for (const auto& n : now) {
        const auto o = ours.find(n.first), b = own.find(n.first);
        if (o != ours.end() ? !sameValue(o->second, n.second) : b == own.end() || !sameValue(b->second, n.second)) return true;
    }
    return false;
}
// That body is their own from now on. A control that still holds what Kerosene wrote keeps the own value known for it.
inline void takeOver(const Values& now, Values& own, Values& ours) {
    for (const auto& n : now) {
        const auto o = ours.find(n.first);
        if (o != ours.end() && sameValue(o->second, n.second) && own.count(n.first)) continue;
        own[n.first] = n.second;
        ours.erase(n.first);
    }
    for (auto it = own.begin(); it != own.end();) {
        if (now.count(it->first)) { ++it; continue; }
        ours.erase(it->first);
        it = own.erase(it);
    }
}
// After a reload of Kerosene: what is on the body and isn't their own is what it had put there.
inline Values leftOn(const Values& now, const Values& own) {
    Values out;
    for (const auto& n : now)
        if (const auto b = own.find(n.first); b != own.end() && !sameValue(b->second, n.second)) out[n.first] = n.second;
    return out;
}
// The game builds a body over several frames: it's read once it has been still for half a second.
class Settle {
public:
    void reset() { *this = Settle{}; }  // another ped, or the body is known
    // now: the controls as they are. notBefore: not read before that. moving: gets those that never rest (an animation has them).
    template <class Ids> bool still(const Values& now, double t, double notBefore, Ids& moving) {
        if (since_ < 0 || t < notBefore) since_ = t;
        if (at_ < 0 || now != seen_) {
            if (t - since_ > 4.0)
                for (const auto& n : now)
                    if (const auto p = seen_.find(n.first); p != seen_.end() && p->second != n.second) moving.insert(n.first);
            seen_ = now, at_ = t;
        }
        return t >= notBefore && t - at_ >= 0.5;
    }

private:
    Values seen_;
    double at_ = -1, since_ = -1;
};

}  // namespace bodyvalues
