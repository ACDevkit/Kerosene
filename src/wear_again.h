// Kerosene - Wear Again After a Load: the rules that need no game, for wardrobe.cpp and tests/npc_outfits_test.cpp.
// The game dresses Jason and Lucia itself after a load and leaves out pieces it can't find then (a dress copied off an
// NPC), whatever was written for the save. So the last look Kerosene put on is kept in outfits.ini and put on again.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace wearagain {

constexpr double kSettle = 4.0;  // seconds the same pieces are on, with nothing in the way

// Check: after a load, is a piece missing? Look: other clothes on since. Visit: the game's wardrobe or a shop was open.
enum class Do { Nothing, Check, Look, Visit };

// Whether the kept look may go on: never before Remember Options has put both toggles back (restored).
inline bool allowed(bool restored, bool on, bool keepInSave) { return restored && on && keepInSave; }

// Something due for a lead that a job takes care of over some seconds. What comes up while it runs stays due. Assigned like the
// flag it stands in for: true is a new one.
class Due {
    unsigned m_asked = 0;
    bool m_due = false;
public:
    Due& operator=(bool on) { return m_asked += on, m_due = on, *this; }
    operator bool() const { return m_due; }
    unsigned asked() const { return m_asked; }  // for done(), read when the job starts
    bool done(unsigned asked, bool again = false) { return m_asked == asked && (m_due = again, true); }  // false: a newer one is due
};

// One lead. body: what's on them, as one number.
class Watch {
    uint64_t m_ped = 0, m_body = 0;
    double m_since = 0;
    bool m_seen = false, m_waiting = true, m_moved = false, m_visited = false;
public:
    bool waiting() const { return m_waiting; }
    void gone() { m_waiting = true, m_seen = m_moved = m_visited = false; }  // no character: a load
    void chose() { m_waiting = false; }                         // you put something on yourself: that stands
    void redo(Do what) { (what == Do::Check ? m_waiting : what == Do::Visit ? m_visited : m_moved) = true, m_seen = false; }  // it couldn't be done yet
    Do tick(double now, uint64_t ped, uint64_t body, bool blocked, bool visiting = false) {
        if (ped != m_ped) {
            const bool visited = m_visited;  // other clothes can come with a new body: the visit still counts
            gone(), m_ped = ped, m_visited = visited;
        }
        if (visiting) return m_visited = true, m_seen = false, Do::Nothing;
        if (blocked) return m_seen = false, Do::Nothing;
        if (!m_seen || body != m_body) {
            m_moved = m_moved || body != m_body;
            m_seen = true, m_body = body, m_since = now;
            return Do::Nothing;
        }
        if (now - m_since < kSettle) return Do::Nothing;
        if (m_visited) return m_visited = m_moved = false, Do::Visit;
        if (m_waiting) return m_waiting = m_moved = false, Do::Check;
        if (m_moved) return m_moved = false, Do::Look;
        return Do::Nothing;
    }
};

// An outfit list's pieces that the game's wardrobe doesn't hold (live:ITEM[:PACK]).
inline std::vector<std::pair<uint32_t, uint32_t>> live(const std::string& list) {
    std::vector<std::pair<uint32_t, uint32_t>> v;
    for (size_t at = 0; at < list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        const std::string t = list.substr(at, end - at);
        if (t.rfind("live:", 0) == 0) {
            char* rest = nullptr;
            const uint32_t item = uint32_t(strtoul(t.c_str() + 5, &rest, 16));
            if (item) v.push_back({item, rest && *rest == ':' ? uint32_t(strtoul(rest + 1, nullptr, 16)) : 0});
        }
        at = end + 1;
    }
    return v;
}
// Whether a list is kept: only one with such pieces (the game brings the others back), and none in a whole look, which
// comes back by itself.
inline bool keeps(const std::string& list) {
    return !live(list).empty() && list.find("wear:") == std::string::npos && list.find("look:") == std::string::npos;
}
// Whether a piece is off for certain: what's on could be read (a character never has nothing on) and it isn't there. That
// something else on them changed says nothing about it.
template <class P> bool isOff(bool read, const std::vector<P>& on, uint32_t item) {
    return read && !on.empty() && std::none_of(on.begin(), on.end(), [item](const P& x) { return x.item == item; });
}
// Kerosene's own pieces (mine) after these were asked off: one the game kept on stays its own.
template <class P> void dropOff(std::vector<uint32_t>& mine, const std::vector<uint32_t>& asked, bool read, const std::vector<P>& on) {
    mine.erase(std::remove_if(mine.begin(), mine.end(), [&](uint32_t i) { return std::find(asked.begin(), asked.end(), i) != asked.end() && isOff(read, on, i); }), mine.end());
}
// The kept look's pieces that are on already after a load are Kerosene's own again: after a restart it doesn't know them, and the
// next change or save would leave them out. same(want, on, pack): one piece, by any of its items. How many are on.
template <class P, class Same, class Catalog>
int ownAgain(const std::string& list, const std::vector<P>& on, std::vector<uint32_t>& mine, std::map<uint32_t, uint32_t>& packs, Same same, Catalog catalog) {
    int n = 0;
    for (const auto& [item, pack] : live(list)) {
        bool found = false;
        for (const P& x : on) {
            if (!x.item || !same(item, x.item, pack)) continue;
            found = true;
            if (std::find(mine.begin(), mine.end(), x.item) == mine.end()) mine.push_back(x.item);
            if (pack && !catalog(x.item)) packs.emplace(x.item, pack);
        }
        n += found;
    }
    return n;
}
// After a visit to the game's wardrobe: anything put on or taken off there.
inline bool changedInVisit(std::vector<uint32_t> before, std::vector<uint32_t> now) {
    std::sort(before.begin(), before.end());
    std::sort(now.begin(), now.end());
    return before != now;
}
// Without a visit: something is worn there now that wasn't before. A piece that's only gone can be the game's doing.
inline bool changedInGame(const std::vector<uint32_t>& before, const std::vector<uint32_t>& now) {
    return std::any_of(now.begin(), now.end(), [&](uint32_t i) { return std::find(before.begin(), before.end(), i) == before.end(); });
}

}  // namespace wearagain
