// Stop Time Except You: a held skeleton keeps its rows, and who stands still (timestop/pose_hold.h, timestop_rules.h).
#include "timestop/pools.h"
#include "timestop/pose_hold.h"
#include "timestop_rules.h"

#include <cstdio>
#include <vector>

static int g_failed = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : void((++g_failed, std::printf("line %d: %s\n", __LINE__, #x))))

// A skeleton as the game lays it out: two parts, 5 + 3 bones.
struct Skeleton {
    alignas(16) uint8_t head[0x200] = {};
    uint8_t partA[0x80] = {}, partB[0x80] = {};
    std::vector<uint8_t> data;
    int rows = 0;
    explicit Skeleton(int rows_, uint8_t fill) { shape(rows_, fill); }
    void shape(int rows_, uint8_t fill) {
        rows = rows_;
        data.assign(size_t(rows) * 0x60 + 0x30 + 8 * 2 + 16, 0xEE);  // 16 bytes past the end: nobody may touch them
        uint8_t* const at = data.data();
        const int parts = 2;
        const uint8_t *a = partA, *b = partB;
        const uint16_t five = 5, three = 3;
        std::memcpy(head, &at, 8), std::memcpy(head + 0x14, &parts, 4), std::memcpy(head + 0x18, &a, 8), std::memcpy(head + 0x20, &b, 8);
        std::memcpy(head + 0x1D8, &rows, 4), std::memcpy(partA + 0x6C, &five, 2), std::memcpy(partB + 0x6C, &three, 2);
        for (int bone = 0; bone < 8; ++bone) place(bone, bone < rows ? int16_t(bone) : int16_t(-1));
        root(0x77);
        animate(fill);
    }
    void place(int bone, int16_t row) { std::memcpy(data.data() + size_t(rows) * 0x60 + 0x30 + size_t(bone) * 2, &row, 2); }
    void root(uint8_t v) { std::memset(data.data() + size_t(rows) * 0x30, v, 0x30); }
    void animate(uint8_t v) {  // what the game's pass writes
        std::memset(data.data(), v, size_t(rows) * 0x30);
        std::memset(data.data() + size_t(rows + 1) * 0x30, v + 1, size_t(rows) * 0x30);
    }
    bool shows(uint8_t v) const {
        for (int i = 0; i < rows * 0x30; ++i)
            if (data[size_t(i)] != v || data[size_t((rows + 1) * 0x30 + i)] != uint8_t(v + 1)) return false;
        return true;
    }
    bool edges(uint8_t rootIs) const {
        for (int i = 0; i < 0x30; ++i)
            if (data[size_t(rows * 0x30 + i)] != rootIs) return false;
        for (size_t i = data.size() - 16; i < data.size(); ++i)
            if (data[i] != 0xEE) return false;
        return true;
    }
};

static void poses() {
    using namespace posehold;
    Skeleton s(8, 10);
    Layout at;
    CHECK(read(s.head, &at) && at.rows == 8 && at.bones == 8);
    CHECK(at.locals() == s.data.data() && at.poses() == s.data.data() + 9 * 0x30 && at.places() == s.data.data() + 8 * 0x60 + 0x30);

    Still still;
    CHECK(!still.put(at));  // nothing taken yet
    still.take(at);
    s.animate(50), s.root(0x55);
    CHECK(s.shows(50));
    CHECK(still.put(at) && s.shows(10));
    CHECK(s.edges(0x55));  // the root's own row and what lies past the end stay the game's

    s.place(3, -1);  // a bone left out far away: other rows
    s.animate(60);
    CHECK(read(s.head, &at) && !still.put(at) && s.shows(60));
    still.take(at);
    s.animate(61);
    CHECK(still.put(at) && s.shows(60));

    s.shape(5, 70);  // fewer rows at the same address, as another ped's could be
    CHECK(read(s.head, &at) && at.rows == 5 && !still.put(at) && s.shows(70) && s.edges(0x77));

    for (int bad : {0, -1, kMostRows + 1}) {
        std::memcpy(s.head + 0x1D8, &bad, 4);
        CHECK(!read(s.head, &at));
    }
    s.shape(8, 1);
    for (int bad : {0, -3, kMostParts + 1}) {
        std::memcpy(s.head + 0x14, &bad, 4);
        CHECK(!read(s.head, &at));
    }
    CHECK(!read(nullptr, &at));
}

static void list() {
    using namespace posehold;
    static int marks[kMost + 1];
    Stills all;
    CHECK(!all.add(nullptr) && all.count() == 0);
    for (int i = 0; i < kMost; ++i) CHECK(all.add(&marks[i]));
    CHECK(!all.add(&marks[kMost]) && all.count() == kMost);  // full
    CHECK(all.add(&marks[7]) && all.count() == kMost);       // there already
    all.find(&marks[kMost - 1])->rows = 99;
    all.remove(&marks[0]);
    CHECK(!all.find(&marks[0]) && all.count() == kMost - 1 && all.find(&marks[kMost - 1]) && all.find(&marks[kMost - 1])->rows == 99);
    all.remove(&marks[0]);
    CHECK(all.count() == kMost - 1 && all.add(&marks[kMost]) && !all.find(&marks[kMost])->taken);
    all.clear();
    CHECK(all.count() == 0 && !all.find(&marks[5]));
}

static void rules() {
    using namespace stoptime;
    Someone walker, driver, passenger, target, you, held;
    driver.inVehicle = passenger.inVehicle = true;
    target.inVehicle = target.yourRide = true;
    you.you = true;
    held.withYou = true;
    CHECK(person(walker) == Part::Whole && person(driver) == Part::Pose && person(passenger) == Part::Pose);
    CHECK(person(you) == Part::Free && person(held) == Part::Free);
    CHECK(person(target) == Part::Free);  // whoever you pull out of a car can be pulled
    you.inVehicle = true;
    CHECK(person(you) == Part::Free);
    walker.yourRide = true;  // stands beside it: no reason to move
    CHECK(person(walker) == Part::Whole);

    CHECK(vehicleStops(false, true, 0.f) && vehicleStops(false, false, 5.f));  // traffic, and a car rolling by itself
    CHECK(!vehicleStops(false, false, 0.f));                                    // parked
    CHECK(!vehicleStops(true, true, 30.f));                                     // yours
    CHECK(inside(0, 5000, false) && inside(0, 0, true));  // everywhere
    CHECK(inside(50, 50, false) && !inside(50, 50.1f, false) && inside(50, 52.9f, true) && !inside(50, 53.1f, true));
    CHECK(inside(500, 524, true) && !inside(500, 526, true) && inside(10, 12, true) && !inside(10, 12, false));
    CHECK(pinAgainAfter(0) == 0 && pinAgainAfter(149) == 0 && pinAgainAfter(200) > 0 && pinAgainAfter(3000) > pinAgainAfter(200));

    CHECK(thingStops(false, 12.f, 6.f) && !thingStops(true, 12.f, 6.f) && !thingStops(false, 0.f, 6.f) && !thingStops(false, 12.f, 1.f));
}

// A made-up pool of 8 slots, and the game's handle function: mode 0 only knows who has a handle.
static uint64_t g_handles[8];
static int g_asked = 0, g_madeHere = 0;
alignas(16) static uint8_t g_store[8 * 0x100];
static uint32_t g_flags[8];
static void handleOf(uint64_t entity, uint64_t* out, int mode) {
    const size_t i = size_t(entity - reinterpret_cast<uint64_t>(g_store)) / 0x100;
    ++g_asked;
    if (!g_handles[i] && mode == 2) g_handles[i] = 0x100000001ull + i, ++g_madeHere;
    out[0] = g_handles[i], out[1] = g_handles[i] ? 0x7700000055ull : 0;
}
static void put(int slot, uint32_t generation, uint8_t type, bool handle, float x, int16_t cell) {
    uint8_t* const e = g_store + slot * 0x100;
    const float at[3] = {x, 2, 3};
    const int16_t cells[2] = {cell, -1};
    std::memcpy(e + 0x70, at, 12), std::memcpy(e + 0x7C, cells, 4);
    e[0x30] = type;
    g_flags[slot] = generation << 17 | 0x1FFFF;
    g_handles[slot] = handle ? 0x900000001ull + uint64_t(slot) : 0;
}
static void everybody() {
    using namespace pools;
    Header h{};
    h.storage = reinterpret_cast<uint64_t>(g_store), h.slots = reinterpret_cast<uint64_t>(g_flags);
    h.stride = 0x100, h.capacity = 8, h.used = 4, h.mask = 0x1FFFF;
    CHECK(sane(h));
    put(0, 1, 3, true, 5, 10), put(2, 1, 3, false, 6, -3), put(3, 1, 4, false, 7, 0), put(7, 1, 3, false, 8, 0);
    g_flags[5] = 0x1FFFE;  // free: not all bits
    Watch w;
    w.kind = 3;
    std::vector<One> out;
    float reach = 0;
    const auto look = [&](int budget) { out.clear(); w.look(h, &handleOf, &budget, {0, 0, 0}, reach, &out); return int(out.size()); };
    CHECK(look(9) == 0 && g_asked == 0);     // new: left for one frame
    CHECK(look(1) == 2 && g_madeHere == 1);  // one had a handle, one got one, and no more could be made
    CHECK(w.without == 1 && g_handles[7] == 0);
    CHECK(out[0].at.x == 325 && out[0].at.y == -30 && out[0].at.z == 3 && out[1].at.x == -90);
    CHECK(look(0) == 2 && look(5) == 3 && g_madeHere == 2 && g_handles[3] == 0);  // slot 3 isn't a ped
    const int asked = g_asked;
    put(2, 1, 3, true, 9, 0);
    CHECK(look(5) == 3 && g_asked == asked && out[1].at.x == 9);  // known ones cost no question, and are where they are now
    put(2, 2, 3, false, 1, 0);                                    // another ped in the slot
    CHECK(look(5) == 2 && look(5) == 3 && g_madeHere == 3 && out[1].handle.a == g_handles[2]);
    g_flags[0] = 0;
    CHECK(look(5) == 2);
    CHECK(apart({0, 0, 0}, {3, 4, 0}) == 5);
    put(1, 1, 3, false, 0, 9);  // 288 m away
    put(4, 1, 3, true, 0, 9);   // as far, with a handle already
    reach = 100;
    const int before = g_madeHere;
    CHECK(look(5) == 2 && look(5) == 3 && g_madeHere == before && g_handles[1] == 0);  // none is made for who is too far
    reach = 300;
    CHECK(look(5) == 4 && g_madeHere == before + 1);

    Header pool{};
    pool.capacity = 4096, pool.used = 3000;
    CHECK(spare(pool) == 4096 - 3000 - 512);
    pool.used = 3600;
    CHECK(spare(pool) == 0);
    pool.capacity = 1000, pool.used = 700;
    CHECK(spare(pool) == 44);
    pool.used = 1001;
    CHECK(spare(pool) == 0);
    for (Header bad : {Header{}, h, h, h, h}) {
        static int which = 0;
        switch (which++) {
            case 1: bad.storage = 5; break;
            case 2: bad.stride = 0x40; break;
            case 3: bad.capacity = 100000; break;
            case 4: bad.mask = 0; break;
        }
        CHECK(!sane(bad));
    }
}

static void leftBehind() {  // a vehicle of the copy before this one
    using stoptime::stillThere;
    CHECK(stillThere(0.f, 0.1) && stillThere(0.9f, 5));  // it stands where it was let go: pushed again
    CHECK(!stillThere(1.f, 0.1) && !stillThere(30.f, 2));  // it drives already: left alone
    CHECK(!stillThere(0.f, 10) && !stillThere(0.f, -1));  // too long ago, or a time that can't be
}

int main() {
    everybody();
    poses();
    list();
    rules();
    leftBehind();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
