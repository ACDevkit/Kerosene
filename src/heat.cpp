// Kerosene - Heat: Clear Heat and Clear Identification (Player).
//
// After the stars are gone, GTA VI's police keep searching where the crime happened: the red "heat" stars under the
// minimap, which step down (3, 2, 1) until the game says "Heat cleared", and the identification icons under them (the
// outfit and the face accessories the police saw; the weapon icon is a live check: shown while you're armed in the area).
// No native ends it: the natives the scripts use for crimes and incidents didn't touch it, and none of them is called when
// the game clears it (traced in game; research/heat/NOTES.md). The heat lives in police records in the game's memory:
//
//   record +0x00   0x0000000100000001
//   record +0x10   what the police saw: hair / face, face accessories, outfit (item hashes, up to +0x3B; +0x3C is the
//                  weapon group, left alone)
//   record +0xC0   a count, twice (6 / 6, 9 / 9: the same small number in both halves)
//   record +0xD0   the heat tier, one of six hashes (1 DCE6E966 ... 6 9326A70C, the criminal-status tiers worldsmith by
//                  worldsmithh lists), and 0x6B1418B5 after it
//
// Checked in game on 1.0.2.1 (larp, 2026-12-10): with the tier set to 0 in every record the game said "Heat cleared" at
// once (three times, once three minutes into a 3-star heat that ends by itself after about 16 minutes); with the outfit /
// face hashes set to 0 the outfit and facial icons went away while the heat went on. From the menu (22:47): Clear
// Identification took the icons away (2 records), then Clear Heat gave "Heat cleared" (2 records, level 3), in ~3 s each.
//
// The records have no fixed address, so both actions look for them: writable memory below 8 GB (where every record seen
// was), 32 MB a frame on the worker fiber, a few seconds in all. A record is only taken when all four fields above match,
// and each write is made only if the value is still the one read (under SEH). Game build 1.0.2.1 only.
#include "kerosene.h"

#include <cstring>
#include <vector>

namespace heat {
namespace {
constexpr uint32_t kTiers[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
constexpr uint32_t kTierTag = 0x6B1418B5u;          // the dword after the tier
constexpr uint64_t kHead = 0x0000000100000001ull;   // record +0x00
constexpr size_t kPairOff = 0xC0, kTierOff = 0xD0, kRecordSize = 0xD8;
constexpr size_t kSeenFrom = 0x10, kSeenTo = 0x3C;  // the description: hair / face, accessories, outfit
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = 0x200000000ull;
constexpr size_t kChunk = 0x10000, kPerFrame = size_t(32) << 20;
constexpr int kMaxRecords = 32;

bool g_busy = false;

// ---- guarded memory access. No C++ objects live in these functions (SEH rules). -----------------------------------
bool guardedCopy(void* dst, uintptr_t src, size_t n) {
    __try {
        memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guardedSwap(uintptr_t at, uint32_t want, uint32_t put) {  // writes put only if at still holds want
    __try {
        volatile uint32_t* p = reinterpret_cast<volatile uint32_t*>(at);
        if (*p != want) return false;
        *p = put;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool isTier(uint32_t v) {
    for (uint32_t t : kTiers) if (t == v) return true;
    return false;
}

int tierOf(uint32_t v) {
    for (int i = 0; i < 6; ++i) if (kTiers[i] == v) return i + 1;
    return 0;
}

bool isRecord(uintptr_t r, uint32_t* tier) {
    uint8_t b[kRecordSize];
    if (!guardedCopy(b, r, sizeof b)) return false;
    uint64_t head = 0, pair = 0;
    uint32_t t = 0, tag = 0;
    memcpy(&head, b, 8);
    memcpy(&pair, b + kPairOff, 8);
    memcpy(&t, b + kTierOff, 4);
    memcpy(&tag, b + kTierOff + 4, 4);
    const uint32_t lo = uint32_t(pair), hi = uint32_t(pair >> 32);
    if (head != kHead || lo != hi || lo == 0 || lo > 255 || tag != kTierTag || !isTier(t)) return false;
    *tier = t;
    return true;
}

// The police records with a heat tier now. Worker fiber: waits a frame every 32 MB.
int find(uintptr_t* out, int max) {
    std::vector<uint8_t> buf(kChunk);
    const uintptr_t own = reinterpret_cast<uintptr_t>(buf.data());
    int n = 0;
    size_t frame = 0;
    uintptr_t at = kScanFrom;
    MEMORY_BASIC_INFORMATION mi{};
    while (at < kScanTo && n < max && VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) {
        const uintptr_t rb = reinterpret_cast<uintptr_t>(mi.BaseAddress), re = rb + mi.RegionSize;
        if (re <= at) break;
        const bool rw = mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE &&
                        (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
        for (uintptr_t p = rw ? std::max(at, rb) : re; p < re && p < kScanTo && n < max; p += kChunk) {
            const size_t len = size_t(std::min<uintptr_t>(kChunk, re - p));
            if (p + len > own && p < own + kChunk) continue;  // our own copy of what we just read
            if (!guardedCopy(buf.data(), p, len)) continue;
            for (size_t i = 0; i + 8 <= len && n < max; i += 4) {
                uint32_t tag;
                memcpy(&tag, &buf[i + 4], 4);
                if (tag != kTierTag) continue;
                uint32_t t;
                memcpy(&t, &buf[i], 4);
                if (!isTier(t) || p + i < kTierOff) continue;
                const uintptr_t r = p + i - kTierOff;
                uint32_t tier = 0;
                if (isRecord(r, &tier)) out[n++] = r;
            }
            frame += len;
            if (frame >= kPerFrame) { frame = 0; WAIT(0); }
        }
        at = re;
    }
    return n;
}

bool start(const char* label, std::function<void()> fn) {
    if (getGameVersion() != KEROSENE_GAME_BUILD) { util::notify("Heat: needs game build 1.0.2.1"); return false; }
    if (g_busy) { util::notify("Heat: already looking, a moment"); return false; }
    g_busy = true;
    if (!jobs::post(label, [fn] { fn(); g_busy = false; })) { g_busy = false; return false; }
    return true;
}
}  // namespace

void clearHeat() {
    start("Clearing the heat", [] {
        uintptr_t recs[kMaxRecords];
        const int n = find(recs, kMaxRecords);
        int cleared = 0, highest = 0;
        for (int i = 0; i < n; ++i) {
            uint32_t tier = 0;
            if (!isRecord(recs[i], &tier)) continue;
            if (guardedSwap(recs[i] + kTierOff, tier, 0)) { ++cleared; highest = std::max(highest, tierOf(tier)); }
        }
        util::log("heat: %d record(s), %d cleared (highest tier %d)", n, cleared, highest);
        if (cleared) util::notify("Heat cleared (%d police record(s), heat level %d)", cleared, highest);
        else util::notify("No heat to clear");
    });
}

void clearIdentification() {
    start("Clearing your identification", [] {
        uintptr_t recs[kMaxRecords];
        const int n = find(recs, kMaxRecords);
        int touched = 0;
        for (int i = 0; i < n; ++i) {
            uint32_t tier = 0, seen[(kSeenTo - kSeenFrom) / 4] = {};
            if (!isRecord(recs[i], &tier) || !guardedCopy(seen, recs[i] + kSeenFrom, sizeof seen)) continue;
            bool any = false;
            for (size_t k = 0; k < sizeof seen / 4; ++k)
                if (seen[k] && guardedSwap(recs[i] + kSeenFrom + 4 * k, seen[k], 0)) any = true;
            if (any) ++touched;
        }
        util::log("heat: identification cleared in %d of %d record(s)", touched, n);
        if (touched) util::notify("Identification cleared (%d police record(s)). The weapon icon still shows while you're armed in the area", touched);
        else util::notify(n ? "The police have no description of you" : "No heat: nothing to clear");
    });
}

}  // namespace heat
