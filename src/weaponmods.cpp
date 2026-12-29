// Kerosene - weapon customization (0.13.0, issue #195; Discord: HassanHitman88): the parts on the guns Jason and Lucia
// own, read from their inventory, and parts fitted the way the game fits them.
//
// The way through (the vehicle Mod Shop's lesson: issue #1's item-slot limit is out of date): a gun is an item in the
// weapon locker with slots of its own, its base part in the gun's own slot and each attachment, finish and part in a
// slot under it (records: +0x28 fitted). A part is booked into one of those slots with the game's own inventory
// transaction, as Item Spawner adds an item (wallet::addItemTo: of the slots the game's slot search offers for the part,
// the one this gun owns), then fitted with _INVENTORY_EQUIP_ITEM_WITH_GUID (wardrobe::equip), as the wardrobe puts a
// phone case on. Each step is logged ("wmods:"); `lab wtree` lists the parts of the gun in your hands, `lab wpart PART
// [SLOT]` fits one, so one attachment is tested before anything else is built on it.
#include "kerosene.h"
#include "gun_base.h"
#include "undo.h"

#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <random>

#include <functional>
#include <set>

#include "weapon_mods_catalog.inc"
#include "weapon_info_catalog.inc"

namespace wmods {
using namespace inv;
std::function<bool(uint32_t, const uint64_t*, uint32_t)> simFit;
namespace {
constexpr uint32_t kLockerSlots[] = {0x7A78C04Du, 0xB0D77466u, 0x1D2757A5u};  // where the weapon locker keeps guns
bool lockerSlot(uint32_t s) { return s == kLockerSlots[0] || s == kLockerSlots[1] || s == kLockerSlots[2]; }
// Every copy of `item` under `from` (not inside another copy): each Give Weapon adds one, so there can be many.
struct Copy { uint64_t g[2]; uint32_t slot; bool worn; };
int g_forceCopy = -1;  // readGun reads this copy (an index of gunCopies) when set: a fitting done on every carried copy
int gunCopies(int inv, const uint64_t from[2], uint32_t item, Copy* out, int max) {
    struct Node { uint64_t g[2]; int depth; };
    std::vector<Node> stack{{{from[0], from[1]}, 0}};
    int n = 0, visited = 0;
    while (!stack.empty() && visited < 30000) {
        const Node nd = stack.back();
        stack.pop_back();
        PartRec cur;
        if (!recOf(inv, nd.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids() && i < 512; ++i) {
            PartRec c;
            if (!childOf(inv, nd.g, i, &c)) continue;
            ++visited;
            if (c.item() == item) {
                if (n < max) memcpy(out[n].g, c.b, 16), out[n].slot = c.slot(), out[n].worn = c.b[0x28] != 0;
                ++n;
                continue;
            }
            if (c.kids() && nd.depth < 6) {
                Node k;
                memcpy(k.g, c.b, 16);
                k.depth = nd.depth + 1;
                stack.push_back(k);
            }
        }
    }
    return n;
}
// Which of the copies is in your hands: the game says so by GUID, its inventory doesn't always (in game, 29 Dec 2026: of a
// gun's record in the locker and the one in your hands neither was marked equipped). -1: none of them, now or last time.
std::map<uint32_t, std::pair<uint64_t, uint64_t>> g_handHad;  // the last one seen in your hands: it's away for a moment in every redraw
int handCopy(const Ped& p, uint32_t weapon, const Copy* copies, int n) {
    const auto at = [&](uint64_t a, uint64_t b) {
        for (int i = 0; i < n; ++i)
            if ((a | b) && copies[i].g[0] == a && copies[i].g[1] == b) return i;
        return -1;
    };
    alignas(16) uint64_t g[4] = {};
    // GET_PED_WEAPON_GUID_AT_ATTACH_POINT(ped, GUID*, attach point, bool), called as the game's own scripts do: 0 the hand
    if (vh::invoke<BOOL>(0xA71ADD9A96D61DDEull, p, g, 0, FALSE)) {
        const int i = at(g[0], g[1]);
        if (i >= 0) return g_handHad[weapon] = {g[0], g[1]}, i;
    }
    const auto had = g_handHad.find(weapon);
    return had == g_handHad.end() ? -1 : at(had->second.first, had->second.second);
}
}  // namespace

bool readGun(const Ped& p, uint32_t weapon, Gun* g, std::string* why) {
    *g = Gun{};
    g->weapon = weapon;
    g->inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    if (g->inv == 0 || g->inv == -1) {
        if (why) *why = "inventory";
        return false;
    }
    uint64_t ch[2];
    if (!characterNode(p, g->inv, ch)) {
        if (why) *why = "inventory";
        return false;
    }
    // Which copy: the one in your hands. Of every copy (in game, 16 Dec: parts fitted fine but on another copy of the gun
    // than the one held), the one the game says is in them, else a carried one (in the weapon locker's gun slots) marked
    // equipped, else a carried one, else any.
    Copy copies[64];
    const int n = gunCopies(g->inv, ch, weapon, copies, 64);
    if (n <= 0) {
        if (why) *why = "gun";
        return false;
    }
    int pick = g_forceCopy >= 0 || n < 2 ? -1 : handCopy(p, weapon, copies, n < 64 ? n : 64);
    for (int i = 0; i < n && i < 64 && pick < 0; ++i)
        if (lockerSlot(copies[i].slot) && copies[i].worn) pick = i;
    for (int i = 0; i < n && i < 64 && pick < 0; ++i)
        if (lockerSlot(copies[i].slot)) pick = i;
    if (pick < 0) pick = 0;
    if (g_forceCopy >= 0 && g_forceCopy < n && g_forceCopy < 64) pick = g_forceCopy;
    memcpy(g->guid, copies[pick].g, 16);
    g->slot = copies[pick].slot;
    g->copies = n;
    g->copy = pick;
    for (int i = 0; i < n && i < 64; ++i)
        g->copyText += util::fmt(" %s%08X%s", i == pick ? ">" : "", copies[i].slot, copies[i].worn ? "*" : "");
    PartRec r;
    if (!recOf(g->inv, g->guid, &r)) {
        if (why) *why = "gun";
        return false;
    }
    // Its parts: the gun's children, and theirs (an attachment can hold parts of its own), two levels down.
    struct Q { uint64_t g[2]; int depth; uint32_t owner, rootSlot; };
    std::vector<Q> todo{{{g->guid[0], g->guid[1]}, 0, weapon, 0}};
    while (!todo.empty() && g->parts.size() < 256) {
        const Q q = todo.back();
        todo.pop_back();
        PartRec cur;
        if (!recOf(g->inv, q.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids() && i < 128; ++i) {
            PartRec k;
            if (!childOf(g->inv, q.g, i, &k)) continue;
            Part part;
            part.item = k.item();
            part.slot = k.slot();
            part.fitted = k.b[0x28] != 0;
            part.owner = q.owner;
            part.depth = q.depth;
            memcpy(part.guid, k.b, 16);
            part.parent[0] = q.g[0], part.parent[1] = q.g[1];
            part.rootSlot = q.depth == 0 ? part.slot : q.rootSlot;  // the slot of the gun it hangs from
            g->parts.push_back(part);
            if (q.depth < 2 && k.kids()) todo.push_back({{part.guid[0], part.guid[1]}, q.depth + 1, part.item, part.rootSlot});
        }
    }
    return true;
}
// The carried copies of a gun (in the weapon locker's gun slots), as gunCopies numbers them: the one in your hands is
// one of these. Empty when it can't be read.
std::vector<int> carriedCopies(const Ped& p, uint32_t weapon) {
    std::vector<int> out;
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    uint64_t ch[2];
    if (inv == 0 || inv == -1 || !characterNode(p, inv, ch)) return out;
    Copy copies[64];
    const int n = gunCopies(inv, ch, weapon, copies, 64);
    for (int i = 0; i < n && i < 64; ++i)
        if (lockerSlot(copies[i].slot)) out.push_back(i);
    return out;
}
// fn once for each carried copy (readGun reading that one), or once as usual when there's one or none.
extern bool g_showing;
template <class F> void onEveryCarriedCopy(uint32_t weapon, F fn) {
    if (g_showing) return fn();  // only shown: on the copy lookPut chose, the others can have parts of their own
    if (g_forceCopy >= 0) return fn();  // inside another of these (a setup that fits a part): that one goes through the copies
    const std::vector<int> c = carriedCopies(game::me(), weapon);
    if (c.size() <= 1) return fn();
    for (int i : c) {
        g_forceCopy = i;
        fn();
    }
    g_forceCopy = -1;
}

// The gun's base part: what its own slot holds (fitted first), the parent of every part and finish.
// The gun's base part: its child in the gun's own slot (the catalog's base slot, or `slot` when the catalog has none),
// the fitted one first. Only that slot: a part left straight under the gun (0.13.0's first builds put some there) is
// never taken for it.
uint32_t baseSlotOf(uint32_t weapon) {
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == weapon) return w.baseSlot;
    return 0;
}
// The gun's base part, in order: the standard one (in game, 16 Dec, the gun showed it and the slot search offered only
// its slots, with a unique variant's base part beside it marked fitted: a variant's base part has no part slots at all,
// research/weapons/MODS.md); a fitted one; any. (_INVENTORY_GET_INVENTORY_ITEM_EQUIPPED_IN_SLOT, asked here with its
// arguments guessed, crashed the game on 16 Dec: not called.)
const Part* basePartIn(const Gun& g, uint32_t slot) {
    uint32_t standard = 0;
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == g.weapon) standard = w.basePart;
    const Part* std_ = nullptr;
    const Part* fitted = nullptr;
    const Part* any = nullptr;
    for (const Part& p : g.parts) {
        if (p.depth != 0 || (slot && p.slot != slot)) continue;
        if (standard && p.item == standard && !std_) std_ = &p;
        if (p.fitted && !fitted) fitted = &p;
        if (!any) any = &p;
    }
    return std_ ? std_ : fitted ? fitted : any;
}
// The standard base part of the gun (the catalog's), if it has one in its own slot.
const Part* standardBase(const Gun& g) {
    uint32_t standard = 0, slot = 0;
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == g.weapon) standard = w.basePart, slot = w.baseSlot;
    for (const Part& p : g.parts)
        if (p.depth == 0 && p.item == standard && (!slot || p.slot == slot)) return &p;
    return nullptr;
}
const Part* basePart(const Gun& g) { return basePartIn(g, baseSlotOf(g.weapon)); }
// The unique variant the gun wears instead of its standard base part (0: none), which hides every part (gun_base.h).
uint32_t wornVariant(const Gun& g) {
    const Part* s = standardBase(g);
    if (!s) return 0;
    std::vector<gunbase::Base> held;
    for (const Part& p : g.parts)
        if (p.depth == 0 && p.slot == s->slot) held.push_back({p.item, p.fitted, weapons::isVariant(g.weapon, p.item)});
    return gunbase::wornVariant(s->item, held);
}
// Where a part counts: the gun's own slot on the gun, any other slot on the base part in use (not a part left on an
// unfitted base part or straight under the gun: those are kept by the game but not seen).
// (in game, 16 Dec: a gun's own slot can hold several parts, each with slots of its own: a fresh KZ-59 has three there,
// its magazine slot on one of them; so anything hanging from the gun's own slot counts)
bool inUse(const Gun& g, const Part& p) {
    const uint32_t bs = baseSlotOf(g.weapon);
    if (bs && p.slot == bs && p.depth == 0) return true;
    if (p.depth == 0) return !bs;
    return !bs || p.rootSlot == bs;
}
// What `slot` holds where it counts (inUse), the fitted one first.
const Part* partIn(const Gun& g, uint32_t slot) {
    const uint32_t bs = baseSlotOf(g.weapon);
    const Part* base = basePart(g);
    auto counts = [&](const Part& p) {
        if (p.slot != slot) return false;
        if (bs && slot == bs) return p.depth == 0;
        if (!base) return true;
        return p.depth == 1 && p.parent[0] == base->guid[0] && p.parent[1] == base->guid[1];
    };
    for (const Part& p : g.parts)
        if (counts(p) && p.fitted) return &p;
    for (const Part& p : g.parts)
        if (counts(p)) return &p;
    return nullptr;
}

// `item` as a child of `owner` itself (in `slot` unless 0): not deeper, so a stray copy elsewhere on the gun (booked under
// the gun or the unfitted standard base part by 0.13.0's first builds) isn't taken for it.
bool childIn(int inv, const uint64_t owner[2], uint32_t item, uint32_t slot, Found* out) {
    PartRec r;
    if (!recOf(inv, owner, &r)) return false;
    bool found = false;
    for (uint32_t i = 0; i < r.kids() && i < 256; ++i) {
        PartRec c;
        if (!childOf(inv, owner, i, &c) || c.item() != item || (slot && c.slot() != slot)) continue;
        memcpy(out->guid, c.b, 16);
        out->slot = c.slot();
        out->parentItem = r.item();
        out->worn = c.b[0x28] != 0;
        found = true;
        if (out->worn) break;  // the fitted one first, if there are two
    }
    return found;
}

// ---- A finish slot emptied (#465) ----
// A finish taken off stayed in its slot as an unfitted record: the gun kept showing it and the slot took no other. The
// record itself is deleted here, with the remove transaction weapons.cpp uses on a gun's record (by GUID). Whether the
// game takes it for a finish's GUID isn't known until it's tried, so each try is checked, and after two that did nothing
// it isn't asked again this session: the caller then swaps the gun for a fresh copy (freshCopy).
bool isFinishSlot(uint32_t weapon, uint32_t slot) {
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == weapon)
            for (uint16_t i = 0; i < w.count; ++i)
                if (kWmSlots[w.first + i].slot == slot && kWmSlots[w.first + i].finish) return true;
    return false;
}
int g_removeMisses = 0;
bool g_removeWorked = false;
double g_removeWait = 2.0;  // seconds a removal is given to land
// What a change came to, for the ones that can answer it with a fresh copy (applyPlan, applyKit). They alone let an unproven
// removal be tried (g_mayTry): one that takes more than the finish must find someone who gives the gun back.
bool g_mayTry = false;
bool g_stuck = false;    // a finish slot couldn't be emptied
bool g_damaged = false;  // a removal took the gun, or its base part
bool g_showing = false;  // the 3D Weapon Workshop only shows a part: the gun is never swapped for that, unless it's damaged
bool g_kept = false;     // the setup of a gun that didn't come back is in Saved Weapons
uint64_t g_freshGuid[2] = {};  // the last fresh copy: it stands for the ones it was given for
std::vector<std::pair<uint64_t, uint64_t>> g_freshFor;  // those, by their GUIDs
struct Trying {
    explicit Trying(bool may) : was(g_mayTry) { g_mayTry = may; }
    ~Trying() { g_mayTry = was; }
    bool was;
};
void removeByGuid(const Ped& p, const uint64_t guid[2]) {
    alignas(16) uint64_t g[4] = {guid[0], guid[1], 0, 0};
    vh::invoke<int>(0x6E7EEB7AAE3C48EAull, p, g, 0x8F86DE4Fu);  // _REMOVE_WEAPON_FROM_PED_BY_GUID(ped, GUID*, reason)
}
bool stillMe(const Ped& p) { return game::exists(p) && p == game::me(); }
// Unread: nothing can be said (a switch, a load, death): never taken for gone.
enum class Rec { There, Gone, OwnerGone, GunGone, Unread };
Rec gunState(const Ped& p, const Gun& g) {
    if (!stillMe(p)) return Rec::Unread;
    PartRec r;
    if (recOf(g.inv, g.guid, &r) && r.item() == g.weapon) return Rec::There;
    uint64_t ch[2];
    if (!characterNode(p, g.inv, ch) || !recOf(g.inv, ch, &r)) return Rec::Unread;
    return Rec::GunGone;
}
Rec partState(const Ped& p, const Gun& g, const Part& q) {
    if (const Rec s = gunState(p, g); s != Rec::There) return s;
    PartRec owner;
    if (!recOf(g.inv, q.parent, &owner)) return Rec::OwnerGone;
    for (uint32_t i = 0; i < owner.kids() && i < 256; ++i) {
        PartRec c;
        if (childOf(g.inv, q.parent, i, &c) && memcmp(c.b, q.guid, 16) == 0) return Rec::There;
    }
    return Rec::Gone;
}
// Worker fiber: `state` until it says something is gone, three frames in a row, or the time is up (then the last answer).
template <class F> Rec waitGone(double seconds, F state) {
    Rec last = Rec::There;
    int same = 0;
    for (const double until = util::now() + seconds; same < 3 && util::now() < until;) {
        WAIT(0);
        const Rec s = state();
        same = s == last ? same + 1 : 1;
        last = s;
        if (s == Rec::There || s == Rec::Unread) same = 0;
    }
    return same >= 3 || last == Rec::There ? last : Rec::Unread;
}
// Worker fiber: one finish record of gun `g` deleted. False: it's still there (fitted again if `putBack` and it was), or
// worse (g_damaged).
bool deleteFinish(const Ped& p, const Gun& g, const Part& q, bool putBack) {
    if (g_damaged || !stillMe(p)) return false;
    if (q.fitted) wardrobe::equip(g.inv, q.guid, false, 0);
    Rec s = Rec::There;
    if (g_removeWorked || (g_mayTry && g_removeMisses < 2)) {
        removeByGuid(p, q.guid);
        s = waitGone(g_removeWait, [&] { return partState(p, g, q); });
        util::log("wmods: finish %08X in slot %08X of %08X: %s", q.item, q.slot, g.weapon,
                  s == Rec::Gone ? "deleted" : s == Rec::There ? "the game kept its record" : s == Rec::GunGone ? "the whole gun went with it"
                  : s == Rec::OwnerGone ? "the gun's base part went with it" : "the inventory couldn't be read after it");
        if (s == Rec::Gone) return g_removeMisses = 0, g_removeWorked = true;
        if (s == Rec::GunGone || s == Rec::OwnerGone) {  // never again
            g_removeWorked = false, g_removeMisses = 2, g_damaged = true;
            return false;
        }
        if (s == Rec::There && ++g_removeMisses >= 2) g_removeWorked = false;  // each miss waits its time: no more of them
    }
    if (s == Rec::There) g_stuck = true;
    if (putBack && q.fitted) wardrobe::equip(g.inv, q.guid, true, q.slot);
    return false;
}

// Worker fiber. "" when the part is on the gun, fitted; else what stopped it ("inventory", "gun", "slot", "noslot", "equip",
// "finishset": a finish that couldn't be deleted is in the slot). mayClear: a finish in the slot may be deleted for this one.
std::string fitOn(const Ped& p, uint32_t weapon, uint32_t part, uint32_t slot, std::string* how, bool mayClear) {
    Gun g;
    std::string why;
    if (!readGun(p, weapon, &g, &why)) {
        util::log("wmods: fit %08X on %08X: %s", part, weapon, why == "gun" ? "the gun isn't in your inventory" : "not a story character");
        return why;
    }
    const Part* had = slot ? partIn(g, slot) : nullptr;
    const uint32_t before = had ? had->item : 0;
    // Parts and finishes hang under the gun's base part (its one child in the gun's own slot), and only there are they
    // seen on the gun; a unique variant, which replaces the base part, goes in the gun's own slot. One owner, never
    // another of the same slot type (in game, 16 Dec: parts booked under the gun itself were kept but never shown), and
    // a copy of the part anywhere else on the gun (such a stray one) isn't taken for it.
    uint32_t gunSlot = baseSlotOf(weapon);
    if (!gunSlot && slot)  // a weapon without parts of its own in the catalog: the slot asked for is its base slot if it holds one
        for (const Part& q : g.parts)
            if (q.depth == 0 && q.slot == slot) gunSlot = slot;
    const Part* base = basePartIn(g, gunSlot);
    const bool onGun = !base || (slot && slot == gunSlot);
    {  // what the gun's own slot holds, and what the game says is on (the log, for a report)
        std::string held;
        for (const Part& q : g.parts)
            if (q.depth == 0 && (!gunSlot || q.slot == gunSlot)) held += util::fmt(" %08X%s", q.item, q.fitted ? "*" : "");
        util::log("wmods: %08X: copy %d of %d (in slots%s; > this one, * equipped); its slot %08X holds%s (* marked fitted); "
                  "parts go on %08X", weapon, g.copy + 1, g.copies, g.copyText.c_str(), gunSlot, held.c_str(), base ? base->item : 0);
    }
    uint64_t owner[2] = {g.guid[0], g.guid[1]};
    if (!onGun) owner[0] = base->guid[0], owner[1] = base->guid[1];
    // Which part of the gun holds this slot: the one the game's slot search offers that is on this gun, the one that
    // can take it first (in game, 16 Dec: a fresh KZ-59's own slot held three parts, and the magazine slot was on
    // another of them than Kerosene's guess). The guess above stays only where the game offers nothing on this gun.
    if (!onGun && slot) {
        wallet::SlotOwner offers[16];
        const int n = wallet::slotOwners(p, part, slot, offers, 16);
        const Part* pick = nullptr;
        int64_t pickFits = -1;
        for (int i = 0; i < n; ++i)
            for (const Part& q : g.parts)
                if (q.guid[0] == offers[i].guid[0] && q.guid[1] == offers[i].guid[1] && offers[i].fits > pickFits)
                    pick = &q, pickFits = offers[i].fits;
        if (pick) {
            owner[0] = pick->guid[0], owner[1] = pick->guid[1];
            base = pick;
        } else if (n > 0) {
            std::string tree, offered;
            for (const Part& q : g.parts)
                tree += util::fmt(" %08X@%d=%016llX%016llX", q.item, q.depth, (unsigned long long)q.guid[0], (unsigned long long)q.guid[1]);
            for (int i = 0; i < n; ++i)
                offered += util::fmt(" %016llX%016llX(fits %lld)", (unsigned long long)offers[i].guid[0],
                                     (unsigned long long)offers[i].guid[1], (long long)offers[i].fits);
            util::log("wmods: %08X: none of the slot's owners is on this gun; offered:%s; the gun %016llX%016llX:%s", part,
                      offered.c_str(), (unsigned long long)g.guid[0], (unsigned long long)g.guid[1], tree.c_str());
        }
    }
    Found f;
    bool have = childIn(g.inv, owner, part, slot, &f);
    std::string steps = have ? "on the gun already" : "";
    int booking = 0;
    // A finish slot holds one finish: with one in it already the game takes no other (in game, 16 Dec: the add went
    // through and nothing came in), so the one there is deleted first, and put back if the new one doesn't go in.
    uint32_t cleared = 0;
    if (!have && slot && isFinishSlot(weapon, slot)) {
        bool taken = false;
        for (const Part& q : g.parts) {
            if (q.slot != slot || q.parent[0] != owner[0] || q.parent[1] != owner[1]) continue;
            if (mayClear && deleteFinish(p, g, q, true)) {
                if (q.fitted || !cleared) cleared = q.item;
                continue;
            }
            taken = true;
            break;
        }
        if (taken) {
            util::log("wmods: fit %08X on %08X: finish slot %08X holds one already (the game takes no second one)", part, weapon, slot);
            if (how) *how = "finish set";
            return "finishset";
        }
    }
    if (!have) {
        int offered = 0;
        int r = wallet::addItemTo(p, part, owner, slot, &offered);
        // Its slot full (a part in it already: 6), or the booking not taken (3): the add request, the parent and slot
        // named (Maxello1's #122), which puts it in beside the one there; the fitting below takes that one off.
        if ((r == 6 || r == 3) && slot && wallet::addItemAt(p, part, owner, slot) == 0) r = 0;
        if (r == -3 && simFit) r = simFit(part, owner, slot) ? 0 : 5;
        // A unique variant's base part is on, which takes no parts: the standard one goes back on (the variant comes
        // off, kept), and the part goes on that.
        const Part* stdBase = standardBase(g);
        if (r == 5 && !onGun && stdBase && base != stdBase) {
            wardrobe::equip(g.inv, stdBase->guid, true, gunSlot);
            wardrobe::equip(g.inv, base->guid, false, 0);
            WAIT(100);
            owner[0] = stdBase->guid[0], owner[1] = stdBase->guid[1];
            r = wallet::addItemTo(p, part, owner, slot, &offered);
            if ((r == 6 || r == 3) && slot && wallet::addItemAt(p, part, owner, slot) == 0) r = 0;
            steps = util::fmt("the unique variant %08X came off for the standard base part; ", base->item);
        }
        for (int i = 0; r == 0 && i < 20 && !have; ++i) {
            WAIT(i ? 100 : 0);
            have = childIn(g.inv, owner, part, slot, &f);
        }
        booking = r;
        steps += util::fmt("transaction %d, %d slots offered, %s %08X", r, offered, onGun ? "on the gun" : "on base part",
                           base ? base->item : 0);
        if (r == 5) steps += ": it has no slot for this part";
        if (r == -3) steps = "transaction: not in this build";
    }
    if (!have) {
        util::log("wmods: fit %08X on %08X (slot %08X, held %08X): not booked (%s)", part, weapon, slot, before, steps.c_str());
        if (how) *how = steps;
        if (cleared && !g_damaged) fitOn(p, weapon, cleared, slot, nullptr, false);  // the one it had
        return booking == 5 ? "noslot" : "slot";
    }
    bool on = f.worn;
    int r1 = -99;
    if (!on) {
        r1 = wardrobe::equip(g.inv, f.guid, true, f.slot);
        for (int i = 0; i < 10 && !on; ++i) {
            WAIT(i ? 50 : 0);
            PartRec rec;
            on = recOf(g.inv, f.guid, &rec) && rec.b[0x28] != 0;
        }
    }
    // One fitted part a slot: what the slot held before comes off, if the game left it on (it keeps it, unfitted).
    int offs = 0;
    if (on) {
        Gun now;
        if (readGun(p, weapon, &now))
            for (const Part& o : now.parts)
                if (o.slot == f.slot && (o.guid[0] != f.guid[0] || o.guid[1] != f.guid[1])) {
                    if (mayClear && isFinishSlot(weapon, slot) && inUse(now, o)) ++offs, deleteFinish(p, now, o, false);  // under another base part
                    else if (o.fitted) wardrobe::equip(g.inv, o.guid, false, 0), ++offs;
                }
    }
    util::log("wmods: fit %08X on %08X: in slot %08X (held %08X before, %d taken off), %s, equip %d, %s", part, weapon, f.slot, before,
              offs, steps.c_str(), r1, on ? "fitted" : "not fitted");
    if (Gun now; !on && cleared && !g_damaged && readGun(p, weapon, &now))  // the new one goes again, the one it had comes back
        for (const Part& q : now.parts)
            if (q.guid[0] == f.guid[0] && q.guid[1] == f.guid[1]) {
                if (deleteFinish(p, now, q, false)) fitOn(p, weapon, cleared, slot, nullptr, false);
                break;
            }
    if (how) *how = steps;
    if (on && WEAPON::HAS_PED_GOT_WEAPON(p, weapon, 0, FALSE)) WEAPON::SET_CURRENT_PED_WEAPON(p, weapon, TRUE, 0, FALSE, FALSE, 0);
    return on ? "" : "equip";
}
// 0.15.0: on every carried copy, as Customize Weapons does: the one in your hands can be any of them. In game a Duke 1922 had
// two, the unique variant went on the first and the one held stayed as it was.
std::string fit(const Ped& p, uint32_t weapon, uint32_t part, uint32_t slot, std::string* how) {
    std::string why = "gun";
    onEveryCarriedCopy(weapon, [&] {
        const std::string r = fitOn(p, weapon, part, slot, how, true);
        if (!why.empty()) why = r;  // done if it went on any
    });
    return why;
}

// Worker fiber: the gun in your hands put away and drawn again at once, so the game builds what you see from its parts
// as they are now (once at the end of a fitting, not per part).
void redraw(const Ped& p, uint32_t weapon) {
    if (!p.valid() || !weapon) return;
    Hash cur = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, &cur, 0, FALSE);  // GET_CURRENT_PED_WEAPON
    if (uint32_t(cur) != weapon) return;
    if (weapons::fallsWhenPutAway(weapon)) return;  // put away it would fall to the ground, and it shows a new part in the hand by itself
    WEAPON::SET_CURRENT_PED_WEAPON(p, 0x5595784Fu, TRUE, 0, FALSE, FALSE, 0);  // Unarmed
    WAIT(0);
    WAIT(0);
    WEAPON::SET_CURRENT_PED_WEAPON(p, weapon, TRUE, 0, FALSE, FALSE, 0);
}

// 0.15.0: the base part is the gun you see, and its other parts hang under it (gun_base.h).
void whole(const Ped& p, uint32_t weapon) {
    const WmWeapon* w = nullptr;
    for (const WmWeapon& x : kWmWeapons) if (x.weapon == weapon) w = &x;
    Gun g;
    std::string how;
    if (!w || !w->baseSlot || !readGun(p, weapon, &g)) return;
    std::vector<gunbase::Base> held;
    for (const Part& x : g.parts) if (x.depth == 0 && x.slot == w->baseSlot) held.push_back({x.item, x.fitted, false});
    if (!gunbase::missing(w->basePart, held)) return;
    const std::string r = fit(p, weapon, w->basePart, w->baseSlot, &how);
    redraw(p, weapon);
    util::log("wmods: %08X was given without its base part %08X, so it couldn't be seen: %s (%s)", weapon, w->basePart, r.empty() ? "fitted" : r.c_str(), how.c_str());
}

// Worker fiber: a fitted part taken off (it stays the gun's, in its slot, unfitted). "" done.
std::string takeOff(const Ped& p, uint32_t weapon, const uint64_t guid[2]) {
    Gun g;
    std::string why;
    if (!readGun(p, weapon, &g, &why)) return why;
    const int r = wardrobe::equip(g.inv, guid, false, 0);
    bool off = false;
    for (int i = 0; i < 10 && !off; ++i) {
        WAIT(i ? 50 : 0);
        PartRec rec;
        off = recOf(g.inv, guid, &rec) && rec.b[0x28] == 0;
    }
    util::log("wmods: take off %016llX%016llX from %08X: equip %d, %s", (unsigned long long)guid[0], (unsigned long long)guid[1],
              weapon, r, off ? "off" : "still on");
    return off ? "" : "equip";
}

// lab wtree: the parts of the gun in your hands.
std::string treeLab() {
    const Ped me = game::me();
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    Gun g;
    std::string why;
    if (!readGun(me, uint32_t(w), &g, &why)) return util::fmt("wtree %08X: %s", uint32_t(w), why.c_str());
    for (const Part& p : g.parts)
        util::log("wtree %08X: %*s%08X in slot %08X%s (under %08X)", uint32_t(w), p.depth * 2, "", p.item, p.slot, p.fitted ? " fitted" : "",
                  p.owner);
    return util::fmt("wtree %08X: %zu parts, the gun in slot %08X", uint32_t(w), g.parts.size(), g.slot);
}
// lab wpart PART [SLOT]: one part fitted on the gun in your hands, each step logged.
std::string fitLab(uint32_t part, uint32_t slot) {
    const Ped me = game::me();
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    std::string how;
    const std::string r = fit(me, uint32_t(w), part, slot, &how);
    return util::fmt("wpart %08X on %08X: %s (%s)", part, uint32_t(w), r.empty() ? "fitted" : ("stopped at " + r).c_str(), how.c_str());
}

// ============================================================================================
//  No Spread / No Recoil (Gamen0ut's pull request #242, #195 / #214; research/weapons/NOTES.md, found 2026-12-16 on
//  1.0.2.1), carried here with credit as he wrote them.
// ============================================================================================
// No Spread: the weapon's stats block is [[def + 0x28] + 0x68] (def from the item-definition lookup at RVA 0x0081790);
// +0x24 is how far each bullet strays (AccuracySpread) and +0x50 how wide the crosshair circle grows while firing
// (RecoilAccuracyMax). Both go to 0. +0x68 must stay: at 0 the circle sits at its widest.
// No Recoil: the climb is the camera following your ped's recoil state. As the camera finds it (RVA 0x17B2C40): the
// ped's entity id at +0x9C to its object (RVA 0x4F3A1D0), whose +0x1410 goes to RVA 0x50975B0; [that + 0xBB0] holds
// the held weapon's recoil states (an array at +0x10, count at +0x28). Each state's [+0] is its recoil pattern: entries
// at [+0x30] (count, word [+0x38]), 0x18 bytes each, with a list of range boxes at [+8] (count, word [+0x10]). Each shot
// draws a kick from a box, and the camera adds it for good. The boxes' ranges go to 0. A pattern can be shared with
// others' weapons of the same kind. Both write the game's own data, keep the values they replaced and put them back when
// turned off or when Kerosene unloads.
namespace {
bool g_noSpread = false, g_noRecoil = false;
double g_nextAccuracy = 0;
// Gunplay (0.13.0, from #242's research: research/weapons/NOTES.md): the held weapon's stats block scaled, field by
// field, from the values the game had: +0x24 AccuracySpread, +0x50 RecoilAccuracyMax (the circle's growth while
// firing), +0x58 RecoilRecoveryRate (how fast it closes again), +0x5C the growth per shot. No Spread is 0 % of the
// first two. Kept per block and put back as No Spread is.
constexpr int kTuneFields = 4;
constexpr uintptr_t kTuneOff[kTuneFields] = {0x24, 0x50, 0x58, 0x5C};
int g_spreadPct = 100, g_bloomPct = 100, g_bloomShotPct = 100, g_recoveryPct = 100;
std::map<uintptr_t, std::array<float, kTuneFields>> g_spreadKept;  // stats block -> the game's values of kTuneOff
bool tuned() { return g_noSpread || g_spreadPct != 100 || g_bloomPct != 100 || g_bloomShotPct != 100 || g_recoveryPct != 100; }
std::map<uintptr_t, std::array<float, 8>> g_recoilKept;  // range box -> its +0x10..+0x2C
constexpr uintptr_t kWeaponDefFn = 0x0081790, kRecoilOwnerFn = 0x50975B0, kEntityFn = 0x4F3A1D0, kRangeBoxVtbl = 0x63E5680;

#if defined(_WIN32) && defined(_MSC_VER)
bool memRead(uintptr_t a, void* out, size_t n) {
    __try { memcpy(out, reinterpret_cast<const void*>(a), n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool memWrite(uintptr_t a, const void* in, size_t n) {
    __try { memcpy(reinterpret_cast<void*>(a), in, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uintptr_t gameBase() { return getGameVersion() == KEROSENE_GAME_BUILD ? reinterpret_cast<uintptr_t>(getGameBase()) : 0; }
uintptr_t weaponDef(uint32_t h) {
    const uintptr_t b = gameBase();
    if (!b) return 0;
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kWeaponDefFn)(h); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uintptr_t recoilOwner(uintptr_t ped) {
    const uintptr_t b = gameBase();
    if (!b || ped < 0x10000) return 0;
    uint32_t id = 0;  // as the camera does (0x17B2C40): the ped's entity id at +0x9C to the object that holds its weapon state
    if (!memRead(ped + 0x9C, &id, 4) || (id & 0x3E0000) != 0x60000) return 0;
    __try {
        const uintptr_t obj = reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kEntityFn)(id);
        return obj < 0x10000 ? 0 : reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(b + kRecoilOwnerFn)(obj + 0x1410, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
#else
bool memRead(uintptr_t, void*, size_t) { return false; }
bool memWrite(uintptr_t, const void*, size_t) { return false; }
uintptr_t gameBase() { return 0; }
uintptr_t weaponDef(uint32_t) { return 0; }
uintptr_t recoilOwner(uintptr_t) { return 0; }
#endif

uintptr_t statsOf(uint32_t w) {  // the stats block of weapon w, 0 when unknown
    uintptr_t def = weaponDef(w), data = 0, stats = 0;
    if (def < 0x10000 || !memRead(def + 0x28, &data, 8) || data < 0x10000 || !memRead(data + 0x68, &stats, 8) || stats < 0x10000) return 0;
    return stats;
}
// The held weapon's block as the settings want it (written each time: the sliders move).
void spreadOff(uint32_t w) {
    const uintptr_t s = statsOf(w);
    if (!s) return;
    auto it = g_spreadKept.find(s);
    if (it == g_spreadKept.end()) {
        std::array<float, kTuneFields> was{};
        for (int i = 0; i < kTuneFields; ++i)
            if (!memRead(s + kTuneOff[i], &was[i], 4)) return;
        it = g_spreadKept.emplace(s, was).first;
    }
    const float f[kTuneFields] = {g_noSpread ? 0.f : g_spreadPct / 100.f, g_noSpread ? 0.f : g_bloomPct / 100.f,
                                  g_recoveryPct / 100.f, g_bloomShotPct / 100.f};
    for (int i = 0; i < kTuneFields; ++i) {
        const float v = it->second[i] * f[i];
        memWrite(s + kTuneOff[i], &v, 4);
    }
}
void patternOff(uintptr_t base, uintptr_t pattern) {  // zeroes the range boxes of one recoil pattern, keeping what was there
    uintptr_t entries = 0;
    uint16_t n = 0;
    if (pattern < 0x10000 || !memRead(pattern + 0x30, &entries, 8) || entries < 0x10000 || !memRead(pattern + 0x38, &n, 2)) return;
    for (uint16_t i = 0; i < n && i < 16; ++i) {
        uintptr_t list = 0;
        uint16_t m = 0;
        if (!memRead(entries + i * 0x18 + 8, &list, 8) || list < 0x10000 || !memRead(entries + i * 0x18 + 0x10, &m, 2)) continue;
        for (uint16_t j = 0; j < m && j < 16; ++j) {
            uintptr_t box = 0, vt = 0;
            if (!memRead(list + j * 8, &box, 8) || box < 0x10000 || g_recoilKept.count(box)) continue;
            if (!memRead(box, &vt, 8) || vt != base + kRangeBoxVtbl) continue;  // only the range boxes this was found on
            std::array<float, 8> was{};
            if (!memRead(box + 0x10, was.data(), sizeof was)) continue;
            const std::array<float, 8> zero{};
            if (memWrite(box + 0x10, zero.data(), sizeof zero)) g_recoilKept[box] = was;
        }
    }
}
void recoilOff(const Ped& p) {  // owner+0xBB0: the held weapon's recoil states (+0x10 an array, +0x28 how many)
    const uintptr_t base = gameBase();
    const uintptr_t owner = recoilOwner(uintptr_t(metaped::pedObject(p)));
    uintptr_t holder = 0;
    uint32_t count = 0;
    if (!base || owner < 0x10000 || !memRead(owner + 0xBB0, &holder, 8) || holder < 0x10000 || !memRead(holder + 0x28, &count, 4)) return;
    for (uint32_t k = 0; k < count && k < 8; ++k) {
        uintptr_t state = 0, pattern = 0;
        if (memRead(holder + 0x10 + k * 8, &state, 8) && state > 0x10000 && memRead(state, &pattern, 8)) patternOff(base, pattern);
    }
}
void spreadBack() {
    for (auto& [s, was] : g_spreadKept)
        for (int i = 0; i < kTuneFields; ++i) memWrite(s + kTuneOff[i], &was[i], 4);
    g_spreadKept.clear();
}
void recoilBack() {
    for (auto& [box, was] : g_recoilKept) memWrite(box + 0x10, was.data(), sizeof was);
    g_recoilKept.clear();
}
uint32_t held(const Ped& p) {
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    return uint32_t(w);
}
}  // namespace

bool own(uint32_t weapon, int stat, float* out) {
    const int field = stat == 1 ? 0 : stat == 2 ? 1 : stat == 4 ? 2 : -1;  // the spread, the bloom, its recovery
    if (field < 0 || g_spreadKept.empty()) return false;
    const auto at = g_spreadKept.find(statsOf(weapon));
    return at != g_spreadKept.end() && (*out = at->second[field], true);
}
bool* noSpread() { return &g_noSpread; }
bool* noRecoil() { return &g_noRecoil; }
int* tunePct(int which) { return which == 0 ? &g_spreadPct : which == 1 ? &g_bloomPct : which == 2 ? &g_bloomShotPct : &g_recoveryPct; }
void tick(double now) {
    if (tuned()) undo::playerTunes(true);  // addons' own go first, so what's kept here is the game's
    else spreadBack(), undo::playerTunes(false);
    if (!g_noRecoil && !g_recoilKept.empty()) recoilBack();
    if ((!tuned() && !g_noRecoil) || now < g_nextAccuracy) return;
    g_nextAccuracy = now + 0.25;
    const Ped p = game::me();
    if (!p.valid()) return;
    const uint32_t w = held(p);
    if (!w || w == 0x5595784Fu) return;  // Unarmed
    if (tuned()) spreadOff(w);
    if (g_noRecoil) recoilOff(p);
}
void shutdown() {
    spreadBack();
    recoilBack();
}
void gunplayRows(ui::Menu& m) {
    m.toggle("No Spread", &g_noSpread, "Bullets go exactly where the crosshair points, and it stays tight while you "
             "fire. Off restores the game's values. Enemies with the same gun get it too. By Gamen0ut (PR #242).")
        .markNew("0.13.0");
    m.toggle("No Recoil", &g_noRecoil, "Your aim doesn't climb as you fire. It changes that weapon type's recoil, so "
             "others using it have none too. By Gamen0ut (PR #242).")
        .markNew("0.13.0");
    m.integer("Spread", &g_spreadPct, 0, 300, 5, "%d%%", "How wide your shots scatter, as a share of the game's "
              "value (100%). No Spread overrides this. Enemies with the same gun get it too.")
        .markNew("0.13.0");
    m.integer("Bloom While Firing", &g_bloomPct, 0, 300, 5, "%d%%", "How far the crosshair opens up while you keep "
              "firing (100% is the game's). No Spread overrides this. Enemies with the same gun get it too.")
        .markNew("0.13.0");
    m.integer("Bloom per Shot", &g_bloomShotPct, 0, 300, 5, "%d%%", "How much each shot opens the circle (100% is the game's). "
              "Enemies with the same gun get it too.")
        .markNew("0.13.0");
    m.integer("Bloom Recovery", &g_recoveryPct, 0, 500, 10, "%d%%", "How fast the circle closes again once you stop (100% is "
              "the game's; higher is faster). Enemies with the same gun get it too.")
        .markNew("0.13.0");
    m.action("Reset Gunplay", "Spread, bloom and recovery back to the game's values (100%).", [] {
        g_spreadPct = g_bloomPct = g_bloomShotPct = g_recoveryPct = 100;
        util::notify("Gunplay back to the game's values");
    });
}

// ============================================================================================
//  Weapons > Customize Weapons
// ============================================================================================
namespace {
const WmWeapon* findGun(uint32_t w) {
    for (const WmWeapon& g : kWmWeapons)
        if (g.weapon == w) return &g;
    return nullptr;
}
std::string kindPart(uint16_t k, bool region) {  // "Primary Frame|Color": region or aspect
    const std::string s = kWmKinds[k];
    const size_t bar = s.find('|');
    return region ? s.substr(0, bar) : s.substr(bar + 1);
}
std::string partName(const WmPart& p, int n) {
    if (*p.name) return i18n::nameHash("weapon_part", p.hash, p.name);
    return util::fmt(i18n::tr("Option %d").c_str(), n);
}
std::string finishName(const WmFinish& f, int n, const std::string& aspect) {
    if (*f.name) return i18n::nameHash("weapon_part", f.hash, f.name);
    // an unnamed color: its number, and the nearest basic color to its real RGB (kWmFinishTones; Kerosene's word)
    const auto it = std::lower_bound(std::begin(kWmFinishTones), std::end(kWmFinishTones), f.hash,
                                     [](const WmTone& t, uint32_t h) { return t.hash < h; });
    if (it != std::end(kWmFinishTones) && it->hash == f.hash)
        return util::fmt("%s %d: %s", i18n::tr(aspect).c_str(), n, i18n::tr(kWmTones[it->tone]).c_str());
    return util::fmt("%s %d", i18n::tr(aspect).c_str(), n);
}
using Plan = std::vector<std::pair<int, uint32_t>>;  // slot index (kWmSlots) -> part, 0 off

// ---- The metal coatings on Polymer Furniture ----
// The game sells its platings and treatments for the metal regions only; polymer has a palette of colors and five coats of its
// own. The metal ones are on polymer's Coating list too: the metal region's own item where the game's slot search offers the
// polymer slot for it, else the polymer color nearest to it with the coat that shines alike, both the game's own polymer items.
bool polymerCoat(const WmSlot& s) {
    return s.finish && s.palette < 0 && kindPart(s.kind, false) == "Coating" && kindPart(s.kind, true).rfind("Polymer Furniture", 0) == 0;
}
const std::vector<const WmPalette*>& metalPalettes() {  // one a metal region, the same coatings in the same order; Primary Frame first
    static const std::vector<const WmPalette*> all = [] {
        std::vector<const WmPalette*> v;
        for (const char* r : {"Primary Frame", "Secondary Parts", "Accent Metal", "Details"})
            for (const WmSlot& s : kWmSlots)
                if (s.palette >= 0 && kindPart(s.kind, false) == "Coating" && kindPart(s.kind, true) == r) {
                    v.push_back(&kWmPalettes[s.palette]);
                    break;
                }
        return v;
    }();
    return all;
}
int metalIndex(uint32_t hash) {  // which coating it is, -1: none of them
    for (const WmPalette* pl : metalPalettes())
        for (uint16_t i = 0; hash && i < pl->count; ++i)
            if (kWmFinishes[pl->first + i].hash == hash) return int(i);
    return -1;
}
const char* toneOf(uint32_t hash) {
    const auto it = std::lower_bound(std::begin(kWmFinishTones), std::end(kWmFinishTones), hash,
                                     [](const WmTone& t, uint32_t h) { return t.hash < h; });
    return it != std::end(kWmFinishTones) && it->hash == hash ? kWmTones[it->tone] : "";
}
struct Alike { int colorSlot = -1; uint32_t color = 0, coat = 0; };
// The polymer color and coat that come nearest to metal coating INDEX, for the polymer Coating slot SI of gun G.
bool alikeOf(const WmWeapon& g, int si, int index, Alike* out) {
    static const struct { const char* name; const char* tone; int first; bool metal; } kLike[] = {
        {"Gold Plating", "Gold", 0, true}, {"Brass Plating", "Gold", 3, true}, {"Titanium Nitride", "Gold", 4, true},
        {"Bronze Plating", "Bronze", 0, true}, {"Copper Plating", "Copper", 0, true}, {"Stainless Steel", "Silver", 0, true},
        {"Chrome Plating", "Silver", 5, true}, {"Nickel Boron", "Silver", 6, true}, {"Bluing", "Navy", 0, true},
        {"Iridescent", "Purple", 0, true}, {"Black Oxide", "Black", 0, false}, {"Teclak", "Black", 1, false},
        {"Browning", "Dark Brown", 0, false}, {"Hard Anodized", "Dark Gray", 0, false}, {"Oxalate", "Gray", 0, false},
        {"Glydon", "Charcoal", 0, false}};
    const std::vector<const WmPalette*>& metals = metalPalettes();
    if (metals.empty() || index < 0 || index >= metals[0]->count) return false;
    const WmFinish& f = kWmFinishes[metals[0]->first + index];
    const std::string name = f.name;
    const bool polished = name.find("(Polished)") != std::string::npos, satin = name.find("(Satin)") != std::string::npos;
    std::string tone = toneOf(f.hash), coat = "Coatrez Gloss";
    int nth = 0, nthCoat = 0;
    if (!name.empty()) {
        tone.clear();
        for (const auto& l : kLike) {
            if (name.rfind(l.name, 0) != 0) continue;
            tone = l.tone;
            nth = l.first + (l.metal ? polished ? 0 : satin ? 1 : 2 : 0);
            coat = l.metal ? "Coatrez Metallic" : name.find("(Gloss)") != std::string::npos ? "Coatrez Gloss" : "Coatrez Matte";
            nthCoat = l.metal && polished ? 1 : 0;
            if (name.find("Titanium") == 0 || name.find("Chrome") == 0 || name.find("Nickel") == 0) nth = l.first;
        }
    }
    if (tone.empty()) return false;
    *out = Alike{};
    std::vector<uint32_t> colors, coats;
    const std::string region = kindPart(kWmSlots[si].kind, true);
    for (uint16_t i = 0; i < g.count; ++i) {
        const WmSlot& s = kWmSlots[g.first + i];
        if (s.palette < 0 || !s.finish || kindPart(s.kind, true) != region || kindPart(s.kind, false) != "Color") continue;
        out->colorSlot = g.first + i;
        for (uint16_t k = 0; k < kWmPalettes[s.palette].count; ++k)
            if (const uint32_t h = kWmFinishes[kWmPalettes[s.palette].first + k].hash; tone == toneOf(h)) colors.push_back(h);
    }
    for (uint16_t k = 0; k < kWmSlots[si].count; ++k)
        if (coat == kWmParts[kWmSlots[si].first + k].name) coats.push_back(kWmParts[kWmSlots[si].first + k].hash);
    if (colors.empty() || coats.empty()) return false;
    out->color = colors[size_t(nth) % colors.size()];
    out->coat = coats[size_t(nthCoat) % coats.size()];
    return true;
}

// One slot's choices: the part hashes (0: none fitted) and their names.
struct Choices { std::vector<uint32_t> hash; std::vector<std::string> name; std::vector<const WmPart*> part; bool optional = false; };
Choices choicesOf(const WmSlot& s) {
    Choices c;
    if (s.palette >= 0) {
        const WmPalette& pl = kWmPalettes[s.palette];
        const std::string aspect = kindPart(s.kind, false);
        c.optional = true;
        c.hash.push_back(0), c.name.push_back(i18n::tr("Game's Own")), c.part.push_back(nullptr);
        for (uint16_t i = 0; i < pl.count; ++i) {
            const WmFinish& f = kWmFinishes[pl.first + i];
            c.hash.push_back(f.hash), c.name.push_back(finishName(f, i + 1, aspect)), c.part.push_back(nullptr);
        }
        return c;
    }
    bool anyDefault = false;
    for (uint16_t i = 0; i < s.count; ++i) anyDefault |= (kWmParts[s.first + i].flags & 1) != 0;
    c.optional = !anyDefault || s.finish;
    if (c.optional) c.hash.push_back(0), c.name.push_back(i18n::tr(s.finish ? "Game's Own" : "None")), c.part.push_back(nullptr);
    for (uint16_t i = 0; i < s.count; ++i) {
        const WmPart& p = kWmParts[s.first + i];
        c.hash.push_back(p.hash), c.name.push_back(partName(p, i + 1)), c.part.push_back(&p);
    }
    if (polymerCoat(s) && !metalPalettes().empty()) {
        const WmPalette& pl = *metalPalettes()[0];
        for (uint16_t i = 0; i < pl.count; ++i) {
            const WmFinish& f = kWmFinishes[pl.first + i];
            bool own = false;  // Coatrez is polymer's own too
            for (uint16_t k = 0; k < s.count; ++k) own |= *f.name && !strcmp(kWmParts[s.first + k].name, f.name);
            if (!own) c.hash.push_back(f.hash), c.name.push_back(finishName(f, i + 1, "Coating")), c.part.push_back(nullptr);
        }
    }
    return c;
}
const WmPart* catalogPart(const WmWeapon& g, uint32_t hash) {
    for (uint16_t i = 0; i < g.count; ++i) {
        const WmSlot& s = kWmSlots[g.first + i];
        for (uint16_t k = 0; s.palette < 0 && k < s.count; ++k)
            if (kWmParts[s.first + k].hash == hash) return &kWmParts[s.first + k];
    }
    return nullptr;
}
struct Totals { int handling = 0, accuracy = 0, range = 0; };
Totals totalsOf(const WmWeapon& g, const Gun& gun) {
    Totals t;
    for (const Part& p : gun.parts)
        if (p.fitted && inUse(gun, p))
            if (const WmPart* c = catalogPart(g, p.item)) t.handling += c->handling, t.accuracy += c->accuracy, t.range += c->range;
    return t;
}
std::string statText(int h, int a, int r) {
    std::string s;
    auto add = [&](const char* n, int v) {
        if (v) s += (s.empty() ? "" : ", ") + util::fmt("%s %+d", i18n::tr(n).c_str(), v);
    };
    add("Handling", h), add("Accuracy", a), add("Range", r);
    return s;
}
std::string needText(uint16_t bits) {
    std::string s;
    for (int b = 0; b < 12; ++b)
        if (bits & (1 << b)) s += (s.empty() ? "" : ", ") + i18n::tr(kWmNeeds[b]);
    return s;
}

int g_menu = -1, g_gunMenu = -1, g_finishMenu = -1, g_regionMenu = -1, g_setupsMenu = -1, g_allMenu = -1, g_buildsMenu = -1, g_aboutMenu = -1;
uint32_t g_weapon = 0;  // the gun the pages show
std::string g_region;   // the finish region page shows
std::map<uint32_t, int> g_pick;  // slot -> the list's choice
Gun g_gun;                       // read when the gun's pages are built
bool g_owned = false;
std::string g_whyNot;

void readNow() {
    g_owned = readGun(game::me(), g_weapon, &g_gun, &g_whyNot);
}
// The 3D Weapon Workshop: the selected list's choice is on the gun before you choose it. kept: what the gun has for real.
struct LookRow { uint32_t key = 0; std::string focus; std::function<Plan(int)> plan; };  // key: its list's place in g_pick
struct Look {
    bool on = false, ending = false, job = false;
    uint32_t weapon = 0;
    Ped me;  // whose gun it is
    Kit kept, first;
    Plan want, shown;  // besides `kept`: asked for, and on the gun
    int menu = -1, index = -1;
    uint32_t key = 0;
    double again = 0.;
    uint32_t who = 0;             // the character it is
    uint64_t copy[2] = {0, 0};    // the copy of the gun the part is shown on
    std::vector<std::pair<uint32_t, uint32_t>> loose;  // the finishes taken off but still in their slots before anything was shown
    std::vector<std::pair<std::pair<uint64_t, uint64_t>, Kit>> firsts;  // each carried copy (its GUID) when the workshop opened
};
Look g_look;
// A gun that still has a part it was only shown, for when its character is played (or after a reload).
// copy: which one of its copies (all 0: not known)
struct Owed { Kit kit; uint32_t who = 0; int slot = -1, tries = 0; double at = 0.; bool job = false; uint64_t copy[2] = {0, 0}; };
Owed g_owed;
std::vector<Kit> g_unkept;  // setups Saved Weapons had no free slot for: in it as soon as there is one
double g_unkeptAt = 0.;
std::map<int, std::map<int, LookRow>> g_lookRows;  // page -> row
uint32_t g_lookSavedWho = 0;
uint64_t g_lookSavedCopy[2] = {0, 0};
std::string g_lookSaved;                           // what state.ini has for a reload in the middle of it

std::vector<uint32_t> heldIn(uint32_t slot) {  // what the slot holds; in the workshop what it holds for real
    std::vector<uint32_t> v;
    if (g_look.on && g_look.weapon == g_weapon) {
        for (const auto& [s, part] : g_look.kept.slots)
            if (s == slot && part) v.push_back(part);
        return v;
    }
    if (g_owned)
        for (const Part& p : g_gun.parts)
            if (p.slot == slot && p.fitted && inUse(g_gun, p)) v.push_back(p.item);
    return v;
}
// The choice a slot's list starts on: what it holds now.
int currentChoice(const WmSlot& s, const Choices& c) {
    const std::vector<uint32_t> held = heldIn(s.slot);
    if (const WmWeapon* g = polymerCoat(s) && !held.empty() ? findGun(g_weapon) : nullptr) {
        // a metal coating on polymer: that item itself, or the color and coat that stand for it
        const int real = metalIndex(held[0]);
        for (size_t i = 0; i < c.hash.size(); ++i) {
            const int index = c.part[i] || !c.hash[i] ? -1 : metalIndex(c.hash[i]);
            Alike a;
            if (index < 0) continue;
            if (index == real) return int(i);
            if (!alikeOf(*g, int(&s - kWmSlots), index, &a) || a.coat != held[0]) continue;
            const std::vector<uint32_t> color = heldIn(kWmSlots[a.colorSlot].slot);
            if (!color.empty() && color[0] == a.color) return int(i);
        }
    }
    for (uint32_t h : held)
        for (size_t i = 0; i < c.hash.size(); ++i)
            if (c.hash[i] == h) return int(i);
    if (!c.optional)
        for (size_t i = 0; i < c.part.size(); ++i)
            if (c.part[i] && (c.part[i]->flags & 1)) return int(i);
    return 0;
}

// Worker fiber: one slot set to `hash` (0: what it holds taken off), the parts it needs fitted first. "" done.
std::string setSlotOn(uint32_t weapon, const WmSlot& s, uint32_t hash, std::string* note) {
    const Ped me = game::me();
    const WmWeapon* g = findGun(weapon);
    Gun gun;
    std::string why;
    if (!g || !readGun(me, weapon, &gun, &why)) return why.empty() ? "gun" : why;
    if (!hash && s.finish) {  // every record in the slot, an unfitted one too: it would still show and keep the slot (#465)
        bool kept = false;
        for (const Part& p : gun.parts)
            if (p.slot == s.slot && inUse(gun, p) && !deleteFinish(me, gun, p, false)) kept = true;
        return kept ? "finishkept" : "";
    }
    if (!hash) {
        for (const Part& p : gun.parts)
            if (p.slot == s.slot && p.fitted && inUse(gun, p)) return takeOff(me, weapon, p.guid);
        return "";
    }
    for (const Part& p : gun.parts)
        if (p.slot == s.slot && p.fitted && p.item == hash && inUse(gun, p)) return "";  // on already
    if (const WmPart* want = catalogPart(*g, hash); want && want->needs) {
        uint16_t have = 0;
        for (const Part& p : gun.parts)
            if (p.fitted && inUse(gun, p))
                if (const WmPart* c = catalogPart(*g, p.item)) have |= c->gives;
        for (int b = 0; b < 12; ++b) {
            if (!(want->needs & (1 << b)) || (have & (1 << b))) continue;
            for (uint16_t i = 0; i < g->count; ++i) {  // the first part that gives it, in its slot
                const WmSlot& o = kWmSlots[g->first + i];
                for (uint16_t k = 0; o.palette < 0 && k < o.count; ++k)
                    if (kWmParts[o.first + k].gives & (1 << b)) {
                        const std::string r = fit(me, weapon, kWmParts[o.first + k].hash, o.slot);
                        if (note && r.empty()) *note += (note->empty() ? "" : ", ") + partName(kWmParts[o.first + k], k + 1);
                        have |= kWmParts[o.first + k].gives;
                        i = g->count;
                        break;
                    }
            }
        }
    }
    return fit(me, weapon, hash, s.slot);
}
// The same, and with a part on, the gun's standard base part back on when it wears a unique variant (*cameOff), which has
// no slots and hides the part (0.15.0, #413). The variant stays yours: Unique Variants puts it on again.
std::string setSlot(uint32_t weapon, const WmSlot& s, uint32_t hash, std::string* note, uint32_t* cameOff = nullptr) {
    const std::string r = setSlotOn(weapon, s, hash, note);
    if (!hash || !r.empty()) return r;
    Gun gun;
    if (!readGun(game::me(), weapon, &gun)) return r;
    const uint32_t v = wornVariant(gun);
    if (!v) return r;
    const Part* base = standardBase(gun);
    const std::string b = fit(game::me(), weapon, base->item, base->slot);
    util::log("wmods: %08X wore the unique variant %08X, which hides its parts: the standard base part %08X %s", weapon, v,
              base->item, b.empty() ? "is on again" : "didn't go on");
    if (b.empty() && cameOff) *cameOff = v;
    return b;
}
std::string stopText(const std::string& r) {
    if (r == "inventory") return i18n::tr("only Jason and Lucia keep weapon parts");
    if (r == "gun") return i18n::tr("you don't own that weapon");
    if (r == "slot") return i18n::tr("the game didn't take the part (the log says why)");
    if (r == "noslot") return i18n::tr("this weapon, as it is now, has no slot for it (a unique variant can have its own parts)");
    if (r == "finishset") return i18n::tr("this finish slot is set already and can't be changed here");
    if (r == "finishkept") return i18n::tr("the old finish didn't come off");
    if (r == "lost" && !g_kept) return i18n::tr("the gun was taken and didn't come back: Give Weapons has it");
    if (r == "lost") return i18n::tr("the gun was taken and didn't come back: Give Weapons has it, Saved Weapons its setup");
    if (r == "unsure") return i18n::tr("stopped: the game was busy, or you changed character. Check the gun; its setup is in Saved Weapons");
    if (r == "switched") return i18n::tr("stopped: you aren't the same character anymore");
    return i18n::tr("the game took the part but didn't fit it (the log says why)");
}
int applyKitAll(const Ped& p, const Kit& k, int* failedOut);
int keepSetup(const Kit& k);
void dropKept(int slot, const Kit& k);
// Worker fiber: every carried copy of the gun swapped for one fresh one set up as `want`: a fresh gun's finish slots are
// empty. Nothing else you carry is ever replaced for it, and its setup is in Saved Weapons while it's away. 1 done, as far as
// it went (*no: parts that didn't go on; *given: it is a fresh one), 0 the gun is as it was, -1 it isn't on you anymore, -2
// that couldn't be told (for both `want` stays in Saved Weapons). *slot: where that is after a 1, for dropKept once all is on it.
int freshCopy(const Ped& me, uint32_t weapon, const Kit& want, bool hands, int* no, bool* given, int* slot) {
    *no = 0, *given = false, *slot = -1;
    const bool damaged = g_damaged;
    Trying off(false);  // a fresh gun is never tried on
    if (!stillMe(me)) {
        if (damaged) keepSetup(want);
        return damaged ? -2 : 0;
    }
    if (!damaged && (undo::wheelLent(weapon) || !weapons::onPed(me, weapon))) return 0;  // an addon's, or put away: not ours to swap
    std::vector<Gun> old;
    size_t all = 0;
    onEveryCarriedCopy(weapon, [&] {
        Gun g;
        if (readGun(me, weapon, &g) && lockerSlot(g.slot)) old.push_back(g), all = size_t(g.copies);
    });
    // One kept elsewhere stays, and the game may give none while it does.
    if (!damaged && (old.empty() || all != old.size())) return 0;
    // The one marked equipped goes last, and only when the others went: with one left over the game may give none.
    std::stable_partition(old.begin(), old.end(), [](const Gun& g) {
        PartRec r;
        return !(recOf(g.inv, g.guid, &r) && r.b[0x28]);
    });
    util::log("wmods: %08X: a fresh copy for its finishes, for %zu carried; its setup: %s", weapon, old.size(), encodeKit(want).c_str());
    const int kept = keepSetup(want);
    if (!g_kept && !damaged) {
        util::log("wmods: %08X: no Saved Weapons slot free for its setup: not swapped", weapon);
        return 0;
    }
    for (const Gun& g : old) {
        if (!stillMe(me)) break;
        removeByGuid(me, g.guid);
        if (waitGone(g_removeWait * 1.5, [&] { return gunState(me, g); }) != Rec::GunGone) break;
    }
    size_t left = 0, unread = 0;
    const auto count = [&] {  // read again: one can have gone late
        left = unread = 0;
        for (const Gun& g : old) {
            const Rec s = gunState(me, g);
            left += s == Rec::There, unread += s == Rec::Unread;
        }
    };
    count();
    for (const double until = util::now() + g_removeWait * 2; unread && util::now() < until; count()) WAIT(100);
    util::log("wmods: %08X: %zu of %zu still there, %zu couldn't be read", weapon, left, old.size(), unread);
    if (unread || !stillMe(me)) return -2;
    if (left == old.size() && !damaged) return dropKept(kept, want), 0;
    WAIT(300);  // the body follows its record
    bool on = left && weapons::onPed(me, weapon);
    for (int k = 0; k < 6 && !on && stillMe(me); ++k) {
        if (k) WAIT(300);  // its place on the body can come free after its record
        weapons::giveFor(me, weapon, false, false);
        Gun g;
        on = *given = weapons::onPed(me, weapon) && readGun(me, weapon, &g) && lockerSlot(g.slot);
        if (!on) continue;
        std::vector<std::pair<uint64_t, uint64_t>> stood;
        for (const Gun& o : old) {
            if (gunState(me, o) == Rec::There) continue;
            stood.push_back({o.guid[0], o.guid[1]});
            if (o.guid[0] == g_freshGuid[0] && o.guid[1] == g_freshGuid[1]) stood.insert(stood.end(), g_freshFor.begin(), g_freshFor.end());  // a fresh one itself: for the ones before it too
        }
        g_freshGuid[0] = g.guid[0], g_freshGuid[1] = g.guid[1], g_freshFor = stood;
    }
    if (!stillMe(me)) return -2;
    if (!on) {
        util::log("wmods: %08X: the fresh copy didn't come", weapon);
        return -1;
    }
    if (*given && !left) g_damaged = false;
    applyKitAll(me, want, no);
    if (!stillMe(me)) return -2;
    *slot = kept;
    if (hands && WEAPON::HAS_PED_GOT_WEAPON(me, weapon, 0, FALSE)) WEAPON::SET_CURRENT_PED_WEAPON(me, weapon, TRUE, 0, FALSE, FALSE, 0);
    return 1;
}
// What a plan (slot index -> part, 0 off) came to: slots set and not, why the last one wasn't, the parts another needed,
// the unique variant that came off, and whether the gun is a fresh copy now (missing: its other parts that didn't go back).
// plan: what was asked for, a metal coating on polymer as the items it came to.
struct Outcome { int ok = 0, no = 0, missing = 0; bool fresh = false; std::string why = "gun", note; uint32_t cameOff = 0; Plan plan; };

// The metal region's item for coating INDEX that the game itself would put in polymer slot SLOT, 0: none. The slot search only
// asks; nothing is booked. The answer is the same for every coating, so it's asked once a slot.
std::map<uint32_t, int> g_metalRegion;                // polymer slot -> the metal region whose items go in it
std::set<std::pair<uint32_t, uint32_t>> g_metalNo;    // gun, polymer slot: offered, but the item didn't go on
uint32_t metalOnPolymer(const Ped& p, uint32_t weapon, uint32_t slot, int index) {
    if (g_metalNo.count({weapon, slot})) return 0;
    const std::vector<const WmPalette*>& metals = metalPalettes();
    auto it = g_metalRegion.find(slot);
    if (it == g_metalRegion.end()) {
        int region = -1;
        for (size_t r = 0; r < metals.size() && region < 0; ++r) {
            wallet::SlotOwner offers[16];
            if (wallet::slotOwners(p, kWmFinishes[metals[r]->first + index].hash, slot, offers, 16) > 0) region = int(r);
        }
        static std::set<uint32_t> s_said;
        if (region >= 0 || s_said.insert(slot).second)
            util::log("wmods: metal coatings in polymer slot %08X: %s", slot, region >= 0 ? "the game takes them" : "not offered by the game, its nearest color and coat instead");
        if (region < 0) return 0;  // not kept: a gun with its slot taken, or a unique variant on it, can say no for now
        it = g_metalRegion.emplace(slot, region).first;
    }
    return kWmFinishes[metals[size_t(it->second)]->first + index].hash;
}
// The metal items of PLAN that aren't on the gun after all: from now on the nearest color and coat for them. True: there are.
bool metalRefused(const Ped& p, uint32_t weapon, const Plan& plan) {
    Kit now;
    bool any = false;
    for (const auto& [si, h] : plan) {
        if (!polymerCoat(kWmSlots[si]) || metalIndex(h) < 0 || (now.slots.empty() && !readKit(p, weapon, &now))) continue;
        const uint32_t slot = kWmSlots[si].slot, part = h;
        if (std::any_of(now.slots.begin(), now.slots.end(), [&](const auto& e) { return e.first == slot && e.second == part; })) continue;
        any |= g_metalNo.insert({weapon, slot}).second;
    }
    return any;
}
// A plan with every metal coating on polymer as the items that go on for it. Taking one off takes its color off with it.
Plan polymerPlan(const Ped& p, uint32_t weapon, const Plan& plan) {
    const WmWeapon* g = findGun(weapon);
    Plan out, more;
    std::set<int> replaced;
    for (const auto& [si, h] : plan) {
        const int index = polymerCoat(kWmSlots[si]) ? metalIndex(h) : -1;
        Alike a;
        if (g && index >= 0) {
            if (const uint32_t real = metalOnPolymer(p, weapon, kWmSlots[si].slot, index)) {
                out.push_back({si, real});
            } else if (alikeOf(*g, si, index, &a)) {
                more.push_back({a.colorSlot, a.color}), more.push_back({si, a.coat});
                replaced.insert(a.colorSlot);
            } else {
                out.push_back({si, h});
            }
            continue;
        }
        out.push_back({si, h});
        Kit now;
        if (!g || h || !polymerCoat(kWmSlots[si]) || !readKit(p, weapon, &now)) continue;
        const auto holds = [&](uint32_t slot, uint32_t part) {
            return std::find(now.slots.begin(), now.slots.end(), std::make_pair(slot, part)) != now.slots.end();
        };
        for (int i = 0; i < metalPalettes()[0]->count; ++i)
            if (alikeOf(*g, si, i, &a) && holds(kWmSlots[si].slot, a.coat) && holds(kWmSlots[a.colorSlot].slot, a.color) &&
                std::none_of(plan.begin(), plan.end(), [&](const auto& e) { return e.first == a.colorSlot; })) {
                more.push_back({a.colorSlot, 0});
                break;
            }
    }
    out.erase(std::remove_if(out.begin(), out.end(), [&](const auto& e) { return replaced.count(e.first) > 0; }), out.end());
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
// Worker fiber. On every carried copy; when a copy's finish slot can't be emptied, on a fresh copy of the gun.
Outcome applyOnce(uint32_t weapon, const Plan& asked) {
    const Ped me = game::me();
    Outcome o;
    o.plan = polymerPlan(me, weapon, asked);
    const Plan& plan = o.plan;
    Kit before;
    const bool hands = weapons::inHand(me) == weapon;
    const bool safe = readKit(me, weapon, &before) && weapons::onPed(me, weapon) && !undo::wheelLent(weapon);
    Trying trying(safe);
    g_stuck = g_damaged = false;
    // The first finish slot that can't be emptied ends it: all of it goes on a fresh copy. The rest is done here if there's none.
    size_t at = 0;
    const auto run = [&](bool stop) {
        for (; at < plan.size(); ++at) {
            const WmSlot& s = kWmSlots[plan[at].first];
            const uint32_t part = plan[at].second;
            const auto ended = [&] { return g_damaged || (stop && g_stuck); };
            bool any = false;
            onEveryCarriedCopy(weapon, [&] {
                if (ended()) return;
                const std::string r = stillMe(me) ? setSlot(weapon, s, part, &o.note, &o.cameOff) : "switched";
                if (r.empty()) any = true;
                else if (r != "gun" || o.why.empty()) o.why = r;
            });
            if (ended()) return;
            (any ? o.ok : o.no) += 1;
            WAIT(0);
        }
    };
    run(safe);
    if (!safe || !(g_stuck || g_damaged)) return o;
    Kit want = before;
    bool partOn = false;
    for (const auto& [si, h] : plan) {
        partOn |= h != 0;
        for (auto& [slot, part] : want.slots)
            if (slot == kWmSlots[si].slot) part = h;
    }
    const WmWeapon* w = findGun(weapon);
    const uint32_t hides = w && partOn && weapons::isVariant(weapon, want.base) ? want.base : 0;
    if (hides) want.base = w->basePart;
    int no = 0, kept = -1;
    const int r = freshCopy(me, weapon, want, hands, &no, &o.fresh, &kept);
    if (r == 0) {
        Trying off(false);
        run(false);
        return o;
    }
    if (r < 0) {
        o.ok = 0, o.no = int(plan.size()), o.why = r == -1 ? "lost" : "unsure";
        return o;
    }
    if (hides) o.cameOff = hides;
    Kit now;
    readKit(me, weapon, &now);
    o.ok = o.no = 0;
    for (const auto& [slot, part] : want.slots) {
        bool on = false, asked = false;
        for (const auto& [s2, p2] : now.slots) on |= s2 == slot && p2 == part;
        for (const auto& [si, h] : plan) asked |= kWmSlots[si].slot == slot;
        if (asked) (on ? o.ok : o.no) += 1;
        else if (!on) ++o.missing;
    }
    if (o.no) o.why = "finishset";
    if (!o.missing) dropKept(kept, want);
    util::log("wmods: %08X: on %s: %d set, %d not, %d of its other parts didn't go back", weapon, o.fresh ? "a fresh copy" : "the copy left", o.ok, o.no, o.missing);
    return o;
}
Outcome applyPlan(uint32_t weapon, const Plan& asked) {
    const Ped me = game::me();
    const Outcome o = applyOnce(weapon, asked);
    if (o.why == "lost" || o.why == "unsure" || !stillMe(me) || (g_stuck && !o.fresh) || !metalRefused(me, weapon, o.plan)) return o;
    Outcome again = applyOnce(weapon, asked);
    again.fresh |= o.fresh, again.missing = std::max(again.missing, o.missing);
    if (!again.cameOff) again.cameOff = o.cameOff;
    return again;
}
void sayMissing(const Outcome& o, const std::string& shown) {
    if (o.fresh && !o.missing) util::notify(i18n::tr("%s: on a fresh copy of the gun, with its other parts").c_str(), shown.c_str());
    if (o.missing) util::notify(i18n::tr(g_kept ? "%s: %d of the gun's other parts didn't go back on. Its setup is in Saved Weapons" : "%s: %d of the gun's other parts didn't go back on").c_str(), shown.c_str(), o.missing);
}
// The lists of the slots a job set, to what's on the gun now. In place, never cleared: the pages' rows point into g_pick. The
// other rows stay: you may be choosing in one.
void syncPicks(uint32_t weapon, const std::vector<std::pair<int, uint32_t>>& plan) {
    if (g_weapon != weapon) return;
    readNow();
    for (const auto& [si, h] : plan)
        if (const auto it = g_pick.find(kWmSlots[si].slot); it != g_pick.end()) it->second = currentChoice(kWmSlots[si], choicesOf(kWmSlots[si]));
}
void lookSettle(uint32_t weapon, const Plan& plan);
void lookKept(uint32_t weapon);
void applyJob(uint32_t weapon, int slotIndex, uint32_t hash, std::string shown) {
    jobs::post(util::fmt("Fitting %s", shown.c_str()).c_str(), [weapon, slotIndex, hash, shown] {
        lookSettle(weapon, {{slotIndex, hash}});
        const Outcome o = applyPlan(weapon, {{slotIndex, hash}});
        lookKept(weapon);
        const std::string r = o.ok ? "" : o.why;  // done if it went on any copy
        const std::string& note = o.note;
        const uint32_t cameOff = o.cameOff;
        if (r.empty()) redraw(game::me(), weapon);
        if (r.empty() && cameOff) util::notify("%s: the unique look came off, it hides parts (Unique Variants puts it back)", shown.c_str());
        else if (r.empty() && !note.empty()) util::notify(i18n::tr("%s (and %s, which it needs)").c_str(), shown.c_str(), note.c_str());
        else if (r.empty()) util::notify("%s", shown.c_str());
        else util::notify("%s: %s", shown.c_str(), stopText(r).c_str());
        sayMissing(o, shown);
        syncPicks(weapon, {{slotIndex, hash}});
        syncPicks(weapon, o.plan);
        ui::refresh();
    });
}
// A whole setup (slot -> part, 0 off), one slot after another, in one job.
void setupJob(uint32_t weapon, std::vector<std::pair<int, uint32_t>> plan, std::string label) {
    jobs::post(util::fmt("Fitting %s", label.c_str()).c_str(), [weapon, plan, label] {
        lookSettle(weapon, plan);
        const Outcome o = applyPlan(weapon, plan);
        lookKept(weapon);
        const int ok = o.ok, no = o.no;
        if (ok) redraw(game::me(), weapon);
        if (o.why == "lost" || o.why == "unsure" || o.why == "switched") util::notify("%s: %s", label.c_str(), stopText(o.why).c_str());
        else if (!no) util::notify(i18n::tr("%s: %d parts set").c_str(), label.c_str(), ok);
        else util::notify(i18n::tr("%s: %d parts set, %d the game didn't take").c_str(), label.c_str(), ok, no);
        sayMissing(o, label);
        syncPicks(weapon, plan);
        syncPicks(weapon, o.plan);
        ui::refresh();
    });
}
// Presets made from the catalog: the defaults (stock), the best for one stat, or anything.
enum Style { Stock, BestHandling, BestAccuracy, BestRange, Random };
std::vector<std::pair<int, uint32_t>> planFor(const WmWeapon& g, Style st, bool finishes) {
    std::vector<std::pair<int, uint32_t>> plan;
    static std::mt19937 rng{std::random_device{}()};
    for (uint16_t i = 0; i < g.count; ++i) {
        const int si = g.first + i;
        const WmSlot& s = kWmSlots[si];
        if (s.finish && !finishes) continue;
        const Choices c = choicesOf(s);
        if (c.hash.empty()) continue;
        size_t pick = size_t(currentChoice(s, c));
        if (st == Random) {
            pick = std::uniform_int_distribution<size_t>(0, c.hash.size() - 1)(rng);
        } else if (st == Stock) {
            pick = 0;
            for (size_t k = 0; k < c.part.size(); ++k)
                if (c.part[k] && (c.part[k]->flags & 1)) pick = k;
            if (s.finish) pick = 0;
        } else if (!s.finish) {
            int best = -1000;
            for (size_t k = 0; k < c.part.size(); ++k) {
                const WmPart* p = c.part[k];
                const int main = !p ? 0 : st == BestHandling ? p->handling : st == BestAccuracy ? p->accuracy : p->range;
                const int rest = !p ? 0 : p->handling + p->accuracy + p->range - main;
                const int score = main * 100 + rest;
                if (score > best) best = score, pick = k;
            }
        } else {
            continue;  // a best-stat setup leaves the finishes as they are
        }
        plan.push_back({si, c.hash[pick]});
    }
    return plan;
}

// Every finish slot of the gun: any finish (random), or none.
std::vector<std::pair<int, uint32_t>> finishPlan(const WmWeapon& g, bool random) {
    static std::mt19937 rng{std::random_device{}()};
    std::vector<std::pair<int, uint32_t>> plan;
    for (uint16_t i = 0; i < g.count; ++i) {
        const int si = g.first + i;
        if (!kWmSlots[si].finish) continue;
        const Choices c = choicesOf(kWmSlots[si]);
        // the first choice is none ("Game's Own"): not one of the random ones
        plan.push_back({si, random && c.hash.size() > 1 ? c.hash[std::uniform_int_distribution<size_t>(1, c.hash.size() - 1)(rng)] : 0});
    }
    return plan;
}
// The finishes of one aspect ("Coating", "Color") that more than one region of the gun has under the same name: each region
// has its own item for it. Name (the catalog's) -> slot index and item.
std::map<std::string, std::vector<std::pair<int, uint32_t>>> sharedFinishes(const WmWeapon& g, const std::string& aspect) {
    std::map<std::string, std::vector<std::pair<int, uint32_t>>> all;
    for (uint16_t i = 0; i < g.count; ++i) {
        const int si = g.first + i;
        const WmSlot& s = kWmSlots[si];
        if (aspect == "Coating" && polymerCoat(s)) {  // its own coats, and the metal ones (polymerPlan)
            for (uint16_t k = 0; k < s.count; ++k) {
                auto& in = all[kWmParts[s.first + k].name];
                if (in.empty() || in.back().first != si) in.push_back({si, kWmParts[s.first + k].hash});
            }
            for (uint16_t k = 0; !metalPalettes().empty() && k < metalPalettes()[0]->count; ++k) {
                const WmFinish& f = kWmFinishes[metalPalettes()[0]->first + k];
                if (!*f.name) continue;
                auto& in = all[f.name];
                if (in.empty() || in.back().first != si) in.push_back({si, f.hash});
            }
            continue;
        }
        if (!s.finish || s.palette < 0 || kindPart(s.kind, false) != aspect) continue;
        const WmPalette& pl = kWmPalettes[s.palette];
        for (uint16_t k = 0; k < pl.count; ++k) {
            const WmFinish& f = kWmFinishes[pl.first + k];
            if (!*f.name) continue;
            auto& in = all[f.name];
            if (in.empty() || in.back().first != si) in.push_back({si, f.hash});  // a name twice in one palette: the first
        }
    }
    for (auto it = all.begin(); it != all.end();) it = it->second.size() > 1 ? std::next(it) : all.erase(it);
    return all;
}

// ---- Saved Weapons (0.13.0, 1:1 as Saved Vehicles and outfits): Kerosene\weapons_saved.ini, slot.N = name|kit, count =
// the slots shown (10 to start, 10 more at a time, up to 200). A kit is the weapon, its base part (standard or a unique
// variant) and every part and finish slot with what it holds (wmods::encodeKit). The wsetup.N of settings.ini (the
// first 0.13.0 builds' Saved Setups) come in once.
struct Saved { std::string name; Kit kit; bool empty() const { return !kit.weapon; } };
constexpr int kWStart = 10, kWMax = 200;
std::vector<Saved> g_saved;
int g_wCount = kWStart;
bool g_savedLoaded = false;
int g_savedSel = -1, g_savedPage = -1, g_saveAsPage = -1;
double g_wDeleteArmed = 0;
std::wstring settingsPath() { return util::dataDir() + L"settings.ini"; }
std::wstring weaponsPath() { return util::dataDir() + L"weapons_saved.ini"; }
std::string cleanSaveName(std::string s) {
    for (char& ch : s) if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
    return util::trim(s);
}
void storeSaved() {
    std::string out = "# Kerosene saved weapons (Weapons > Customize Weapons > Saved Weapons): slot.N = name|WEAPON:BASE PART:slot=part,...\n"
                      "# (hex; an empty slot =0). count = how many slots the page shows (10-200).\n";
    out += util::fmt("count=%d\n", g_wCount);
    for (size_t i = 0; i < g_saved.size(); ++i)
        if (!g_saved[i].empty()) out += util::fmt("slot.%zu=%s|%s\n", i + 1, g_saved[i].name.c_str(), encodeKit(g_saved[i].kit).c_str());
    if (!util::writeFile(weaponsPath(), out)) util::notify("Couldn't save weapons_saved.ini");
}
void loadSaved() {
    if (g_savedLoaded) return;
    g_savedLoaded = true;
    g_saved.assign(size_t(kWMax), Saved{});
    if (util::fileExists(weaponsPath())) {
        util::Ini ini;
        ini.load(weaponsPath());
        g_wCount = std::max(kWStart, std::min(kWMax, ini.geti("count", kWStart)));
        for (const auto& kv : ini.kv) {
            if (kv.first.rfind("slot.", 0) != 0) continue;
            const int n = atoi(kv.first.c_str() + 5);
            const size_t bar = kv.second.find('|');
            if (n < 1 || n > kWMax || bar == std::string::npos) continue;
            Saved sv;
            sv.name = cleanSaveName(kv.second.substr(0, bar));
            if (sv.name.empty() || !decodeKit(kv.second.substr(bar + 1), &sv.kit)) continue;
            g_saved[size_t(n - 1)] = sv;
            g_wCount = std::max(g_wCount, std::min(kWMax, (n + 9) / 10 * 10));
        }
        return;
    }
    util::Ini ini;  // the first 0.13.0 builds' wsetup.N in settings.ini, once
    ini.load(settingsPath());
    size_t at = 0;
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind("wsetup.", 0) != 0 || at >= g_saved.size()) continue;
        const std::vector<std::string> p = util::split(kv.second, '|');
        if (p.size() < 3) continue;
        Saved sv;
        sv.name = cleanSaveName(p[1]);
        sv.kit.weapon = uint32_t(strtoul(p[0].c_str(), nullptr, 16));
        for (const std::string& pr : util::split(p[2], ','))
            if (const size_t c = pr.find(':'); c != std::string::npos)
                sv.kit.slots.push_back({uint32_t(strtoul(pr.substr(0, c).c_str(), nullptr, 16)), uint32_t(strtoul(pr.substr(c + 1).c_str(), nullptr, 16))});
        if (sv.kit.weapon && !sv.name.empty()) g_saved[at++] = sv;
    }
    if (at) {
        g_wCount = std::max(kWStart, std::min(kWMax, int((at + 9) / 10 * 10)));
        storeSaved();
        std::vector<std::pair<std::string, std::string>> keep;
        for (auto& kv : ini.kv)
            if (kv.first.rfind("wsetup.", 0) != 0) keep.push_back(kv);
        ini.kv = std::move(keep);
        ini.saveSoon(settingsPath(), "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
    }
}
int freeSlot() {
    for (int i = 0; i < g_wCount; ++i)
        if (g_saved[size_t(i)].empty()) return i;
    return -1;
}
// The setup of a gun that's being swapped, in the first free slot (g_kept: whether it's there). The slot it took, -1 for none.
int keepSetup(const Kit& k) {
    loadSaved();
    const std::string is = encodeKit(k);
    g_kept = true;
    for (const Saved& s : g_saved) if (!s.empty() && encodeKit(s.kit) == is) return -1;  // saved already
    for (size_t i = 0; i < g_saved.size(); ++i) {
        if (!g_saved[i].empty()) continue;
        const std::string gun = cleanSaveName(weapons::label(k.weapon));
        g_saved[i] = Saved{gun.empty() ? util::fmt("%08X", k.weapon) : gun, k};
        g_wCount = std::max(g_wCount, std::min(kWMax, int(i + 10) / 10 * 10));
        storeSaved();
        return int(i);
    }
    g_kept = false;
    return -1;
}
// The gun is back: the slot free again, if it still holds that.
void dropKept(int slot, const Kit& k) {
    if (slot < 0 || encodeKit(g_saved[size_t(slot)].kit) != encodeKit(k)) return;
    g_saved[size_t(slot)] = Saved{};
    storeSaved();
}
int usedSlots() {
    int n = 0;
    for (const Saved& s : g_saved) n += !s.empty();
    return n;
}
// The weapon g_weapon (or the one in your hands) as it is now, into slot i.
void saveWeaponInto(int i, uint32_t weapon, const std::string& name) {
    Saved sv;
    sv.name = cleanSaveName(name);
    if (sv.name.empty()) sv.name = weapons::label(weapon);
    if (!readKit(game::me(), weapon, &sv.kit))
        return util::notify("%s", i18n::tr("Own the weapon first (as Jason or Lucia): there's nothing on it to save").c_str());
    g_saved[size_t(i)] = sv;
    storeSaved();
    util::notify(i18n::tr("Saved \"%s\" in slot %d: %s").c_str(), sv.name.c_str(), i + 1, kitText(sv.kit).c_str());
    ui::refresh();
}
// Worker fiber: a saved weapon put back 1:1 (given first when you don't have it).
void putOnJob(int i) {
    if (i < 0 || i >= kWMax || g_saved[size_t(i)].empty()) return;
    const Saved sv = g_saved[size_t(i)];
    jobs::post(util::fmt("Fitting %s", sv.name.c_str()).c_str(), [sv] {
        const Ped me = game::me();
        Gun g;
        if (!weapons::onPed(me, sv.kit.weapon)) {
            weapons::giveFor(me, sv.kit.weapon, true, false);  // one that's put away: nothing of yours replaced or cleared for it
            for (int k = 0; k < 30 && !readGun(me, sv.kit.weapon, &g); ++k) WAIT(100);
        }
        int no = 0;
        lookBefore(sv.kit.weapon);
        const int n = applyKit(me, sv.kit, &no);
        lookAfter(sv.kit.weapon);
        if (WEAPON::HAS_PED_GOT_WEAPON(me, sv.kit.weapon, 0, FALSE)) WEAPON::SET_CURRENT_PED_WEAPON(me, sv.kit.weapon, TRUE, 0, FALSE, FALSE, 0);
        if (n) redraw(me, sv.kit.weapon);
        if (no) util::notify(i18n::tr("%s: %d set, %d the game didn't take").c_str(), sv.name.c_str(), n, no);
        else util::notify(i18n::tr("%s: on (%d changed)").c_str(), sv.name.c_str(), n);
        ui::refresh();
    });
}
void savedRow(ui::Menu& m, int i) {
    const Saved& s = g_saved[size_t(i)];
    const std::string gun = weapons::label(s.kit.weapon);
    m.action(util::fmt("%d. %s", i + 1, s.name.c_str()),
             util::fmt(i18n::tr("Your %s exactly as saved: %s. Enter equips it (giving it first if needed); Right "
                                "opens its page.").c_str(),
                       gun.empty() ? util::fmt("%08X", s.kit.weapon).c_str() : gun.c_str(), kitText(s.kit).c_str()),
             [i] { putOnJob(i); })
        .val([gun] { return gun; })
        .right([i] {
            g_savedSel = i;
            ui::push(g_savedPage);
        }, "Open")
        .thing("weapon_setup", std::to_string(i + 1));
}

// ---- the game's own builds (kWmBuilds: its loadout presets and mod sets, 0.13.0) and the weapon's facts (kWmInfo)
int gunIndex(uint32_t w) {
    for (size_t i = 0; i < std::size(kWmWeapons); ++i)
        if (kWmWeapons[i].weapon == w) return int(i);
    return -1;
}
int buildCount(uint32_t w) {
    const int gi = gunIndex(w);
    int n = 0;
    for (const WmBuild& b : kWmBuilds) n += b.weapon == gi;
    return n;
}
// A build as a whole setup: Stock Setup, then the build's own parts and finishes over it.
std::vector<std::pair<int, uint32_t>> buildPlan(const WmWeapon& g, const WmBuild& b) {
    std::vector<std::pair<int, uint32_t>> plan = planFor(g, Stock, true);
    for (uint16_t k = 0; k < b.count; ++k) {
        const WmBuildSlot& bs = kWmBuildSlots[b.first + k];
        for (auto& [si, h] : plan)
            if (kWmSlots[si].slot == bs.slot) h = bs.part;
    }
    return plan;
}
// "Flash Hider, 40-Round Polymer, Stiff Tip Ranger + 2 more" (parts first; finishes counted), and every part for the help.
std::pair<std::string, std::string> buildText(const WmWeapon& g, const WmBuild& b) {
    std::vector<std::string> parts, all;
    int finishes = 0;
    for (uint16_t k = 0; k < b.count; ++k) {
        const WmBuildSlot& bs = kWmBuildSlots[b.first + k];
        for (uint16_t i = 0; i < g.count; ++i) {
            const WmSlot& s = kWmSlots[g.first + i];
            if (s.slot != bs.slot) continue;
            const Choices c = choicesOf(s);
            std::string name;
            for (size_t j = 0; j < c.hash.size(); ++j)
                if (c.hash[j] == bs.part) name = c.name[j];
            const std::string label = s.finish ? i18n::tr(kindPart(s.kind, true)) + " " + i18n::tr(kindPart(s.kind, false))
                                               : i18n::tr(kindPart(s.kind, false));
            all.push_back(label + ": " + name);
            if (s.finish) ++finishes;
            else parts.push_back(name);
        }
    }
    std::string head;
    for (size_t i = 0; i < parts.size() && i < 3; ++i) head += (i ? ", " : "") + parts[i];
    if (parts.size() > 3) head += util::fmt(i18n::tr(" + %d more").c_str(), int(parts.size() - 3));
    if (finishes) head += (head.empty() ? "" : ", ") + util::fmt(i18n::tr(finishes == 1 ? "%d finish" : "%d finishes").c_str(), finishes);
    std::string desc;
    for (const std::string& s : all) desc += (desc.empty() ? "" : "; ") + s;
    return {head, desc};
}

void gunRow(ui::Menu& m, uint32_t w, const std::string& value) {
    const std::string name = weapons::label(w).empty() ? util::fmt("%08X", w) : weapons::label(w);
    m.link(name, g_gunMenu, "Its parts, finishes, unique variants and setups.", [w] { g_weapon = w; g_pick.clear(); });
    if (!value.empty()) m.val([value] { return value; });
}

int pageOf(const ui::Menu& m) {
    for (int id = 0; id < ui::menuCount(); ++id)
        if (&ui::get(id) == &m) return id;
    return -1;
}
void lookNote(int page, const ui::Menu& m, LookRow r) { g_lookRows[page][int(m.items.size()) - 1] = std::move(r); }  // the last row
void buildGun(ui::Menu& m) {
    const int page = pageOf(m);
    g_lookRows[page].clear();
    const WmWeapon* g = findGun(g_weapon);
    m.title = weapons::label(g_weapon);
    if (!g) return;
    readNow();
    if (!g_owned) {
        m.info(g_whyNot == "inventory" ? "Only Jason and Lucia" : "Not Yours Yet",
               g_whyNot == "inventory" ? "Weapon parts live in a story character's inventory: play as Jason or Lucia."
                                       : "Parts go on a weapon you own: give it to yourself first.");
        if (g_whyNot != "inventory") {
            const uint32_t w = g_weapon;
            m.action("Give It to Me", "Into your hands, as Give Weapons gives it; then its parts can be fitted.", [w] {
                weapons::giveMe(w);
                jobs::post("Reading the weapon", [] { ui::refresh(); });
            });
        }
    } else {
        const Totals t = totalsOf(*g, g_gun);
        m.link("About This Weapon", g_aboutMenu, "Its class, maker, caliber, magazine, damage, range and shop stats, "
               "from the game's own data.");
        m.info("Part Stats", "What the fitted parts add or take away, as the shop counts them: Handling, Accuracy, Range.",
               [t] { const std::string s = statText(t.handling, t.accuracy, t.range); return s.empty() ? i18n::tr("Stock") : s; });
    }
    // parts, in catalog order
    int partSlots = 0, finishSlots = 0;
    for (uint16_t i = 0; i < g->count; ++i) {
        const int si = g->first + i;
        const WmSlot& s = kWmSlots[si];
        if (s.finish) { ++finishSlots; continue; }
        ++partSlots;
        const Choices c = choicesOf(s);
        if (!g_pick.count(s.slot)) g_pick[s.slot] = currentChoice(s, c);
        // Short: each part's shop stats as H(andling) A(ccuracy) R(ange) changes, and what it needs.
        std::string list;
        for (size_t k = 0; k < c.part.size(); ++k) {
            if (!c.part[k]) continue;
            const WmPart& p = *c.part[k];
            std::string st;
            if (p.handling) st += util::fmt(" H%+d", p.handling);
            if (p.accuracy) st += util::fmt(" A%+d", p.accuracy);
            if (p.range) st += util::fmt(" R%+d", p.range);
            const std::string nd = needText(p.needs);
            if (st.empty() && nd.empty()) continue;
            list += (list.empty() ? " " : "; ") + c.name[k] + st + (nd.empty() ? "" : " (" + util::fmt(i18n::tr("needs %s").c_str(), nd.c_str()) + ")");
        }
        std::string desc = i18n::tr("Left / Right to choose, Enter to fit it.");
        if (!list.empty()) desc += " " + i18n::tr("H handling, A accuracy, R range:") + list + ".";
        const uint32_t w = g_weapon;
        const std::vector<uint32_t> hashes = c.hash;
        const std::vector<std::string> names = c.name;
        const uint32_t slot = s.slot;
        m.list(i18n::tr(kindPart(s.kind, false)), &g_pick[s.slot], c.name, desc).noSave()
            .onEnter([w, si, slot, hashes, names] {
                const int k = g_pick[slot];
                if (k < 0 || k >= int(hashes.size())) return;
                applyJob(w, si, hashes[size_t(k)], names[size_t(k)]);
            });
        lookNote(page, m, {slot, kindPart(s.kind, false), [si, hashes](int k) { return Plan{{si, hashes[size_t(k)]}}; }});
        if (!g_owned) m.na();
    }
    if (finishSlots) m.link("Finishes", g_finishMenu, "Colors, coatings, wood stains and camo, region by region: the game's own palettes.")
                         .val([finishSlots] { return util::fmt("%d", finishSlots); });
    int variants = 0;
    const int vp = weapons::variantsOf(g_weapon, &variants);
    if (variants) m.link("Unique Variants", vp, "This weapon's named variants: each replaces its base part.")
                      .val([variants] { return util::fmt("%d", variants); });
    if (const int builds = buildCount(g_weapon))
        m.link("Game Builds", g_buildsMenu, "The game's own setups for this weapon, as gangs, cops and others carry "
               "it. Enter fits one whole.").val([builds] { return util::fmt("%d", builds); });
    const uint32_t w = g_weapon;
    m.action("Stock Setup", "Every part back to the one it comes with, optional ones off, finishes the game's own.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, Stock, true), i18n::tr("Stock Setup"));
    });
    m.action("Best Handling", "In each slot the part that handles best (then the most of the rest). Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestHandling, false), i18n::tr("Best Handling"));
    });
    m.action("Best Accuracy", "In each slot the most accurate part. Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestAccuracy, false), i18n::tr("Best Accuracy"));
    });
    m.action("Best Range", "In each slot the part with the most range. Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestRange, false), i18n::tr("Best Range"));
    });
    m.action("Random Setup", "Anything in every slot, finishes too.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, Random, true), i18n::tr("Random Setup"));
    });
    m.action("Save This Weapon...", "Saves it exactly as it is now (parts, finishes, unique variant) in the first "
             "free Saved Weapons slot.", [] {
        loadSaved();
        const int slot = freeSlot();
        if (slot < 0) return util::notify(g_wCount < kWMax ? "Every slot is used: Add More Slots on Saved Weapons" : "All 200 slots are used");
        const uint32_t w = g_weapon;
        ui::textInput("Name this weapon:", weapons::label(w), [slot, w](const std::string& s) { saveWeaponInto(slot, w, s); });
    });
    if (!g_owned) for (size_t k = m.items.size() - 6; k < m.items.size(); ++k) m.items[k].badge = ui::Badge::NA;
    loadSaved();
    for (int i = 0; i < kWMax; ++i)
        if (!g_saved[size_t(i)].empty() && g_saved[size_t(i)].kit.weapon == g_weapon) savedRow(m, i);
    gunplayRows(m);
}

void buildFinishes(ui::Menu& m) {
    const WmWeapon* g = findGun(g_weapon);
    if (!g) return;
    m.title = weapons::label(g_weapon) + " - " + i18n::tr("Finishes");
    g_lookRows[g_finishMenu].clear();
    for (const char* r : kWmRegions) {
        int n = 0;
        for (uint16_t i = 0; i < g->count; ++i) {
            const WmSlot& s = kWmSlots[g->first + i];
            n += s.finish && kindPart(s.kind, true) == r;
        }
        if (!n) continue;
        const std::string reg = r;
        m.link(i18n::tr(r), g_regionMenu, "Its color and coating (or stain, or pattern): the game's own palette.", [reg] { g_region = reg; })
            .val([n] { return util::fmt("%d", n); });
    }
    readNow();
    const uint32_t w = g_weapon;
    // One finish on every region that has it. The picks sit beside the slots' in g_pick, under keys no slot has.
    auto whole = [&](const char* aspect, const char* label, uint32_t key) {
        std::vector<std::string> names;
        std::vector<std::vector<std::pair<int, uint32_t>>> plans;
        for (const auto& [name, plan] : sharedFinishes(*g, aspect)) {
            names.push_back(i18n::nameHash("weapon_part", plan.front().second, name.c_str()));
            plans.push_back(plan);
        }
        if (names.empty()) return;
        g_pick.emplace(key, 0);
        m.list(label, &g_pick[key], names, "One finish on every part of the gun that has it. Left / Right to choose, Enter to apply it.")
            .noSave()
            .markNew("0.15.0")
            .onEnter([w, key, names, plans] {
                const int k = g_pick[key];
                if (k >= 0 && k < int(plans.size())) setupJob(w, plans[size_t(k)], names[size_t(k)]);
            });
        lookNote(g_finishMenu, m, {key, "Weapon", [plans](int k) { return plans[size_t(k)]; }});
        if (!g_owned) m.na();
    };
    whole("Coating", "Coating: Whole Weapon", 1);
    whole("Color", "Color: Whole Weapon", 2);
    m.action("Random Finishes", "Any finish on each part of the gun. Its other parts stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, finishPlan(*gg, true), i18n::tr("Random Finishes"));
    }).markNew("0.15.0");
    if (!g_owned) m.na();
    m.action("Remove All Finishes", "Every finish off, back to the gun's own look. Its other parts stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, finishPlan(*gg, false), i18n::tr("Remove All Finishes"));
    }).markNew("0.15.0");
    if (!g_owned) m.na();
}
void buildRegion(ui::Menu& m) {
    const WmWeapon* g = findGun(g_weapon);
    if (!g) return;
    m.title = i18n::tr(g_region);
    g_lookRows[g_regionMenu].clear();
    readNow();
    const uint32_t w = g_weapon;
    int n = 0;
    for (uint16_t i = 0; i < g->count; ++i) {
        const int si = g->first + i;
        const WmSlot& s = kWmSlots[si];
        if (!s.finish || kindPart(s.kind, true) != g_region) continue;
        ++n;
        const Choices c = choicesOf(s);
        if (!g_pick.count(s.slot)) g_pick[s.slot] = currentChoice(s, c);
        const std::vector<uint32_t> hashes = c.hash;
        const std::vector<std::string> names = c.name;
        const uint32_t slot = s.slot;
        const std::string aspect = kindPart(s.kind, false);
        m.list(i18n::tr(aspect == "Finish" ? "Finish" : aspect) + (aspect == "Finish" && n > 1 ? util::fmt(" %d", n) : ""), &g_pick[s.slot], c.name,
               util::fmt(i18n::tr("%d to choose from. Left / Right to choose, Enter to apply it; Game's Own takes it off.").c_str(), int(c.hash.size()) - 1) +
                   (polymerCoat(s) ? " " + i18n::tr("Platings and treatments are the game's for metal: where it takes none on polymer, the nearest polymer color and "
                                                    "coat go on (Color changes with it).") : std::string()))
            .noSave()
            .onEnter([w, si, slot, hashes, names] {
                const int k = g_pick[slot];
                if (k < 0 || k >= int(hashes.size())) return;
                applyJob(w, si, hashes[size_t(k)], names[size_t(k)]);
            });
        lookNote(g_regionMenu, m, {slot, g_region, [si, hashes](int k) { return Plan{{si, hashes[size_t(k)]}}; }});
        if (!g_owned) m.na();
    }
}

// ---- the 3D Weapon Workshop (showroom.cpp) ----
const wchar_t* kStateFile = L"state.ini";
// The setup the gun has for real, for a reload in the middle of showing a part ("": none is shown).
void lookSave(const std::string& kit, uint32_t who = 0, const uint64_t* copy = nullptr) {
    const uint64_t a = copy ? copy[0] : 0, b = copy ? copy[1] : 0;
    if (kit == g_lookSaved && (kit.empty() || (who == g_lookSavedWho && a == g_lookSavedCopy[0] && b == g_lookSavedCopy[1]))) return;
    g_lookSaved = kit, g_lookSavedWho = who, g_lookSavedCopy[0] = a, g_lookSavedCopy[1] = b;
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    ini.set("workshop_kit", kit);
    ini.set("workshop_who", util::fmt("%08X", who));
    ini.set("workshop_copy", util::fmt("%016llX%016llX", (unsigned long long)a, (unsigned long long)b));
    ini.set("workshop_session", kit.empty() ? std::string() : who ? util::gameSessionId() : "kept");  // no one's: only for Saved Weapons
    ini.save(util::dataDir() + kStateFile, "# Kerosene runtime state (used to recover after a hot reload)\n");
}
// The parts the plan's parts need, added to it: setSlot fits them, and the next slot would take them off as not asked for.
Plan withNeeds(const WmWeapon& g, Plan plan, const Kit& kept) {
    uint16_t have = 0, needs = 0;
    const auto count = [&](uint32_t part) {
        if (const WmPart* c = part ? catalogPart(g, part) : nullptr) have |= c->gives;
    };
    for (const auto& [slot, part] : kept.slots)
        if (std::none_of(plan.begin(), plan.end(), [&, s = slot](const auto& e) { return kWmSlots[e.first].slot == s; })) count(part);
    for (const auto& [si, part] : plan) {
        count(part);
        if (const WmPart* c = part ? catalogPart(g, part) : nullptr) needs |= c->needs;
    }
    for (int b = 0; b < 12; ++b) {
        if (!(needs & (1 << b)) || (have & (1 << b))) continue;
        for (uint16_t i = 0; i < g.count && !(have & (1 << b)); ++i) {
            const WmSlot& o = kWmSlots[g.first + i];
            for (uint16_t k = 0; o.palette < 0 && k < o.count; ++k)
                if (kWmParts[o.first + k].gives & (1 << b)) {
                    plan.push_back({g.first + i, kWmParts[o.first + k].hash});
                    have |= kWmParts[o.first + k].gives;
                    break;
                }
        }
    }
    return plan;
}
uint32_t whoNow() { return uint32_t(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(0)); }
struct OnCopy {  // readGun reads this copy meanwhile
    explicit OnCopy(int i) { g_forceCopy = i; }
    ~OnCopy() { g_forceCopy = -1; }
};
bool freshOne(const Gun& g) { return (g_freshGuid[0] | g_freshGuid[1]) && g.guid[0] == g_freshGuid[0] && g.guid[1] == g_freshGuid[1]; }
bool freshFor(const std::pair<uint64_t, uint64_t>& guid) { return std::find(g_freshFor.begin(), g_freshFor.end(), guid) != g_freshFor.end(); }
// The carried copy with this GUID. -1: the usual one (there's one, or it isn't known which), -2: it isn't there anymore.
int copyAt(const Ped& me, uint32_t weapon, const uint64_t guid[2]) {
    const std::vector<int> c = carriedCopies(me, weapon);
    if (c.empty() || !(guid[0] | guid[1])) return -1;
    int fresh = -2;  // the one it was swapped for, when it isn't there itself
    for (int i : c) {
        OnCopy only(c.size() == 1 ? -1 : i);
        Gun g;
        if (!readGun(me, weapon, &g)) continue;
        if (g.guid[0] == guid[0] && g.guid[1] == guid[1]) return c.size() == 1 ? -1 : i;
        if (freshOne(g) && freshFor({guid[0], guid[1]})) fresh = c.size() == 1 ? -1 : i;
    }
    return fresh;
}
// The one the part is shown on: -1 too when nothing is shown.
int lookCopy(const Ped& me) { return g_look.shown.empty() ? -1 : copyAt(me, g_look.weapon, g_look.copy); }
bool sameKit(const Kit& a, const Kit& b) { return a.base == b.base && a.slots == b.slots; }
// The finishes taken off but not deleted (slot, item): readKit says the slot is empty, and the gun still shows them (#465).
std::vector<std::pair<uint32_t, uint32_t>> looseFinishes(const Ped& p, uint32_t weapon) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    const WmWeapon* g = findGun(weapon);
    Gun gun;
    if (!g || !readGun(p, weapon, &gun)) return out;
    for (uint16_t i = 0; i < g->count; ++i) {
        const WmSlot& s = kWmSlots[g->first + i];
        const auto here = [&](const Part& q) { return q.slot == s.slot && inUse(gun, q); };
        if (!s.finish || std::any_of(gun.parts.begin(), gun.parts.end(), [&](const Part& q) { return here(q) && q.fitted; })) continue;
        for (const Part& q : gun.parts) if (here(q)) out.push_back({q.slot, q.item});
    }
    return out;
}
// A setup that must not be lost, to Saved Weapons. False: it's full, so it waits here and in state.ini until a slot is free.
bool keepSafe(const Kit& k) {
    keepSetup(k);
    if (g_kept) return true;
    const std::string is = encodeKit(k);
    if (g_unkept.size() < 16 && std::none_of(g_unkept.begin(), g_unkept.end(), [&](const Kit& u) { return encodeKit(u) == is; })) g_unkept.push_back(k);
    g_unkeptAt = util::now() + 3.;
    return false;
}
// Worker fiber: the gun as it is for real, with PLAN on it. True when that's how it is now. When
// nothing is shown, what the gun has is what it has for real, whoever put it there.
bool lookPut(const Plan& plan) {
    const Ped me = game::me();
    const WmWeapon* g = findGun(g_look.weapon);
    if (!g || !(me == g_look.me)) return false;
    const int copy = lookCopy(me);
    if (copy == -2) return false;
    OnCopy only(copy);
    Kit now;
    Gun gun;
    if (!readGun(me, g_look.weapon, &gun) || !readKit(me, g_look.weapon, &now)) return false;
    if (g_look.shown.empty()) g_look.kept = now, g_look.loose = looseFinishes(me, g_look.weapon);
    g_look.copy[0] = gun.guid[0], g_look.copy[1] = gun.guid[1];
    Kit to = g_look.kept;
    bool on = false;
    const Plan real = polymerPlan(me, g_look.weapon, plan);
    for (const auto& [si, part] : withNeeds(*g, real, g_look.kept)) {
        if (kWmSlots[si].finish && g_removeMisses >= 2) continue;  // finishes can't be taken off here: none is only shown
        for (auto& [slot, was] : to.slots)
            if (slot == kWmSlots[si].slot) was = part, on |= part != 0;
    }
    if (on && weapons::isVariant(to.weapon, to.base)) to.base = g->basePart;  // a unique variant hides its parts
    const auto done = [&] {
        if (!sameKit(to, now)) return false;
        for (const auto& e : looseFinishes(me, g_look.weapon))  // one that was shown is still there
            if (std::find(g_look.loose.begin(), g_look.loose.end(), e) == g_look.loose.end()) return false;
        return true;
    };
    if (done()) return true;
    lookSave(encodeKit(g_look.kept), g_look.who, g_look.copy);
    int failed = 0;
    g_showing = true;
    const int changed = applyKit(me, to, &failed);
    g_showing = false;
    if (changed) redraw(me, g_look.weapon);
    if (!readKit(me, g_look.weapon, &now)) return false;
    if (!g_stuck && g_removeMisses < 2 && metalRefused(me, g_look.weapon, real)) {
        g_look.shown = plan;
        return lookPut(plan);
    }
    return done();
}
// Worker fiber: what's only shown comes off. When it doesn't, the setup the gun had is in Saved Weapons, and you're told.
void lookBack() {
    bool ok = false;
    for (int i = 0; i < 3 && !ok && game::me() == g_look.me; ++i) {
        if (i) WAIT(250);
        ok = lookPut({});
    }
    if (!ok && !(game::me() == g_look.me)) {  // its character isn't played now: put back when it is
        g_owed = Owed{};
        g_owed.kit = g_look.kept, g_owed.who = g_look.who, g_owed.slot = keepSetup(g_look.kept);
        g_owed.copy[0] = g_look.copy[0], g_owed.copy[1] = g_look.copy[1];
        util::log("workshop: %08X still has the part it was shown: back when its character is played", g_look.weapon);
    } else if (!ok) {
        const bool safe = keepSafe(g_look.kept);
        util::log("workshop: %08X kept a part it was only shown; it had %s", g_look.weapon, encodeKit(g_look.kept).c_str());
        util::notify(safe ? "The gun kept a part it was only shown. How it was is in Saved Weapons" : "The gun kept a part it was only shown. Saved Weapons is full: free a slot and how it was goes in it");
        readKit(game::me(), g_look.weapon, &g_look.kept);
    }
    g_look.shown.clear();
}
// Nothing is shown now: the record is the owed gun's again, if there is one.
void lookClear() {
    if (g_owed.kit.weapon) lookSave(encodeKit(g_owed.kit), g_owed.who, g_owed.copy);
    else if (!g_unkept.empty()) lookSave(encodeKit(g_unkept.front()));
    else lookSave("");
}
void lookDone() {
    lookClear();
    g_look.on = g_look.ending = false;
}
void lookJob() {
    for (int i = 0; i < 200 && g_look.on && g_look.want != g_look.shown; ++i) {
        if (!(game::me() == g_look.me)) {  // another character now
            if (!g_look.shown.empty()) lookBack();
            g_look.want.clear();
            g_look.job = false;
            return lookDone();
        }
        const Plan want = g_look.want;
        if (want.empty()) lookBack();
        else lookPut(want), g_look.shown = want;
        WAIT(0);
    }
    g_look.job = false;
    if (g_look.ending && g_look.want == g_look.shown) lookDone();
}
// Worker fiber: a gun still owed its own parts, now that its character is played.
void owedJob() {
    const Kit k = g_owed.kit;
    const Ped me = game::me();
    Kit now;
    int failed = 0;
    g_owed.job = false;
    const int copy = copyAt(me, k.weapon, g_owed.copy);
    OnCopy only(copy < 0 ? -1 : copy);
    const auto own = [&] { return copy != -2 && sameKit(now, k) && looseFinishes(me, k.weapon).empty(); };
    if (copy != -2 && readKit(me, k.weapon, &now) && !own()) {
        g_showing = true;
        const int changed = applyKit(me, k, &failed);
        g_showing = false;
        if (changed) redraw(me, k.weapon);
        readKit(me, k.weapon, &now);
    }
    if (own()) {
        util::log("workshop: %08X has its own parts again", k.weapon);
        dropKept(g_owed.slot, k);
    } else if (++g_owed.tries < 4) {
        g_owed.at = util::now() + 2.0;
        return;
    } else {
        util::notify(keepSafe(k) ? "The gun kept a part it was only shown. How it was is in Saved Weapons" : "The gun kept a part it was only shown. Saved Weapons is full: free a slot and how it was goes in it");
    }
    g_owed = Owed{};
    lookClear();
}
// A setup that found Saved Weapons full: in it once there's a slot.
void unkeptTick() {
    if (g_unkept.empty() || util::now() < g_unkeptAt || jobs::busy()) return;
    g_unkeptAt = util::now() + 3.;
    const bool was = g_kept;
    keepSetup(g_unkept.front());
    const bool in = g_kept;
    g_kept = was;
    if (!in) return;
    g_unkept.erase(g_unkept.begin());
    if (g_look.shown.empty()) lookClear();
    util::notify("The gun's setup that was waiting is in Saved Weapons now");
}
void owedTick() {
    if (!g_owed.kit.weapon || g_owed.job || g_look.on || util::now() < g_owed.at || jobs::busy()) return;
    if (!game::exists(game::me()) || whoNow() != g_owed.who || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return;
    g_owed.at = util::now() + 1.0;
    g_owed.job = jobs::post("Putting the gun back", owedJob);
}
void lookPump() {
    if (!g_look.on || g_look.job) return;
    if (g_look.want == g_look.shown) {
        if (g_look.ending) lookDone();
        return;
    }
    if (util::now() < g_look.again) return;
    g_look.again = util::now() + 1.0;  // the queue was full
    g_look.job = jobs::post("Showing it on the gun", lookJob);
    if (g_look.job) g_look.again = 0.;
}
// Worker fiber, before something you chose goes on: what was only shown elsewhere on the gun goes back.
void lookSettle(uint32_t weapon, const Plan& plan) {
    if (!g_look.on || g_look.weapon != weapon) return;
    g_look.want.clear();
    if (g_look.shown.empty()) return;
    Plan both;
    for (const auto& e : g_look.shown)  // the same choice: left on
        if (std::find(plan.begin(), plan.end(), e) != plan.end()) both.push_back(e);
    if (both.empty()) return lookBack();
    lookPut(both);
    g_look.shown = both;
}
// Worker fiber, after it: that's how the gun is now.
void lookKept(uint32_t weapon) {
    if (!g_look.on || g_look.weapon != weapon) return;
    Kit now;
    if (game::me() == g_look.me && readKit(game::me(), weapon, &now)) g_look.kept = now;
    g_look.want.clear();
    g_look.shown.clear();
    lookClear();
}
}  // namespace

// Worker fiber: round a job of another page's that changes the gun (Saved Weapons, a unique variant).
void lookBefore(uint32_t weapon) { lookSettle(weapon, {}); }
void lookAfter(uint32_t weapon) {
    lookKept(weapon);
    Plan all;
    if (const WmWeapon* g = findGun(weapon))
        for (uint16_t i = 0; i < g->count; ++i) all.push_back({g->first + i, 0});
    syncPicks(weapon, all);
}
uint32_t pageWeapon() { return g_weapon; }

void gunRows(ui::Menu& m, uint32_t weapon) {
    if (g_weapon != weapon) g_weapon = weapon, g_pick.clear();
    buildGun(m);
}
static const LookRow* lookAt(int menu, int index) {
    const auto p = g_lookRows.find(menu);
    if (p == g_lookRows.end()) return nullptr;
    const auto r = p->second.find(index);
    return r == p->second.end() || !g_pick.count(r->second.key) ? nullptr : &r->second;
}
std::string rowAt(int menu, int index) {
    const LookRow* r = lookAt(menu, index);
    return r ? r->focus : std::string();
}
long long rowChoice(int menu, int index) {
    const LookRow* r = lookAt(menu, index);
    return r ? ((long long)(menu) << 32) | ((long long)(index) << 16) | g_pick[r->key] : -1;
}
void lookBegin(uint32_t weapon) {
    if (g_look.on && g_look.weapon == weapon) {
        g_look.ending = false;
        return;
    }
    // Not while the last gun's parts go back, or a job is still changing this one.
    if (g_look.on || util::now() < g_look.again || jobs::busy() || (g_owed.kit.weapon == weapon && g_owed.who == whoNow())) return;
    const Kit first = g_look.me == game::me() ? g_look.first : Kit{};
    const auto firsts = g_look.firsts;
    g_look = Look{};
    g_look.me = game::me();
    if (!findGun(weapon) || !readKit(g_look.me, weapon, &g_look.kept)) {
        g_look.again = util::now() + 1.0;
        return;
    }
    g_look.weapon = weapon;
    g_look.who = whoNow();
    g_look.first = first.weapon == weapon ? first : g_look.kept;
    if (first.weapon == weapon) {
        g_look.firsts = firsts;
    } else {
        for (int i : carriedCopies(g_look.me, weapon)) {
            OnCopy only(i);
            Gun gun;
            Kit k;
            if (readGun(g_look.me, weapon, &gun) && readKit(g_look.me, weapon, &k)) g_look.firsts.push_back({{gun.guid[0], gun.guid[1]}, k});
        }
    }
    g_look.on = true;
    util::log("workshop: %08X: %s", weapon, encodeKit(g_look.kept).c_str());
}
void lookRow(int menu, int index, bool rested) {
    if (!g_look.on || g_look.ending || g_weapon != g_look.weapon) return;
    if (menu != g_look.menu || index != g_look.index) {
        // A list left without Enter is back on what the gun has.
        const WmWeapon* g = findGun(g_look.weapon);
        for (uint16_t i = 0; g && g_look.key && i < g->count; ++i) {
            const WmSlot& s = kWmSlots[g->first + i];
            const auto it = g_pick.find(g_look.key);
            if (s.slot == g_look.key && it != g_pick.end()) it->second = currentChoice(s, choicesOf(s));
        }
        g_look.menu = menu, g_look.index = index;
        g_look.want.clear();
    }
    const LookRow* r = lookAt(menu, index);
    g_look.key = r ? r->key : 0;
    if (!r) {
        g_look.want.clear();
    } else if (rested) {
        Plan p = r->plan(g_pick[r->key]);
        p.erase(std::remove_if(p.begin(), p.end(), [](const auto& e) {
            const std::vector<uint32_t> held = heldIn(kWmSlots[e.first].slot);
            return held.empty() ? !e.second : held[0] == e.second;
        }), p.end());
        g_look.want = p;
    }
}
// Worker fiber: every carried copy as it was when the workshop opened. False: not all of it went back (that's in Saved Weapons).
static bool putFirst(const Ped& me, uint32_t weapon) {
    const Kit first = g_look.first;
    const auto firsts = g_look.firsts;
    const std::vector<int> copies = carriedCopies(me, weapon);
    struct Back { int copy; Kit kit; };
    std::vector<Back> back;  // each copy its own setup, told by its GUID; a fresh one Kerosene swapped them for has the first's
    int failed = 0;
    bool all = true, others = false;
    for (int i : copies) {
        OnCopy only(copies.size() == 1 ? -1 : i);
        Gun gun;
        if (!readGun(me, weapon, &gun)) { all = false, others = true; continue; }
        const auto f = std::find_if(firsts.begin(), firsts.end(), [&](const auto& e) { return e.first == std::make_pair(gun.guid[0], gun.guid[1]); });
        if (f != firsts.end()) back.push_back({i, f->second});
        else if (freshOne(gun) && std::any_of(firsts.begin(), firsts.end(), [](const auto& e) { return freshFor(e.first); })) back.push_back({i, first});
        else others = true;  // you got it since: left alone
    }
    const auto went = [&](const Kit& k) {
        Kit now;
        if (!failed && readKit(me, weapon, &now) && sameKit(now, k)) return;  // that reads one copy, `failed` is every one's
        keepSafe(k);
        all = false;
    };
    if (!back.empty() && !others && std::all_of(back.begin(), back.end(), [&](const Back& b) { return sameKit(b.kit, back[0].kit); })) {
        applyKit(me, back[0].kit, &failed);  // on all of them
        went(back[0].kit);
    } else {
        for (const Back& b : back) {
            if (!stillMe(me)) return keepSafe(first), false;
            OnCopy only(b.copy);
            g_showing = true;
            applyKit(me, b.kit, &failed);
            g_showing = false;
            went(b.kit);
        }
    }
    for (const auto& f : firsts)  // a different one that isn't there anymore
        if (std::none_of(back.begin(), back.end(), [&](const Back& b) { return sameKit(b.kit, f.second); })) keepSafe(f.second), all = false;
    return all;
}
void lookOriginal() {
    if (!g_look.on) return util::notify("The workshop hasn't read the gun yet");
    const uint32_t weapon = g_look.weapon;
    jobs::post("Putting the gun back", [weapon] {
        if (!g_look.on || g_look.weapon != weapon) return;
        g_look.want.clear();
        const Ped me = game::me();
        const bool same = me == g_look.me, ok = same && putFirst(me, weapon);
        if (same) redraw(me, weapon);
        else keepSafe(g_look.first);
        const bool waits = std::any_of(g_unkept.begin(), g_unkept.end(), [&](const Kit& u) { return u.weapon == weapon; });
        lookAfter(weapon);
        util::notify(ok ? "The gun is as it was when the workshop opened" : waits ? "Not every part went back. Saved Weapons is full: free a slot and how the gun was goes in it" : "Not every part went back. How the gun was is in Saved Weapons");
        ui::refresh();
    });
}
void lookEnd() {
    if (!g_look.on || g_look.ending) return;
    if (g_look.key) lookRow(-1, -1, false);  // its list, back
    g_look.want.clear();
    g_look.menu = g_look.index = -1;
    g_look.ending = true;
}
void lookTick() {
    lookPump();
    owedTick();
    unkeptTick();
}
bool lookBusy() { return g_look.job; }
// After a reload in the middle of it: the gun as it was before a part was shown.
void lookRecover() {
    util::Ini ini;
    if (!ini.load(util::dataDir() + kStateFile)) return;
    Kit k;
    g_lookSaved = ini.get("workshop_kit", "");
    if (g_lookSaved.empty()) return;
    if (!decodeKit(g_lookSaved, &k)) return lookSave("");
    if (ini.get("workshop_session", "") == util::gameSessionId()) {
        g_owed.kit = k, g_owed.at = util::now() + 1.0;
        g_owed.who = g_lookSavedWho = uint32_t(strtoul(ini.get("workshop_who", "0").c_str(), nullptr, 16));
        if (const std::string c = ini.get("workshop_copy", ""); c.size() == 32)
            for (int i = 0; i < 2; ++i) g_owed.copy[i] = g_lookSavedCopy[i] = strtoull(c.substr(size_t(i) * 16, 16).c_str(), nullptr, 16);
        return;
    }
    // The game was closed meanwhile, and can have saved the gun with the part on. Not put on by itself: that was another session.
    const bool safe = keepSafe(k);
    util::log("workshop: the game closed while a part was shown on %08X; the gun had %s", k.weapon, g_lookSaved.c_str());
    util::notify(safe ? "The game closed while a part was only shown: how the gun was is in Saved Weapons" : "The game closed while a part was only shown. Saved Weapons is full: free a slot and how the gun was goes in it");
    lookClear();
}

bool customizable(uint32_t w) { return findGun(w) != nullptr; }

// ---- Kits: a weapon's setup 1:1 (Saved Loadouts, Saved Weapons) ----
bool readKit(const Ped& p, uint32_t weapon, Kit* out) {
    *out = Kit{};
    out->weapon = weapon;
    const WmWeapon* g = findGun(weapon);
    Gun gun;
    if (!g || !readGun(p, weapon, &gun)) return false;
    if (const Part* b = basePart(gun)) out->base = b->item;
    if (const uint32_t v = wornVariant(gun)) out->base = v;  // 0.15.0 (#413): the one it wears
    for (uint16_t i = 0; i < g->count; ++i) {
        const WmSlot& s = kWmSlots[g->first + i];
        uint32_t on = 0;
        for (const Part& pt : gun.parts)
            if (pt.slot == s.slot && pt.fitted && inUse(gun, pt)) on = pt.item;
        out->slots.push_back({s.slot, on});
    }
    return true;
}
std::string encodeKit(const Kit& k) {
    std::string s = util::fmt("%08X:%08X:", k.weapon, k.base);
    for (size_t i = 0; i < k.slots.size(); ++i) s += util::fmt("%s%08X=%08X", i ? "," : "", k.slots[i].first, k.slots[i].second);
    return s;
}
bool decodeKit(const std::string& s, Kit* out) {
    *out = Kit{};
    const std::vector<std::string> f = util::split(s, ':');
    if (f.size() < 2) return false;
    out->weapon = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
    out->base = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
    if (f.size() > 2)
        for (const std::string& pr : util::split(f[2], ','))
            if (const size_t eq = pr.find('='); eq != std::string::npos)
                out->slots.push_back({uint32_t(strtoul(pr.substr(0, eq).c_str(), nullptr, 16)), uint32_t(strtoul(pr.substr(eq + 1).c_str(), nullptr, 16))});
    return out->weapon != 0;
}
std::string kitText(const Kit& k) {
    const WmWeapon* g = findGun(k.weapon);
    int parts = 0, fins = 0;
    for (const auto& [slot, part] : k.slots) {
        if (!part || !g) continue;
        for (uint16_t i = 0; i < g->count; ++i)
            if (kWmSlots[g->first + i].slot == slot) {
                bool dflt = false;  // a slot's own default part isn't "a part"
                const WmSlot& s = kWmSlots[g->first + i];
                for (uint16_t q = 0; s.palette < 0 && q < s.count; ++q) dflt |= kWmParts[s.first + q].hash == part && (kWmParts[s.first + q].flags & 1);
                if (!dflt) (s.finish ? fins : parts) += 1;
            }
    }
    std::string t;
    if (g && k.base && k.base != g->basePart) t = i18n::tr("unique variant");
    if (parts) t += (t.empty() ? "" : ", ") + util::fmt(i18n::tr(parts == 1 ? "%d part" : "%d parts").c_str(), parts);
    if (fins) t += (t.empty() ? "" : ", ") + util::fmt(i18n::tr(fins == 1 ? "%d finish" : "%d finishes").c_str(), fins);
    return t.empty() ? i18n::tr("stock") : t;
}
// Worker fiber: the base part first (a unique variant, or the standard one back: in the gun's own slot), then every slot.
// 0.14.2 (#345): the gun is read once, and again only after a part went on or off (a fit can change what the other
// slots hold); it read the whole gun again for every slot, 10 to 15 times a weapon, without a WAIT between them, and a
// loadout ran 2 s in one frame. A WAIT follows every read and every fit, so no stretch of it holds the frame.
static int applyKitOn(const Ped& p, const Kit& k, int* failedOut) {
    const WmWeapon* g = findGun(k.weapon);
    int changed = 0, failed = 0;
    if (!g) return 0;
    Gun gun;
    if (!readGun(p, k.weapon, &gun)) {
        if (failedOut) *failedOut = 1;
        return 0;
    }
    WAIT(0);
    bool stale = false;  // a part went on or off since the gun was read
    const Part* b = basePart(gun);
    // 0.15.0 (#413): against the base part it wears; a unique variant goes on last, since a part brings the standard one back.
    const uint32_t variant = weapons::isVariant(k.weapon, k.base) ? k.base : 0;
    const uint32_t wears = wornVariant(gun) ? wornVariant(gun) : b ? b->item : 0;
    if (!variant && k.base && g->baseSlot && wears != k.base) {
        const std::string r = fit(p, k.weapon, k.base, g->baseSlot);
        (r.empty() ? changed : failed) += 1;
        stale = true;
        WAIT(0);
    }
    for (const auto& [slot, part] : k.slots)
        for (uint16_t i = 0; i < g->count; ++i) {
            const int si = g->first + i;
            if (kWmSlots[si].slot != slot) continue;
            if ((g_damaged || g_stuck) && g_mayTry) {  // the rest goes on the fresh copy (applyKit)
                ++failed;
                break;
            }
            if (stale) {
                const bool read = readGun(p, k.weapon, &gun);
                WAIT(0);
                if (!read) {  // gone meanwhile: what's left can't be checked
                    ++failed;
                    break;
                }
                stale = false;
            }
            uint32_t on = 0;
            for (const Part& pt : gun.parts)
                if (pt.slot == slot && pt.fitted && inUse(gun, pt)) on = pt.item;
            // A finish taken off by an older version is still in its slot, unfitted, and shows (#465): off for good.
            bool leftover = false;
            for (const Part& pt : gun.parts) leftover |= !part && !on && kWmSlots[si].finish && pt.slot == slot && inUse(gun, pt);
            if (on == part && !leftover) break;
            if (!(game::me() == p)) {  // setSlot works on the character you are: another one now
                ++failed;
                break;
            }
            (setSlot(k.weapon, kWmSlots[si], part, nullptr).empty() ? changed : failed) += 1;
            stale = true;
            WAIT(0);
            break;
        }
    if (variant && g->baseSlot && readGun(p, k.weapon, &gun) && wornVariant(gun) != variant) {
        const std::string r = fit(p, k.weapon, variant, g->baseSlot);
        (r.empty() ? changed : failed) += 1;
        WAIT(0);
    }
    if (failedOut) *failedOut = failed;
    return changed;
}
// 0.15.0 (#413): on every carried copy, as Customize Weapons fits a part. Each give adds a copy (a loadout gives its guns),
// and the one in your hands can be any of them: in game, a KZ-59 had three, the first got the parts and another was held.
// The counts are one gun's, the most any copy needed.
namespace {
int applyKitAll(const Ped& p, const Kit& k, int* failedOut) {
    int changed = 0, failed = 0;
    onEveryCarriedCopy(k.weapon, [&] {
        int no = 0;
        changed = std::max(changed, applyKitOn(p, k, &no));
        failed = std::max(failed, no);
    });
    util::log("wmods: setup on %08X: %zu carried copies, %d changed, %d not taken", k.weapon, carriedCopies(p, k.weapon).size(), changed, failed);
    if (failedOut) *failedOut = failed;
    return changed;
}
}  // namespace
// The same; when a finish slot can't be emptied, on a fresh copy of the gun.
int applyKit(const Ped& p, const Kit& k, int* failedOut) {
    const bool safe = stillMe(p) && weapons::onPed(p, k.weapon) && !undo::wheelLent(k.weapon);
    const bool hands = safe && weapons::inHand(p) == k.weapon;
    Trying trying(safe);
    g_stuck = g_damaged = false;
    int failed = 0;
    int changed = applyKitAll(p, k, &failed);
    if (safe && g_showing && g_stuck && !g_damaged) {  // the slots after it still, on the gun there is
        Trying off(false);
        changed = std::max(changed, applyKitAll(p, k, &failed));
    } else if (safe && (g_stuck || g_damaged)) {
        g_showing = false, g_forceCopy = -1;  // every copy is part of this
        int no = 0, kept = -1;
        bool given = false;
        const int r = freshCopy(p, k.weapon, k, hands, &no, &given, &kept);
        if (r == 0) {  // none: what else goes on, on the one there is
            Trying off(false);
            changed = std::max(changed, applyKitAll(p, k, &failed));
        }
        if (r > 0) {
            changed = std::max(changed, 1), failed = no;
            if (!no) dropKept(kept, k);
            else if (g_kept) util::notify("%s: %s", weapons::label(k.weapon).c_str(), i18n::tr("not every part went back on. Its setup is in Saved Weapons").c_str());
        }
        if (r < 0) {
            changed = 0, failed = std::max(failed, 1);
            util::notify("%s: %s", weapons::label(k.weapon).c_str(), stopText(r == -1 ? "lost" : "unsure").c_str());
        }
    }
    if (failedOut) *failedOut = failed;
    return changed;
}

int buildMenu() {
    g_menu = ui::create("Customize Weapons", "weapon_customize");
    g_gunMenu = ui::create("Weapon", "weapon_customize_gun");
    g_finishMenu = ui::create("Finishes", "weapon_finishes");
    g_buildsMenu = ui::create("Game Builds", "weapon_builds");
    g_aboutMenu = ui::create("About This Weapon", "weapon_about");
    ui::get(g_buildsMenu).remember = false;
    ui::get(g_aboutMenu).remember = false;
    ui::get(g_buildsMenu).rebuild = [](ui::Menu& m) {
        const WmWeapon* g = findGun(g_weapon);
        const int gi = gunIndex(g_weapon);
        m.title = weapons::label(g_weapon) + " - " + i18n::tr("Game Builds");
        if (!g) return;
        readNow();
        int n = 0;
        for (const WmBuild& b : kWmBuilds) {
            if (b.weapon != gi) continue;
            ++n;
            const auto [head, all] = buildText(*g, b);
            const uint32_t w = g_weapon;
            const WmBuild bb = b;
            const std::string label = util::fmt("%d. %s", n, head.c_str());
            m.action(label, util::fmt(i18n::tr("Fits this whole setup (the rest stock): %s.").c_str(), all.c_str()), [w, bb, n] {
                if (const WmWeapon* gg = findGun(w)) setupJob(w, buildPlan(*gg, bb), util::fmt(i18n::tr("Game Build %d").c_str(), n));
            });
            if (!g_owned) m.na();
        }
    };
    ui::get(g_aboutMenu).rebuild = [](ui::Menu& m) {
        const int gi = gunIndex(g_weapon);
        m.title = weapons::label(g_weapon) + " - " + i18n::tr("About");
        if (gi < 0) return;
        const WmInfo& f = kWmInfo[gi];
        auto text = [&m](const char* label, const char* v, const char* desc) {
            if (v && *v) m.info(label, desc, [s = std::string(v)] { return i18n::tr(s.c_str()); });
        };
        text("Class", f.cls, "What the shop calls it.");
        text("Maker", f.maker, "Who makes it.");
        text("Caliber", f.caliber, "The round it fires.");
        text("Firing Mode", f.mode, "How it fires.");
        if (f.clip) m.info("Magazine", "Rounds in a magazine as it comes (magazine parts change it).", [c = f.clip] { return util::fmt("%d", c); });
        if (f.ammoMax) m.info("Most Ammo", "The most ammo of its kind you can carry.", [c = f.ammoMax] { return util::fmt("%d", c); });
        if (f.hit > 0) m.info("Damage per Hit", "The game's base damage of one hit, before headshots, armour and falloff.",
                              [d = f.hit] { return util::fmt("%.0f", d); });
        if (f.reach > 0) m.info("Range", "How far its shots reach.", [r = f.reach] { return util::fmt("%.0f m", r); });
        if (f.accuracy || f.damage || f.handling || f.range) {
            auto bar = [](int v) { return util::fmt("%d / 100", v); };
            m.info("Shop: Accuracy", "The gun shop's bar, before parts.", [b = bar(f.accuracy)] { return b; });
            m.info("Shop: Damage", "The gun shop's bar, before parts.", [b = bar(f.damage)] { return b; });
            m.info("Shop: Handling", "The gun shop's bar, before parts.", [b = bar(f.handling)] { return b; });
            m.info("Shop: Range", "The gun shop's bar, before parts.", [b = bar(f.range)] { return b; });
        }
        if (g_owned) {
            const WmWeapon* g = findGun(g_weapon);
            if (g) {
                const Totals t = totalsOf(*g, g_gun);
                m.info("Your Parts Add", "What the fitted parts add or take away, as the shop counts them.",
                       [t] { const std::string s = statText(t.handling, t.accuracy, t.range); return s.empty() ? i18n::tr("Nothing (stock)") : s; });
            }
        }
    };
    g_regionMenu = ui::create("Finish", "weapon_finish_region");
    g_setupsMenu = ui::create("Saved Weapons", "weapon_setups");
    g_savedPage = ui::create("Saved Weapon", "weapon_saved");
    g_saveAsPage = ui::create("Save Weapon in Hand As...", "weapon_save_as");
    g_allMenu = ui::create("Every Weapon", "weapon_customize_all");
    for (int id : {g_gunMenu, g_finishMenu, g_regionMenu, g_setupsMenu, g_savedPage, g_saveAsPage}) ui::get(id).remember = false;
    ui::get(g_allMenu).copies = true;  // the weapons again: Search All finds them as weapons, not as these links
    ui::get(g_gunMenu).rebuild = buildGun;
    ui::get(g_finishMenu).rebuild = buildFinishes;
    ui::get(g_regionMenu).rebuild = buildRegion;
    ui::get(g_menu).rebuild = [](ui::Menu& m) {
        const Ped me = game::me();
        const uint32_t h = held(me);
        if (customizable(h)) {
            const std::string name = weapons::label(h);
            m.link("Weapon in Hand", g_gunMenu, "The weapon you're holding: its parts, finishes, unique variants and setups.",
                   [h] { g_weapon = h; g_pick.clear(); })
                .val([name] { return name; });
        } else {
            m.info("Weapon in Hand", "Hold a firearm (or a knife, a bat...) to customize it here.", [] { return i18n::tr("None"); });
        }
        for (uint32_t w : weapons::carriedList(me))
            if (customizable(w) && w != h) gunRow(m, w, i18n::tr("Carried"));
        m.link("Every Weapon", g_allMenu, "Every weapon with parts or finishes (85). Ones you don't have can be "
                                          "given from there.")
            .val([] { return util::fmt("%zu", std::size(kWmWeapons)); });
        m.action("Search Weapons", "Find a weapon that takes parts by typing its name, and open its page here.", [] { search::openIn("Customize Weapons"); })
            .val([] { return std::string("/"); });
        m.link("Saved Weapons", g_setupsMenu, "Up to 200 weapons saved exactly (parts, finishes, unique variant). "
               "Enter puts one back, giving it first if needed.").val([] {
            loadSaved();
            return util::fmt("%d", usedSlots());
        });
        gunplayRows(m);
    };
    // Search All (0.13.0): the weapons that take parts, by name, each opening its Customize Weapons page.
    search::addSource("Customize Weapons", [](ui::Menu& m, const std::string& q) {
        const std::string l = util::lower(util::trim(q));
        if (l.empty()) return;
        std::vector<std::pair<std::string, uint32_t>> hits;
        for (const WmWeapon& g : kWmWeapons) {
            const std::string nm = weapons::label(g.weapon);
            if (!nm.empty() && util::lower(nm).find(l) != std::string::npos) hits.push_back({nm, g.weapon});
        }
        std::sort(hits.begin(), hits.end());
        for (const auto& h : hits) gunRow(m, h.second, "");
    }, {}, false);  // Everything already lists these weapons (as Weapons): only through Look In or Search Weapons
    ui::get(g_allMenu).rebuild = [](ui::Menu& m) {
        std::vector<std::pair<std::string, uint32_t>> all;
        for (const WmWeapon& g : kWmWeapons) all.push_back({weapons::label(g.weapon), g.weapon});
        std::sort(all.begin(), all.end());
        for (const auto& [name, w] : all)
            if (!name.empty()) gunRow(m, w, "");
    };
    ui::get(g_setupsMenu).rebuild = [](ui::Menu& m) {
        loadSaved();
        m.action("Save Weapon in Hand...", "Saves the weapon in your hands exactly as it is (parts, finishes, unique "
                 "variant) in the first free slot.", [] {
            const uint32_t w = held(game::me());
            if (!customizable(w)) return util::notify("Hold the weapon you want to save first");
            const int slot = freeSlot();
            if (slot < 0) return util::notify(g_wCount < kWMax ? "Every slot is used: Add More Slots, or Save Weapon in Hand As... over one"
                                                               : "All 200 slots are used: Save Weapon in Hand As... over one");
            ui::textInput("Name this weapon:", weapons::label(w), [slot, w](const std::string& s) { saveWeaponInto(slot, w, s); });
        });
        m.link("Save Weapon in Hand As...", g_saveAsPage, "Into a slot you pick, replacing what's there.");
        for (int i = 0; i < g_wCount; ++i)
            if (!g_saved[size_t(i)].empty()) savedRow(m, i);
        m.info("Free Slots", "Saved weapons are kept in Kerosene\\weapons_saved.ini.",
               [] { return util::fmt("%d / %d", g_wCount - std::min(g_wCount, usedSlots()), g_wCount); });
        if (g_wCount < kWMax)
            m.action("Add More Slots", util::fmt(i18n::tr("10 more weapon slots (%d now, up to %d).").c_str(), g_wCount, kWMax), [] {
                g_wCount = std::min(kWMax, g_wCount + 10);
                storeSaved();
                ui::refresh();
            });
    };
    ui::get(g_saveAsPage).rebuild = [](ui::Menu& m) {
        loadSaved();
        for (int i = 0; i < g_wCount; ++i) {
            const Saved& sv = g_saved[size_t(i)];
            m.action(sv.empty() ? util::fmt(i18n::tr("%d. (empty)").c_str(), i + 1) : util::fmt("%d. %s", i + 1, sv.name.c_str()),
                     sv.empty() ? i18n::tr("Saves the weapon in your hands here.") : i18n::tr("Replaces this one with the weapon in your hands."), [i] {
                const uint32_t w = held(game::me());
                if (!customizable(w)) return util::notify("Hold the weapon you want to save first");
                const std::string def = g_saved[size_t(i)].empty() ? weapons::label(w) : g_saved[size_t(i)].name;
                ui::textInput("Name this weapon:", def, [i, w](const std::string& s) {
                    saveWeaponInto(i, w, s);
                    ui::pop();
                });
            });
        }
    };
    ui::get(g_savedPage).rebuild = [](ui::Menu& m) {
        loadSaved();
        if (g_savedSel < 0 || g_savedSel >= kWMax || g_saved[size_t(g_savedSel)].empty()) return;
        const Saved& sv = g_saved[size_t(g_savedSel)];
        m.title = sv.name;
        m.action("Put It On", "Equips the weapon exactly as saved: parts, finishes and unique variant (given first "
                              "if needed).",
                 [] { putOnJob(g_savedSel); });
        m.action("Overwrite With It As It Is Now", "Saves this weapon again as you have it now.", [] {
            const Saved& cur = g_saved[size_t(g_savedSel)];
            saveWeaponInto(g_savedSel, cur.kit.weapon, cur.name);
        });
        const uint32_t w = sv.kit.weapon;
        m.link("Customize It", g_gunMenu, "Its page in Customize Weapons.", [w] { g_weapon = w; g_pick.clear(); });
        m.action("Rename...", "Give it a new name.", [] {
            ui::textInput("New name:", g_saved[size_t(g_savedSel)].name, [](const std::string& s) {
                const std::string n = cleanSaveName(s);
                if (n.empty() || g_savedSel < 0 || g_saved[size_t(g_savedSel)].empty()) return;
                g_saved[size_t(g_savedSel)].name = n;
                storeSaved();
                ui::refresh();
            });
        });
        m.action("Delete", "Press twice to empty this slot.", [] {
            const double t = util::now();
            if (t > g_wDeleteArmed) { g_wDeleteArmed = t + 3.0; return util::notify("Press Delete again to confirm"); }
            g_wDeleteArmed = 0;
            const std::string n = g_saved[size_t(g_savedSel)].name;
            g_saved[size_t(g_savedSel)] = Saved{};
            g_savedSel = -1;
            storeSaved();
            util::notify("Deleted \"%s\"", n.c_str());
            ui::pop();
        });
        // what's on it, slot by slot
        const WmWeapon* g = findGun(w);
        if (g && sv.kit.base && sv.kit.base != g->basePart)
            m.info("Unique Variant", "", [b = sv.kit.base, n = std::string(i18n::nameHash("weapon", sv.kit.base, ""))] {
                return n.empty() ? util::fmt("%08X", b) : n;
            });
        for (const auto& [slot, part] : sv.kit.slots) {
            if (!g || !part) continue;
            for (uint16_t i = 0; i < g->count; ++i) {
                const WmSlot& s = kWmSlots[g->first + i];
                if (s.slot != slot) continue;
                const Choices c = choicesOf(s);
                std::string name;
                for (size_t k = 0; k < c.hash.size(); ++k)
                    if (c.hash[k] == part) name = c.name[k];
                const std::string label = s.finish ? i18n::tr(kindPart(s.kind, true)) + " " + i18n::tr(kindPart(s.kind, false))
                                                   : i18n::tr(kindPart(s.kind, false));
                m.info(label, "", [name] { return name; });
            }
        }
    };
    // Favorites: = on a saved weapon puts it on Favorites > Saved Weapons.
    favorites::addKind("weapon_setup", "Saved Weapons", "Your favorite saved weapons: Enter puts one on, exactly as saved.",
                       [](ui::Menu& m, const std::string& id) {
        loadSaved();
        const int i = atoi(id.c_str()) - 1;
        if (i < 0 || i >= kWMax || g_saved[size_t(i)].empty()) return false;
        savedRow(m, i);
        return true;
    });
    return g_menu;
}
}  // namespace wmods
