// Kerosene - character looks: dress the player in any of their model's own looks (outfit:<model>#look=N).
//
// A story character such as cs_mandy has a list of looks in the game's outfit data (packs.rpf); a ped of that
// model normally gets one at random, and some (Mandy's look 1) are never picked at random. The game's own
// routines put a ped into a chosen one. The order and the addresses come from the Protagonist Swap Mod
// (https://github.com/Sweet-Victory/protagonist-swap-mod, alpha 2.0, wears.rs, GPL-3.0-or-later); this file is
// Kerosene's own code that calls them, game build 1.0.2.1 only:
//   +0x5B56080 default look (out 16 bytes, model number, look index): fills the look; bytes 4..7 are the hash the
//              look is filed under, which equals the model record's +0x21C for the model's own looks
//   +0x5BAFA20 load look (out 0x40 bytes, model number, look*, 1): asks for the look's files
//   +0x2778940 outfit record of (look*): the record; its +0x3D8 is the token the dress routine wants
//   +0x19E4E60 dress (ped*, look*, 2, token, block, block): puts the ped into the look; returns non-zero if taken
// The model map (key -> number -> record) is read the way the game's own lookup reads it.
//
// The look is put on once. When the game dresses the player again on its own (a cutscene, a respawn, a model
// change) it picks its own look again; choose the look again then.
#include "kerosene.h"
#include "version.h"

#include <windows.h>

#include <cstring>

namespace looks {
namespace {

constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kMapCount = 0x076D5CD4, kMapBuckets = 0x076D5CD8, kInUse = 0x076D5CC0, kRecords = 0x076D5C98,
                   kStride = 0x076D5CA0;
constexpr uint64_t kBucket = 0x58;
constexpr uint32_t kNoModel = 0x3FFFFF;
constexpr uint64_t kLocalPlayer = 0x0AB56E38;
constexpr uint64_t kDefaultLook = 0x05B56080, kLoadLook = 0x05BAFA20, kOutfitRecordOf = 0x02778940, kDress = 0x019E4E60;
constexpr uint64_t kRecordWardrobe = 0x21C, kRecordToken = 0x3D8;
constexpr int kMostLooks = 128;
// Waits are in seconds, not frames: at a high frame rate a frame count runs out long before the game has read the
// look's files from disk the first time, which is why the first try of a look used to fail and the second (files
// now in memory) worked.
constexpr double kDressDelay = 0.75;  // seconds between asking for the files and the first try at dressing
constexpr double kRetryEvery = 0.25;  // seconds between tries while the files are still coming in
constexpr double kGiveUpAfter = 10.0; // seconds after asking for the files before giving up
// The first time after a model change, the game's load call can fault (the second call works): ask again this often,
// this many times, before saying the look can't be loaded.
constexpr double kLoadRetryEvery = 0.2;
constexpr int kLoadTries = 10;

using DefaultLookFn = void(__fastcall*)(uint8_t* out, uint32_t number, uint32_t index);
using LoadLookFn = void(__fastcall*)(uint8_t* out, uint32_t number, const uint8_t* look, uint8_t one);
using OutfitRecordOfFn = uint64_t(__fastcall*)(const uint8_t* look);
using DressFn = uint8_t(__fastcall*)(uint64_t ped, const uint8_t* look, uint8_t two, uint64_t token, const uint8_t* a,
                                     const uint8_t* b);

uint64_t g_base = 0;
int g_state = 0;  // 0 not checked, 1 usable, -1 not usable
std::string g_why;

// The look being put on: the game keeps a pointer to these bytes, so they live as long as Kerosene does.
alignas(16) uint8_t g_look[16] = {};
alignas(16) uint8_t g_loadOut[0x40] = {};
uint32_t g_number = kNoModel;
int g_index = -1;
double g_asked = -1;  // when the files were asked for; -1 nothing pending
double g_next = 0;    // when to try dressing next
int g_loadTries = 0;  // > 0 while the files still have to be asked for again (the last ask faulted)

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
template <class T> bool peek(uint64_t p, T* out) {
    if (!readable(p, sizeof(T))) return false;
    memcpy(out, reinterpret_cast<const void*>(p), sizeof(T));
    return true;
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !peek(g_base + 0x3C, &pe) || pe < 0x40 || pe > 0x1000 || !peek(g_base + pe + 8, &stamp) ||
        !peek(g_base + pe + 0x18 + 0x38, &size)) {
        g_why = "the game image can't be read";
        return false;
    }
    if (stamp != KEROSENE_GAME_BUILD || size != kImageSize) {
        g_why = util::fmt("needs game build 1.0.2.1 (this one is %08X)", stamp);
        return false;
    }
    g_state = 1;
    return true;
}

// The record of model number `number`, as the game's own lookup finds it; 0 if none.
uint64_t recordOf(uint32_t number) {
    if (number == kNoModel) return 0;
    uint64_t inUse = 0, records = 0;
    uint32_t stride = 0;
    uint8_t bits = 0;
    if (!peek(g_base + kInUse, &inUse) || !peek(inUse + (number >> 3), &bits) || !((bits >> (number & 7)) & 1)) return 0;
    if (!peek(g_base + kRecords, &records) || !records || !peek(g_base + kStride, &stride)) return 0;
    uint64_t record = 0;
    return peek(records + uint64_t(number) * stride, &record) ? record : 0;
}

// Model number of a 64-bit model key through the game's key -> number map; kNoModel if not there.
uint32_t numberOf(uint64_t key) {
    uint32_t buckets = 0;
    if (!key || !peek(g_base + kMapCount, &buckets) || !buckets) return kNoModel;
    const uint64_t bucket = g_base + kMapBuckets + (key % buckets) * kBucket;
    uint32_t entries = 0;
    uint64_t keys = 0, numbers = 0;
    if (!peek(bucket + 4, &entries) || !peek(bucket + 8, &keys) || !peek(bucket + 0x18, &numbers)) return kNoModel;
    if (entries > (1u << 20)) entries = 1u << 20;
    for (uint32_t i = 0; i < entries; ++i) {
        uint64_t k = 0;
        if (!peek(keys + uint64_t(i) * 8, &k)) return kNoModel;
        if (k == key) {
            uint32_t n = 0;
            return peek(numbers + uint64_t(i) * 4, &n) ? (n & kNoModel) : kNoModel;
        }
    }
    return kNoModel;
}

// ---- calls into the game. No C++ objects live in these functions (SEH rules). --------------------------------
bool guardedLookOf(uint32_t number, uint32_t index, uint8_t* out16) {
    __try {
        memset(out16, 0, 16);
        reinterpret_cast<DefaultLookFn>(g_base + kDefaultLook)(out16, number, index);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardedLoad(uint32_t number) {
    __try {
        memset(g_loadOut, 0, sizeof(g_loadOut));
        reinterpret_cast<LoadLookFn>(g_base + kLoadLook)(g_loadOut, number, g_look, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// 1 taken, 0 refused, -1 no outfit record, -2 faulted
int guardedDress(uint64_t ped) {
    __try {
        const uint64_t record = reinterpret_cast<OutfitRecordOfFn>(g_base + kOutfitRecordOf)(g_look);
        if (record < 0x10000) return -1;
        const uint64_t token = *reinterpret_cast<const uint64_t*>(record + kRecordToken);
        alignas(16) static uint8_t blocks[2][32];
        memset(blocks, 0, sizeof(blocks));
        return reinterpret_cast<DressFn>(g_base + kDress)(ped, g_look, 2, token, blocks[0], blocks[1]) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

// The player's ped object and its model number / record, checked against each other. False if not readable.
bool player(uint64_t* ped, uint32_t* number, uint64_t* record) {
    if (!check()) return false;
    const uint64_t key = game::modelOf(game::me());
    *number = numberOf(key);
    *record = recordOf(*number);
    uint64_t p = 0, pr = 0;
    if (!*record || !peek(g_base + kLocalPlayer, &p) || !p || !peek(p + 0x20, &pr) || pr != *record) return false;
    *ped = p;
    return true;
}

}  // namespace

bool usable(std::string* why) {
    const bool ok = check();
    if (!ok && why) *why = g_why;
    return ok;
}

int count() {
    uint64_t ped = 0, record = 0;
    uint32_t number = kNoModel, filed = 0;
    if (!player(&ped, &number, &record) || !peek(record + kRecordWardrobe, &filed) || !filed) return 0;
    int n = 0;
    uint32_t first = 0;
    uint8_t look[16];
    while (n < kMostLooks) {
        if (!guardedLookOf(number, uint32_t(n), look)) break;
        uint32_t id = 0, under = 0;
        memcpy(&id, look, 4);
        memcpy(&under, look + 4, 4);
        if (under != filed || (n > 0 && id == first)) break;
        if (n == 0) first = id;
        ++n;
    }
    return n;
}

void wear(int index) {
    std::string why;
    if (!usable(&why)) return util::notify("Character looks unavailable: %s", why.c_str());
    uint64_t ped = 0, record = 0;
    uint32_t number = kNoModel;
    if (!player(&ped, &number, &record)) return util::notify("Couldn't read your character");
    const int n = count();
    if (n <= 0) return util::notify("This character has no looks of its own");
    if (index < 0 || index >= n) return util::notify("This character has looks 0 to %d", n - 1);
    if (!guardedLookOf(number, uint32_t(index), g_look)) {
        util::log("looks: reading look %d of model %u faulted", index, number);
        return util::notify("Couldn't load that look");
    }
    uint32_t id = 0;
    memcpy(&id, g_look, 4);
    g_number = number;
    g_index = index;
    g_asked = util::now();
    if (guardedLoad(number)) {
        util::log("looks: model %u look %d (id %08X): files asked for, dressing in %.2f s", number, index, id, kDressDelay);
        g_loadTries = 0;
        g_next = g_asked + kDressDelay;
    } else {
        // Seen the first time after a model change: the same call works a moment later, so ask again from tick().
        util::log("looks: model %u look %d (id %08X): asking for the files faulted, asking again", number, index, id);
        g_loadTries = 1;
        g_next = g_asked + kLoadRetryEvery;
    }
    util::notify("Changing into look %d...", index);
}

void tick() {
    if (g_asked < 0) return;
    const double now = util::now();
    if (now < g_next) return;
    uint64_t ped = 0, record = 0;
    uint32_t number = kNoModel;
    if (!player(&ped, &number, &record) || number != g_number) {
        g_asked = -1;
        util::log("looks: the player changed model before look %d was put on", g_index);
        return util::notify("Your character changed: pick the look again");
    }
    if (g_loadTries > 0) {
        if (!guardedLoad(number)) {
            if (++g_loadTries > kLoadTries) {
                g_asked = -1;
                util::log("looks: asking for the files of look %d faulted %d times", g_index, kLoadTries);
                return util::notify("Couldn't load that look");
            }
            g_next = now + kLoadRetryEvery;
            return;
        }
        util::log("looks: files of look %d asked for on try %d, dressing in %.2f s", g_index, g_loadTries + 1, kDressDelay);
        g_loadTries = 0;
        g_asked = now;
        g_next = now + kDressDelay;
        return;
    }
    const int r = guardedDress(ped);
    const double waited = now - g_asked;
    // While the files are still coming in there is no outfit record yet: that is expected, so only log the outcome.
    if (r != -1 || waited + kRetryEvery >= kGiveUpAfter)
        util::log("looks: dress the player (%llX) in look %d after %.2f s -> %s", (unsigned long long)ped, g_index,
                  waited, r == 1 ? "taken" : r == 0 ? "refused" : r == -1 ? "no outfit record" : "faulted");
    if (r == 1) {
        g_asked = -1;
        return util::notify("Look %d on", g_index);
    }
    // The files may not be in yet (the first time a look is used they come from disk): keep trying until the
    // time is up.
    if (r != -2 && waited + kRetryEvery < kGiveUpAfter) {
        g_next = now + kRetryEvery;
        return;
    }
    g_asked = -1;
    util::notify("The game didn't take look %d", g_index);
}

}  // namespace looks
