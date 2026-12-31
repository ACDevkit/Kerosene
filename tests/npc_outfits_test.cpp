// Outfits copied off NPCs: put on again after a load (src/wear_again.h), and which NPC they came from (src/npc_kits.h).
#include "../src/npc_kits.h"
#include "../src/wear_again.h"

#include <cstdio>

static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL: line %d: %s\n", __LINE__, #c); } } while (0)

static std::map<std::wstring, std::map<std::string, std::string>> g_disk;
static bool g_locked = false;  // the file is there and can't be read
struct FakeIni {
    std::map<std::string, std::string> kv;
    bool bad = false;
    bool load(const std::wstring& p) { bad = g_locked; if (bad || !g_disk.count(p)) return false; kv = g_disk[p]; return true; }
    bool unread() const { return bad; }
    void set(const std::string& k, const std::string& v) { kv[k] = v; }
    bool save(const std::wstring& p, const char*) const { if (g_locked) return false; g_disk[p] = kv; return true; }
};

static void kits() {
    const std::wstring p = L"npc_kits.ini";
    g_disk[p] = {{"0000000A", "00000000000000BB"}};
    g_locked = true;
    npckits::NpcKits<FakeIni> k;
    CHECK(k.find(0xA, p, 0) == 0);
    k.note(0xC, 0xDD);
    CHECK(!k.save(p, 0) && k.unsaved() && g_disk[p].size() == 1);  // not written over
    g_locked = false;
    CHECK(k.find(0xA, p, 10) == 0xBB && k.save(p, 10) && !k.unsaved());
    CHECK(g_disk[p].size() == 2 && g_disk[p]["0000000C"] == "00000000000000DD");
    k.note(0xA, 0xCC);  // the same piece on an NPC of another model: the first one's kit is still tried
    CHECK(k.save(p, 10) && g_disk[p]["0000000A"] == "00000000000000CC,00000000000000BB");
    npckits::NpcKits<FakeIni> b;
    CHECK(b.all(0xA, p, 0) == (std::vector<uint64_t>{0xCC, 0xBB}) && b.all(0xB, p, 0).empty());
    b.note(0xA, 0xBB);  // its kit had it
    CHECK(b.unsaved() && b.find(0xA, p, 0) == 0xBB && b.all(0xA, p, 0).size() == 2);
    {   // four models, none of the first three has it: the last one is still asked
        double left = 12;
        for (size_t models = 4; models; --models) {
            const double t = npckits::kitShare(8, left, models);
            CHECK(t >= 3 - 1e-9);
            left -= t;
        }
        CHECK(npckits::kitShare(8, 12, 1) == 8 && npckits::kitShare(8, 12, 0) == 0);
    }
}

static void again() {
    using wearagain::Do;
    const std::string outfit = "699E8F41,9B192BF8,live:E2FC1155,live:421348A8:42F8BE65,=E2FC1155:768BC00A,=421348A8:E067789F";
    const auto v = wearagain::live(outfit);
    CHECK(v.size() == 2 && v[0].first == 0xE2FC1155 && !v[0].second && v[1].first == 0x421348A8 && v[1].second == 0x42F8BE65);
    CHECK(wearagain::keeps(outfit) && !wearagain::keeps("") && !wearagain::keeps("699E8F41,=5D8591E7:1D4C528A"));
    CHECK(!wearagain::keeps(outfit + ",wear:42F8BE656D5B90EA:0") && !wearagain::keeps(outfit + ",look:3"));
    CHECK(!wearagain::changedInGame({1, 2, 3}, {1, 3}) && wearagain::changedInGame({1, 2}, {1, 4}));

    {   // outfit B is picked while A is written for the save: A's write doesn't settle it
        wearagain::Due due;
        CHECK(!due);
        due = true;
        unsigned a = due.asked();
        CHECK(due && due.done(a) && !due);
        due = true, a = due.asked();
        due = true;  // B
        CHECK(!due.done(a) && due && !due.done(a, true));
        CHECK(due.done(due.asked(), true) && due);  // has to be written once more
        CHECK(due.done(due.asked()) && !due);
        due = true, a = due.asked(), due = false;   // dropped meanwhile
        CHECK(due.done(a) && !due);
    }

    struct On { uint32_t item, cat; };
    using Ons = std::vector<On>;
    // what the next write keeps: Kerosene's own pieces among those on
    const auto kept = [](const std::vector<uint32_t>& mine, const Ons& on) {
        std::string s;
        for (const On& x : on)
            if (std::find(mine.begin(), mine.end(), x.item) != mine.end()) { char t[32]; std::snprintf(t, sizeof t, "live:%08X,", x.item); s += t; }
        return s;
    };
    {   // taken off in Wearing Now, but the game keeps it on while another piece goes: it stays Kerosene's and is kept
        std::vector<uint32_t> mine{5};
        const Ons was{{1, 10}, {5, 20}, {77, 30}}, now{{1, 10}, {5, 20}};
        CHECK(!wearagain::isOff(true, was, 5u) && !wearagain::isOff(true, now, 5u) && wearagain::isOff(true, now, 77u));
        wearagain::dropOff(mine, {5}, true, now);
        CHECK(mine.size() == 1 && wearagain::keeps(kept(mine, now)));
        wearagain::dropOff(mine, {5}, false, Ons{{1, 10}});  // not read
        wearagain::dropOff(mine, {5}, true, Ons{});          // a character never has nothing on
        CHECK(mine.size() == 1);
        wearagain::dropOff(mine, {5}, true, Ons{{1, 10}});
        CHECK(mine.empty());
    }
    {   // a restart with every piece of the kept look on already: they're Kerosene's again, and a change after it keeps them
        const auto same = [](uint32_t want, uint32_t is, uint32_t pack) { return want == is || (want == 0xA2 && is == 0xA3 && pack == 0xBB); };
        const auto catalog = [](uint32_t i) { return i == 0xA1; };
        const std::string list = "00000001,live:000000A1:000000CC,live:000000A2:000000BB,live:000000A4";
        Ons on{{0, 5}, {1, 10}, {0xA1, 20}, {0xA3, 30}, {0xA4, 40}};
        std::vector<uint32_t> mine;
        std::map<uint32_t, uint32_t> packs;
        CHECK(wearagain::ownAgain(list, on, mine, packs, same, catalog) == 3);
        CHECK(mine == (std::vector<uint32_t>{0xA1, 0xA3, 0xA4}) && packs == (std::map<uint32_t, uint32_t>{{0xA3, 0xBB}}));
        on[1].item = 2;  // the change: another piece of the wardrobe's
        CHECK(wearagain::live(kept(mine, on)).size() == 3);
        on.pop_back();
        mine.clear();
        CHECK(wearagain::ownAgain(list, on, mine, packs, same, catalog) == 2 && mine.size() == 2);  // one is missing: put on again
    }

    wearagain::Watch w;
    const auto run = [&w](double from, double to, uint64_t ped, uint64_t body, bool blocked) {  // the one answer in that time
        int check = 0, look = 0;
        for (double t = from; t < to; t += 0.5) {
            const Do d = w.tick(t, ped, body, blocked);
            check += d == Do::Check, look += d == Do::Look;
        }
        return check * 10 + look;
    };
    CHECK(run(0, 3, 1, 7, false) == 0);     // not before it has settled
    CHECK(run(3, 20, 1, 7, false) == 10);   // once after a load, and never again on its own
    CHECK(run(20, 40, 1, 8, false) == 1);   // other clothes: looked at once
    CHECK(run(40, 60, 1, 8, true) == 0 && run(60, 80, 1, 8, false) == 0);  // a mission in between changes nothing
    CHECK(run(80, 100, 2, 8, false) == 10);  // another ped: a load or a character switch
    w.gone();
    CHECK(run(100, 120, 2, 8, true) == 0 && run(120, 140, 2, 8, false) == 10);  // the same ped after a load; waits while blocked
    w.gone();
    w.tick(140, 2, 8, false);
    w.chose();  // you pick something before it's back: that stands
    CHECK(!w.waiting() && run(141, 160, 2, 9, false) == 1);

    {   // switched off last time: Remember Options puts that back at 5 s, after the look would have settled
        wearagain::Watch v;
        for (double t = 0; t < 30; t += 0.5) CHECK(v.tick(t, 1, 7, !wearagain::allowed(t >= 5, t < 5, true)) == Do::Nothing);
        CHECK(!wearagain::allowed(false, true, true) && !wearagain::allowed(true, true, false) && wearagain::allowed(true, true, true));
    }
    {   // the game's wardrobe opened before the look is back: the visit is answered first
        wearagain::Watch v;
        CHECK(v.tick(0, 1, 7, false) == Do::Nothing);
        for (double t = 1; t < 9; t += 0.5) CHECK(v.tick(t, 1, t < 5 ? 7 : 8, false, true) == Do::Nothing);
        Do first = Do::Nothing;
        double t = 9;
        for (; t < 20 && first == Do::Nothing; t += 0.5) first = v.tick(t, 1, 8, false);
        CHECK(first == Do::Visit && v.waiting());
        wearagain::Watch same = v;
        v.chose();  // something changed there: the old look stays away
        CHECK(!v.waiting() && v.tick(t + 9, 1, 8, false) == Do::Nothing);
        CHECK(same.tick(t + 9, 1, 8, false) == Do::Check);  // nothing did: it still comes back
        same.redo(Do::Visit);  // not written: asked again
        same.tick(t + 10, 1, 8, false);
        CHECK(same.tick(t + 15, 1, 8, false) == Do::Visit);
    }
    CHECK(wearagain::changedInVisit({1, 2, 3}, {1, 3}) && wearagain::changedInVisit({1, 2}, {1, 4}) && !wearagain::changedInVisit({1, 2}, {2, 1}));
}

int main() {
    kits();
    again();
    std::printf("npc_outfits_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
