// Kerosene - Heat (Player > Wanted Level > Heat): Clear Heat, Clear Identification, and the icon switches.
//
// After the stars are gone, GTA VI's police keep searching where the crime happened: the red "heat" stars under the
// minimap, which step down (3, 2, 1) until the game says "Heat cleared", and the profiling icons under them: what the
// police know about you (clothing, appearance, vehicle, weapon; CCTV, cloud CCTV and couple not seen yet). No native ends
// it: the natives the scripts use for crimes and incidents didn't touch it, and none of them is called when the game
// clears it (traced in game; research/heat/NOTES.md). The heat lives in police records in the game's memory:
//
//   record +0x00   1, then a small count (1 / 1 in most heats, 2 / 1 in a heat set from 6 stars)
//   record +0x10   appearance: hair, face, hat, glasses (item hashes, to +0x2F)
//   record +0x30   clothing: shirt, trousers (to +0x3B); +0x3C the weapon group (GROUP_PISTOL...): erasing it, and the
//                  bytes after it, didn't take the weapon icon away, a live check (a weapon in your hands in the area)
//   record +0x70   the vehicle model the police saw, and a hash after it (empty on foot)
//   record +0xC0   a count, twice (6 / 6, 7 / 7, 9 / 9)
//   record +0xD0   the heat tier, one of six hashes (1 DCE6E966 ... 6 9326A70C, the criminal-status tiers worldsmith by
//                  worldsmithh lists), and 0x6B1418B5 after it
//
// Checked in game on 1.0.2.1 (larp, 2026-12-10): the tier set to 0 in every record -> "Heat cleared" at once (from the
// menu too, ~3 s); each part of the description set to 0 -> its icon goes while the heat goes on, and comes back when the
// values are written back (clothing, appearance, vehicle). Setting the tier one up or down changed the record but not
// the red stars on the HUD (left out).
//
// The records have no fixed address, so the options look for them: writable memory below 8 GB (where every record seen
// was), 32 MB a frame on the worker fiber, a few seconds. The records found are kept while they still hold a heat tier,
// so the switches after the first act at once. A record is only taken when the head, the count, the tier and its tag
// match, and each write is made only if the value is still the one read (under SEH). Game build 1.0.2.1 only.
#include "kerosene.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace heat {
namespace {
constexpr uint32_t kTiers[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
constexpr uint32_t kTierTag = 0x6B1418B5u;          // the dword after the tier
constexpr size_t kPairOff = 0xC0, kTierOff = 0xD0, kRecordSize = 0xD8;
constexpr size_t kFaceFrom = 0x10, kFaceTo = 0x30;  // hair, face, hat, glasses: the appearance icon
constexpr size_t kOutfitFrom = 0x30, kOutfitTo = 0x3C;  // shirt, trousers: the clothing icon
constexpr size_t kCarFrom = 0x70, kCarTo = 0x78;     // the vehicle model the police saw, and a hash after it: the vehicle icon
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
    const uint32_t hLo = uint32_t(head), hHi = uint32_t(head >> 32);
    if (hHi != 1 || hLo == 0 || hLo > 255 || lo != hi || lo == 0 || lo > 255 || tag != kTierTag || !isTier(t)) return false;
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

// ---- the heat editor: the records found last, kept while they're still records with a heat tier ----------------------
// A part of the description hidden (an icon switched off) is saved per record, and written back when it's switched on.
struct Part {
    size_t from, to;
    uint32_t saved[8];
    bool hidden;
};
struct Rec {
    uintptr_t at;
    Part face{kFaceFrom, kFaceTo, {}, false}, outfit{kOutfitFrom, kOutfitTo, {}, false}, car{kCarFrom, kCarTo, {}, false};
};
std::vector<Rec> g_recs;
bool g_outfitIcon = true, g_faceIcon = true, g_carIcon = true;

int level(uintptr_t r) {
    uint32_t t = 0;
    return isRecord(r, &t) ? tierOf(t) : 0;
}

void forgetGone() {  // drops records that are gone or cleared (tier 0); with none left the icons are the game's again
    g_recs.erase(std::remove_if(g_recs.begin(), g_recs.end(), [](const Rec& r) { return level(r.at) == 0; }), g_recs.end());
    if (g_recs.empty()) g_outfitIcon = g_faceIcon = g_carIcon = true;
}

void hide(uintptr_t r, Part& p) {
    if (p.hidden) return;
    uint32_t cur[8] = {};
    const size_t n = (p.to - p.from) / 4;
    if (!guardedCopy(cur, r + p.from, n * 4)) return;
    for (size_t k = 0; k < n; ++k) {
        p.saved[k] = 0;
        if (cur[k] && guardedSwap(r + p.from + 4 * k, cur[k], 0)) p.saved[k] = cur[k];
    }
    p.hidden = true;
}

void show(uintptr_t r, Part& p) {
    if (!p.hidden) return;
    for (size_t k = 0; k < (p.to - p.from) / 4; ++k)
        if (p.saved[k]) guardedSwap(r + p.from + 4 * k, 0, p.saved[k]);
    p.hidden = false;
}

void applyIcons() {  // makes every known record match the switches
    for (Rec& r : g_recs) {
        if (g_faceIcon) show(r.at, r.face); else hide(r.at, r.face);
        if (g_outfitIcon) show(r.at, r.outfit); else hide(r.at, r.outfit);
        if (g_carIcon) show(r.at, r.car); else hide(r.at, r.car);
    }
}

// Worker fiber. The known records if any are still valid, otherwise a search (~3 s). New ones get the switches applied.
int records() {
    forgetGone();
    if (!g_recs.empty()) return int(g_recs.size());
    uintptr_t found[kMaxRecords];
    const int n = find(found, kMaxRecords);
    for (int i = 0; i < n; ++i) g_recs.push_back(Rec{found[i]});
    applyIcons();
    return n;
}

int highest() {
    int h = 0;
    for (const Rec& r : g_recs) h = std::max(h, level(r.at));
    return h;
}

void iconJob(const char* label) {
    start(label, [] {
        const bool wanted[3] = {g_outfitIcon, g_faceIcon, g_carIcon};
        if (!records()) {
            util::notify("No heat: the icons only show while the police are searching");
            g_outfitIcon = g_faceIcon = g_carIcon = true;
            return;
        }
        g_outfitIcon = wanted[0], g_faceIcon = wanted[1], g_carIcon = wanted[2];
        applyIcons();
        util::notify("Clothing icon %s, appearance icon %s, vehicle icon %s (%d police record(s))", g_outfitIcon ? "on" : "off",
                     g_faceIcon ? "on" : "off", g_carIcon ? "on" : "off", int(g_recs.size()));
    });
}
}  // namespace

void clearHeat() {
    start("Clearing the heat", [] {
        uintptr_t recs[kMaxRecords];
        const int n = find(recs, kMaxRecords);
        int cleared = 0, top = 0;
        for (int i = 0; i < n; ++i) {
            uint32_t tier = 0;
            if (!isRecord(recs[i], &tier)) continue;
            if (guardedSwap(recs[i] + kTierOff, tier, 0)) { ++cleared; top = std::max(top, tierOf(tier)); }
        }
        forgetGone();
        util::log("heat: %d record(s), %d cleared (highest tier %d)", n, cleared, top);
        if (cleared) util::notify("Heat cleared (%d police record(s), heat level %d)", cleared, top);
        else util::notify("No heat to clear");
    });
}

void clearIdentification() {
    g_outfitIcon = g_faceIcon = g_carIcon = false;
    iconJob("Clearing your identification");
}

std::string levelText() {
    if (g_busy) return "...";
    if (g_recs.empty()) return "-";
    const int h = highest();
    return h ? util::fmt("%d", h) : std::string("-");
}

bool* outfitIcon() { return &g_outfitIcon; }
bool* faceIcon() { return &g_faceIcon; }
bool* carIcon() { return &g_carIcon; }
void iconsChanged() { iconJob("Changing the heat icons"); }

void tick(double now) {  // UI fiber: once a second, drops the records the game has ended
    static double s_next = 0;
    if (now < s_next || g_busy || g_recs.empty()) return;
    s_next = now + 1.0;
    forgetGone();
}

}  // namespace heat
