// Kerosene - Item Spawner (Spawner > Item Spawner, 0.13.0, issue #17): any item the game has, into your inventory, by
// name, category or search, so a missed collectible, card, magazine or story item comes back without unlocking
// everything else.
//
// The list (items_catalog.inc, tools/re/gen_items.py) is the game's own item catalog: 1,627 items of the kinds a story
// character keeps, in 15 categories, the STAKS cards by their subject and the hunting carcasses by animal, with the
// catalog's names in each language the game has. research/items/CATALOG.md has the audit.
//
// Giving: the game's own purchase transaction with no price (wallet::addItems: ReSerendipity's #223, as Gamen0ut's #236
// uses it; works in game, 15 Dec: STAKS cards and a business card), to Jason or Lucia, whose inventory is saved with the
// game: what lands stays. The game finds the slot (cards, story items and documents in their pockets). Have: the game's
// own quantity of it (a stack counts as many as it holds). Thanks also to badswine (#131), Maxello1 (#122), realKarasu
// (#98) and AC-Storm-YT (#125), whose transaction work this stands on.
// Collection (EXP): the game's collectable registry (_COLLECTABLE_GET_CATEGORY / _GET_NUM_FOUND / _INCREMENT_NUM_FOUND,
// read in game_scarlett_master.exe 1.0.2.1: a hash table looked up by a 32-bit key, each entry an object with its own
// found count; an unknown key does nothing and answers 0). The key is the collectable's own id, not the item it is
// (0.15.1: asked with the item, it answered 0 for every one of them). Only an item it knows is marked found, once (never
// counted up twice). Missing Only hides what you have and what the registry has as found.
// UI fiber (menu callbacks, the counts: natives without waits); gives on the worker fiber.
#include "kerosene.h"
#include "search_text.h"

#include <cstdlib>
#include <cstring>

namespace items {
namespace {
#include "items_catalog.inc"

constexpr int kCatCount = int(sizeof(kItemCats) / sizeof(kItemCats[0]));
constexpr size_t kItemCount = sizeof(kItems) / sizeof(kItems[0]);
constexpr uint64_t kCollCategory = 0xE5A161098DA2AD0Dull;   // _COLLECTABLE_GET_CATEGORY(id) -> its category, 0 unknown
constexpr uint64_t kCollFound = 0xB2C37E9607C2C225ull;      // _COLLECTABLE_GET_NUM_FOUND(id)
constexpr uint64_t kCollAddFound = 0x0C793668C159D1A9ull;   // _COLLECTABLE_INCREMENT_NUM_FOUND(id, n)
constexpr uint64_t kCollItem = 0x102D596C28D54642ull;       // (id) -> the item it is, -1 unknown
constexpr uint64_t kCountWithItem = 0x0368842118780FA2ull;  // _INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, item, bool) -> quantity
constexpr double kHaveFresh = 1.5;                          // seconds a count of your inventory is kept
constexpr size_t kSearchMost = 200, kSearchAllMost = 60;

int catIndex(const char* name) {
    for (int i = 0; i < kCatCount; ++i)
        if (!strcmp(kItemCats[i], name)) return i;
    return -1;
}
const int kCatCards = catIndex("STAKS Cards"), kCatStory = catIndex("Story Items"), kCatHunting = catIndex("Hunting & Wildlife"),
          kCatHidden = catIndex("Hidden & Unused");
bool expCat(int c) { return c == kCatStory || c == kCatHunting || c == kCatHidden; }

// What each category is (its link's description), by its name in items_catalog.inc.
const char* catDesc(int c) {
    static const struct { const char* cat; const char* desc; } kDesc[] = {
        {"STAKS Cards", "Every STAKS trading card (sports stars, comics, celebrities...), by who's on it, in each of "
                        "its colors."},
        {"Treasures & Relics", "Treasures to find: relics, doubloons, meteorites, the pocket watch and the rest."},
        {"Magazines & Comics", "Magazines and comics, issue by issue."},
        {"Books & Movies", "Books to read and the movies."},
        {"Notes, Photos & Letters", "Notes, letters, photos, maps, logbooks and clipboards found around the world."},
        {"Memberships & Passes", "Gym and club memberships, passes, tickets, waivers and cards."},
        {"Valuables & Watches", "Watches, rings, necklaces, chains, phones and data to sell."},
        {"Story Items", "Items missions hand you. Outside their mission they may do nothing or confuse it: save "
                        "first."},
        {"Food & Drink", "Food, drinks and snacks."},
        {"Health & Boosts", "Health kits, adrenaline, smokes and the other boosts."},
        {"Tools & Lures", "Lockpicks, jammers, the Key Cloner, the parachute, fishing lures and the other tools."},
        {"Contraband & Cash", "Drugs, marked bills, bags of cash and gold."},
        {"Hunting & Wildlife", "Hunted animals, Ruined, Good or Pristine, as hunting gives them, to sell."},
        {"Supplies & Salvage", "Paint, fuel, car batteries and other supplies."},
        {"Hidden & Unused", "In the game's files with no name of their own: they may do nothing."},
    };
    for (const auto& d : kDesc)
        if (!strcmp(d.cat, kItemCats[c])) return d.desc;
    return "";
}

std::string catName(int c) { return i18n::name("category", kItemCats[c], kItemCats[c]); }
std::string shownName(const CatItem& it) { return i18n::nameHash("item", it.hash, it.name); }
std::string groupName(int g) { return i18n::name("item_group", kItemGroups[g], kItemGroups[g]); }
const CatItem* findItem(uint32_t h) {
    for (const CatItem& it : kItems)
        if (it.hash == h) return &it;
    return nullptr;
}

bool g_missingOnly = false, g_markFound = true;
int g_amount = 1;
int g_cat = 0, g_group = 0;
size_t g_set = 0;
int g_main = -1, g_catPage = -1, g_groupPage = -1, g_resultsPage = -1, g_setsPage = -1, g_setPage = -1, g_collectPage = -1;
std::string g_query;
std::vector<const CatItem*> g_results;

// ---- what you have ------------------------------------------------------------------------------------------------
// How many you have: the game's own quantity (_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID, the item's quantity
// in the whole inventory: a stack counts as many as it holds), else the records under your character (inv::counts).
std::unordered_map<uint32_t, int> g_have;
double g_haveAt = -1e9;
bool g_haveOk = false;
int g_invId = -1;
int quantity(int invId, uint32_t h) {
    if (invId == -1 || !game::nativeOk(kCountWithItem)) return -1;
    const long long q = vh::invoke<long long>(kCountWithItem, invId, h, FALSE);
    return q < 0 ? 0 : int(std::min<long long>(q, 999999));
}
void refreshHave(bool force = false) {
    const double now = util::now();
    if (!force && now - g_haveAt < kHaveFresh) return;
    g_haveAt = now;
    g_invId = wardrobe::inventoryOf(game::me());
    g_haveOk = inv::counts(game::me(), &g_have);
}
int have(uint32_t h) {
    const int q = g_haveOk ? quantity(g_invId, h) : -1;
    if (q >= 0) return q;
    const auto it = g_have.find(h);
    return it == g_have.end() ? 0 : it->second;
}

// ---- the game's collection ----------------------------------------------------------------------------------------
// 0.15.1: the registry knows each collectable by an id of its own (1,642 of them in 1.0.2.1, and none is an item's hash).
// The game has a native for the item of an id, but none for the ids of an item or for the list of them. So the ids are read
// from the registry's table, once the story has filled it, and the game says which item each one is.
#if defined(_WIN32) && defined(_MSC_VER)
constexpr uint64_t kRegistryRva = 0x09DC62B8;  // -> the registry: chains of {id, collectable, next} at +0x48, +0x50 of them
constexpr uint64_t kLookupRva = 0x0154F340;    // the game looking an id up: the address and the layout are in these bytes
constexpr uint8_t kLookupSig[] = {
    0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x05, 0x6A, 0x6F, 0x87, 0x08, 0x44, 0x8B, 0x48, 0x50, 0x45, 0x85, 0xC9,
    0x74, 0x66, 0x41, 0x89, 0xC8, 0x89, 0xD3, 0x48, 0x8B, 0x48, 0x48, 0x31, 0xD2, 0x44, 0x89, 0xC0, 0x41, 0xF7, 0xF1, 0x48, 0x8B,
    0x14, 0xD1, 0x31, 0xC0, 0x48, 0x85, 0xD2, 0x74, 0x24, 0x31, 0xC0, 0x44, 0x39, 0x02, 0x74, 0x0B, 0x48, 0x8B, 0x52, 0x10};
template <class T> T peek(uint64_t address) { return *reinterpret_cast<const T*>(address); }  // only inside __try
// The ids, at most `most`; 0 before the story has loaded, -1 where this isn't 1.0.2.1's code. Only reads, guarded (no C++
// objects: SEH).
int registryIds(uint32_t* ids, int most) {
    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!base || getGameVersion() != KEROSENE_GAME_BUILD) return -1;
    __try {
        if (memcmp(reinterpret_cast<const void*>(base + kLookupRva), kLookupSig, sizeof kLookupSig) != 0) return -1;
        const uint64_t registry = peek<uint64_t>(base + kRegistryRva);
        const uint64_t chains = registry ? peek<uint64_t>(registry + 0x48) : 0;
        const uint32_t count = chains ? peek<uint32_t>(registry + 0x50) : 0;
        int n = 0;
        for (uint32_t c = 0; c < count; ++c)
            for (uint64_t node = peek<uint64_t>(chains + c * 8ull); node && n < most; node = peek<uint64_t>(node + 0x10))
                ids[n++] = peek<uint32_t>(node);
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return -1;
}
#else
int registryIds(uint32_t* ids, int most) {  // the simulator has no game memory: the test's own list
    const int n = std::min(most, int(simIds.size()));
    std::copy(simIds.begin(), simIds.begin() + n, ids);
    return n;
}
#endif

bool g_collRead = true;  // false: the ids aren't where 1.0.2.1 has them
bool collOk() {
    return g_collRead && game::nativeOk(kCollCategory) && game::nativeOk(kCollFound) && game::nativeOk(kCollAddFound) &&
           game::nativeOk(kCollItem);
}
std::unordered_map<uint32_t, std::vector<uint32_t>> g_collIds;  // item -> its ids (some have several: the meteorites)
const std::vector<uint32_t>& idsOf(uint32_t h) {
    static const std::vector<uint32_t> none;
    static double again = 0;
    if (g_collIds.empty() && util::now() >= again && collOk()) {
        again = util::now() + 2.0;
        std::vector<uint32_t> ids(8192);
        const int n = registryIds(ids.data(), int(ids.size()));
        g_collRead = n >= 0;
        for (int i = 0; i < n; ++i) {
            const uint32_t item = vh::invoke<uint32_t>(kCollItem, ids[size_t(i)]);
            if (item && item != ~0u) g_collIds[item].push_back(ids[size_t(i)]);  // not every collectable is an item
        }
        if (n < 0) util::log("items: the game's collection isn't where 1.0.2.1 has it: nothing shows as found");
        else if (n) util::log("items: the game's collection: %d collectables, %zu different items", n, g_collIds.size());
    }
    const auto it = g_collIds.find(h);
    return it == g_collIds.end() ? none : it->second;
}
uint32_t collCategory(uint32_t h) {  // 0: the registry doesn't have it
    const std::vector<uint32_t>& ids = idsOf(h);
    return ids.empty() ? 0 : vh::invoke<uint32_t>(kCollCategory, ids[0]);
}
int collFound(uint32_t h) {  // under any of its ids
    for (const uint32_t id : idsOf(h))
        if (const int n = vh::invoke<int>(kCollFound, id)) return n;
    return 0;
}
// Marked found once: never counted up past 1 by Kerosene. True if it counts as found now.
bool markFound(uint32_t h) {
    if (!collCategory(h)) return false;
    if (collFound(h) > 0) return true;
    vh::invoke<void>(kCollAddFound, idsOf(h)[0], 1);
    const int n = collFound(h);
    util::log("items: %08X marked found in the collection (category %08X): %d", h, collCategory(h), n);
    return n > 0;
}
bool missing(const CatItem& it) { return have(it.hash) == 0 && collFound(it.hash) == 0; }

std::string haveText(uint32_t h) {
    const int n = have(h);
    std::string s = n > 1 ? util::fmt(i18n::tr("Have x%d").c_str(), n) : n ? i18n::tr("Have") : std::string();
    if (collFound(h) > 0) s += (s.empty() ? "" : ", ") + i18n::tr("Found");
    return s;
}

// ---- giving ---------------------------------------------------------------------------------------------------------
// Worker fiber. The game's own purchase transaction, without a price (wallet::addItems, from ReSerendipity's #223 as
// Gamen0ut's #236 uses it for the consumables in the same pockets slot): a transaction, one change per item in the slot
// the game finds for it, one commit. Read in game_scarlett_master.exe 1.0.2.1 (research/items/CATALOG.md):
// VI_GIVE_ITEM_TO_PED_ASYNC only reaches the weapon inventory (its submit, 0x2EE4C60, is the weapon inventory's), so anything else is
// accepted (status 5) and dropped; it stays as the last try (weapon parts, tools). The result is the game's own quantity.
const char* addItemsResult(int r) {
    switch (r) {
        case 0: return "committed";
        case 1: return "inventory not ready";
        case 2: return "no transaction";
        case 3: return "nothing to commit (no slot for it)";
        case 4: return "fault";
        case -1: return "not usable on this build";
        case -2: return "no inventory query";
        case -3: return "not in this build";
        default: return "?";
    }
}
int anywhere(int invId, const uint64_t root[2], uint32_t h, inv::Found* where = nullptr) {
    inv::Found f;
    int n = 0;
    inv::findUnder(invId, root, h, &f, 0, &n);
    if (where) *where = f;
    return n;
}
std::string giveNow(uint32_t h, int amount, bool mark) {
    if (std::string gone; failsafe::inventoryGone(&gone)) return i18n::tr(gone);  // 0.15.5 (#454)
    const Ped p = game::me();
    // -1 is "no inventory"; a story character's id can be any other value, negative ones too (Jason's is 0xC0000003).
    const int invId = wardrobe::inventoryOf(p);
    if (invId == -1) return i18n::tr("Only Jason and Lucia keep items: be one of them (Model Changer > Restore Original Character)");
    const CatItem* it = findItem(h);
    const std::string nm = it ? shownName(*it) : util::fmt("0x%08X", h);
    amount = std::max(1, amount);
    uint64_t root[2] = {};
    const bool haveRoot = inv::rootOf(invId, root);
    // How many there are: the game's quantity, else the records.
    auto howMany = [&]() { const int q = quantity(invId, h); return q >= 0 ? q : haveRoot ? anywhere(invId, root, h) : 0; };
    const int had = howMany();
    const int foundBefore = collFound(h);
    int now = had;
    const char* how = nullptr;
    std::string why;
    bool anyTaken = false;
    auto waitFor = [&]() {
        for (int frame = 0; frame < 45; frame += 5) {
            now = howMany();
            if (now > had) return true;
            for (int w = 0; w < 5; ++w) WAIT(0);
        }
        return false;
    };
    // The purchase transaction: `amount` changes of one each, in one commit.
    std::vector<uint32_t> batch(size_t(std::min(amount, 25)), h);
    int kept = 0, refused = 0;
    const int r = wallet::addItems(p, batch.data(), int(batch.size()), &kept, &refused);
    util::log("items: add %08X x%d through the game's transaction: %s (%d in, %d without a slot)", h, amount,
              addItemsResult(r), kept, refused);
    if (r == 0) {
        anyTaken = true;
        if (waitFor()) how = "transaction";
    } else if (r == -3 && simGive) {  // the simulator: no game to call
        anyTaken = simGive(h, amount, &why);
        if (anyTaken && waitFor()) how = "transaction";
    } else if (r != -3 && r != -1) {
        why = addItemsResult(r);
    }
    if (!how && !(r == -3 && simGive)) {  // the weapon inventory's give: weapon parts and tools land through it
        const uint64_t none[2] = {0, 0};
        const bool taken = vspawn::giveQuantity(p, none, h, amount, 1, &why);
        util::log("items: give %08X x%d (weapon inventory): %s", h, amount, taken ? "taken" : why.c_str());
        anyTaken = anyTaken || taken;
        if (taken && waitFor()) how = "weapon inventory";
    }
    refreshHave(true);
    const int foundAfter = collFound(h);
    inv::Found at;
    if (haveRoot && now > had) anywhere(invId, root, h, &at);
    util::log("items: give %08X x%d: have %d -> %d%s; collection %08X found %d -> %d; under %08X in slot %08X", h, amount, had,
              now, how ? util::fmt(" (landed: %s)", how).c_str() : " (landed nowhere)", collCategory(h), foundBefore, foundAfter,
              at.parentItem, at.slot);
    if (!anyTaken)
        return util::fmt(i18n::tr("The game didn't take %s (%s)").c_str(), nm.c_str(), why.empty() ? "?" : why.c_str());
    std::string msg;
    if (now > had) msg = util::fmt(i18n::tr("%s: in your inventory").c_str(), nm.c_str());
    else if (foundAfter > foundBefore) return util::fmt(i18n::tr("%s: the game counted it as found in its collection (it keeps no item for it)").c_str(), nm.c_str());
    else return util::fmt(i18n::tr("%s: the game took it but it isn't in your inventory (the log says more)").c_str(), nm.c_str());
    if (mark && collCategory(h)) {
        if (markFound(h)) msg += i18n::tr(", and found in the game's collection");
        else msg += i18n::tr(" (the game's collection didn't count it)");
    }
    return msg;
}
void giveJob(uint32_t h, std::string nm) {
    const int amount = g_amount;
    const bool mark = g_markFound;
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [h, amount, mark] {
        util::notify("%s", giveNow(h, amount, mark).c_str());
        ui::refresh();  // Have, and Missing Only's rows
    });
}

// ---- rows -------------------------------------------------------------------------------------------------------------
std::string rowDesc(const CatItem& it) {
    const int c = it.cat;
    const char* note = c == kCatStory ? "A mission item: outside its mission it may do nothing or confuse it (save "
                                        "first)."
                     : c == kCatHidden ? "In the game's files with no name of its own: it may do nothing."
                     : c == kCatHunting ? "A hunted animal, as hunting gives it (not checked in game)."
                                        : nullptr;
    return i18n::tr(note ? note : "Into your inventory.") + util::fmt(" (0x%08X)", it.hash);
}
void itemRow(ui::Menu& m, const CatItem& it) {
    const uint32_t h = it.hash;
    const std::string nm = shownName(it);
    m.action(nm, rowDesc(it), [h, nm] { giveJob(h, nm); }).val([h] { return haveText(h); }).thing("item", util::fmt("%08X", h));
    if (expCat(it.cat)) m.exp();
}
// Items of a category in a group (0: none), as listed; Missing Only filtered.
struct Tally { int total = 0, mine = 0, shown = 0; };
Tally tally(int cat) {
    Tally t;
    for (const CatItem& it : kItems) {
        if (it.cat != cat) continue;
        ++t.total;
        const bool miss = missing(it);
        t.mine += !miss;
        t.shown += !g_missingOnly || miss;
    }
    return t;
}

void buildCategory(ui::Menu& m) {
    if (g_cat < 0 || g_cat >= kCatCount) return;
    refreshHave();
    m.title = catName(g_cat);
    int lastGroup = -1;
    for (size_t i = 0; i < kItemCount; ++i) {
        const CatItem& it = kItems[i];
        if (it.cat != g_cat) continue;
        if (!it.group) {
            if (!g_missingOnly || missing(it)) itemRow(m, it);
            continue;
        }
        if (it.group == lastGroup) continue;  // a group's items are next to each other (the list is sorted so)
        lastGroup = it.group;
        const int g = it.group;
        Tally t;
        std::string names;
        int listed = 0;
        for (size_t j = i; j < kItemCount && kItems[j].group == g && kItems[j].cat == g_cat; ++j) {
            const bool miss = missing(kItems[j]);
            ++t.total;
            t.mine += !miss;
            t.shown += !g_missingOnly || miss;
            if (listed < 4) names += (names.empty() ? "" : ", ") + shownName(kItems[j]), ++listed;  // a few, then a count
        }
        if (t.total > listed) names += util::fmt(i18n::tr(" and %d more").c_str(), t.total - listed);
        if (!t.shown) continue;
        if (t.total == 1) { itemRow(m, it); continue; }
        const std::string v = util::fmt("%d / %d", t.mine, t.total);
        m.link(groupName(g), g_groupPage, names, [g] { g_group = g; }).val([v] { return v; });
        if (expCat(g_cat)) m.exp();
    }
    if (m.items.empty()) m.info("Nothing Missing", g_missingOnly ? "You have everything here (Missing Only is on)." : "");
}
void buildGroup(ui::Menu& m) {
    refreshHave();
    m.title = groupName(g_group);
    for (const CatItem& it : kItems)
        if (it.group == g_group && it.cat == g_cat && (!g_missingOnly || missing(it))) itemRow(m, it);
    if (m.items.empty()) m.info("Nothing Missing", "You have every one of these (Missing Only is on).");
}

// Every word in the item's name (in your language or English) or its group's. The names, folded (search_text.h), are
// kept per language (built on the first search, again after a language change), so typing doesn't redo 1,627 of them a key.
std::vector<std::string> g_haystack;
std::string g_haystackLang;
bool matches(const CatItem& it, const std::vector<std::string>& words) {
    if (words.empty()) return false;
    if (g_haystack.empty() || g_haystackLang != i18n::language()) {
        g_haystackLang = i18n::language();
        g_haystack.clear();
        g_haystack.reserve(kItemCount);
        for (const CatItem& x : kItems) {
            std::string h = searchtext::fold(shownName(x)) + "\n" + searchtext::fold(x.name);
            if (x.group) h += "\n" + searchtext::fold(groupName(x.group)) + "\n" + searchtext::fold(kItemGroups[x.group]);
            g_haystack.push_back(std::move(h));
        }
    }
    const std::string& h = g_haystack[size_t(&it - kItems)];
    for (const std::string& w : words)
        if (h.find(w) == std::string::npos) return false;
    return true;
}
std::vector<std::string> wordsOf(const std::string& text) {
    return searchtext::terms(searchtext::fold(util::trim(text)));
}
void runSearch() {
    g_results.clear();
    const std::vector<std::string> words = wordsOf(g_query);
    for (const CatItem& it : kItems)
        if (matches(it, words) && g_results.size() < kSearchMost) g_results.push_back(&it);
}
void buildResults(ui::Menu& m) {
    refreshHave();
    m.title = g_query.empty() ? i18n::tr("Search Results") : g_query;
    for (const CatItem* it : g_results)
        if (!g_missingOnly || missing(*it)) itemRow(m, *it);
    if (m.items.empty()) m.info("No results", g_results.empty() ? "Nothing by that name: try part of it (\"gold\", \"issue\", \"doubloon\")."
                                                                 : "You have all of them (Missing Only is on).");
}

// ---- Collections (0.15.1) -------------------------------------------------------------------------------------------
// The game's collection by its own sets (a collectable's category), and what you miss of them given: a set, every card, or
// all of it. Missing means the same as in Missing Only, and Mark Found in Collection applies.
// The card sets of 1.0.2.1 by the name on their cards. The other sets have none and go by their first item.
constexpr struct { uint32_t id; const char* name; } kSetNames[] = {
    {0x9B43798Cu, "1998 Ed Comics"},           {0x9A753087u, "Backyard American Mania"},
    {0x55F2B609u, "Cabaret"},                  {0x37AACDEBu, "Deck Hedz"},
    {0x3CD75889u, "Ed Comics"},                {0xEB907D34u, "Jack of Hearts"},
    {0xACE19ADEu, "Liberty City Penetrators"}, {0xD1560387u, "Liberty City Swingers"},
    {0x407D0D25u, "Liberty City Wrath"},       {0x625A514Bu, "Los Santos Corkers"},
    {0xC8CBCEF0u, "Los Santos Panic"},         {0x22A9E522u, "Los Santos Pounders"},
    {0xA8F0C2A4u, "Vice City"},                {0x7022DE09u, "Vice City Club de Fútbol"},
    {0x9F5CB6BBu, "Vice City Flamingos"},      {0x391ABA4Au, "Vice City Manatees"},
    {0x5858C849u, "Vice City Narcos"},
};
using ItemList = std::vector<const CatItem*>;
struct CollSet { uint32_t id; const char* name; ItemList items; };
// Made once, when the game has its collection: the named sets first, then the rest as their items are listed.
const std::vector<CollSet>& sets() {
    static std::vector<CollSet> all;
    if (!all.empty()) return all;
    for (const auto& n : kSetNames) all.push_back({n.id, n.name, {}});
    for (const CatItem& it : kItems) {
        const uint32_t id = it.cat == kCatHidden ? 0 : collCategory(it.hash);
        if (!id) continue;
        auto s = std::find_if(all.begin(), all.end(), [id](const CollSet& x) { return x.id == id; });
        if (s == all.end()) s = all.insert(all.end(), CollSet{id, nullptr, {}});
        s->items.push_back(&it);
    }
    all.erase(std::remove_if(all.begin(), all.end(), [](const CollSet& x) { return x.items.empty(); }), all.end());
    return all;
}
std::string setName(const CollSet& s) {
    if (s.name) return s.name;
    const int more = int(s.items.size()) - 1;
    return shownName(*s.items[0]) + (more ? util::fmt(i18n::tr(" and %d more").c_str(), more) : std::string());
}
int missingOf(const ItemList& items) {
    return int(std::count_if(items.begin(), items.end(), [](const CatItem* it) { return missing(*it); }));
}

// What the Collect page is about: its title and the items. What you miss of them is worked out at Yes.
std::string g_collectName = "Collect", g_collectLast;  // g_collectLast: how the last run ended
ItemList g_collectItems;
bool g_collecting = false, g_collectStop = false;
int g_collectDone = 0, g_collectTotal = 0;

// Worker fiber; nullptr: all sent, else why it ended early. Ten to a transaction, and a pause after each: 529 items sent
// twenty at a time, 8 frames apart, were followed by a crash of the game after about 300 (its memory pools were 95% full).
// At this pace the same 529 went in, in a minute and a half.
const char* collectNow(const std::vector<uint32_t>& want, bool mark) {
    auto frames = [](int n) { while (n-- > 0) WAIT(0); };
    const int invId = wardrobe::inventoryOf(game::me());
    int busy = 0;
    for (size_t at = 0; at < want.size();) {
        if (g_collectStop) return "stopped";
        const Ped me = game::me();
        if (wardrobe::inventoryOf(me) != invId) return "the character changed";
        const int n = int(std::min<size_t>(10, want.size() - at));
        int kept = 0, refused = 0;
        int r = wallet::addItems(me, want.data() + at, n, &kept, &refused);
        if (r == -3 && simGive) {  // the simulator: no game to call
            std::string why;
            for (int i = 0; i < n; ++i) ++(simGive(want[at + size_t(i)], 1, &why) ? kept : refused);
            r = kept ? 0 : 3;
        }
        util::log("items: collect: %zu of %zu, then %d: %s (%d in, %d without a slot)", at, want.size(), n, addItemsResult(r),
                  kept, refused);
        if (r == 1 && ++busy < 20) {  // the inventory is busy: the same ones again in a moment
            frames(60);
            continue;
        }
        if (r == 3) return "the inventory has no room for them";
        if (r) return "the game doesn't take them, see ViceHook.log";
        frames(20);  // they land
        refreshHave(true);
        for (const size_t end = at + size_t(n); at < end; ++at) {
            if (!have(want[at])) continue;
            ++g_collectDone;
            if (!mark || collFound(want[at])) continue;  // the game may have counted it already
            markFound(want[at]);
            frames(1);
        }
        frames(at % 100 ? 30 : 120);
    }
    return nullptr;
}
void collect() {
    if (g_collecting) return util::notify("Already collecting: Stop Collecting ends it");
    refreshHave(true);
    if (g_invId == -1)
        return util::notify("Only Jason and Lucia keep items: be one of them (Model Changer > Restore Original Character)");
    std::vector<uint32_t> want;
    for (const CatItem* it : g_collectItems)
        if (missing(*it)) want.push_back(it->hash);
    if (want.empty()) return util::notify("%s: nothing is missing", g_collectName.c_str());
    g_collectDone = 0;
    g_collectTotal = int(want.size());
    g_collectStop = false;
    g_collecting = jobs::post("Collecting", [want, name = g_collectName, mark = g_markFound] {
        const char* why = collectNow(want, mark);
        g_collecting = false;
        g_collectLast = util::fmt(i18n::tr("%s: %d of %d collected").c_str(), name.c_str(), g_collectDone, g_collectTotal);
        if (why) g_collectLast += " (" + i18n::tr(why) + ")";
        util::notify("%s", g_collectLast.c_str());
        ui::refresh();
    });
    ui::refresh();
}
// Status is the first row, so Enter pressed twice on the way in collects nothing.
void buildCollect(ui::Menu& m) {
    refreshHave();
    m.title = g_collectName;
    m.info("Status", g_collectLast.empty() ? "How many you got so far, and how the last run ended." : g_collectLast,
           [] { return g_collecting ? util::fmt("%d / %d", g_collectDone, g_collectTotal) : std::string("-"); });
    m.action("Yes, Collect Them Now", util::fmt(i18n::tr("Puts the %d you're missing in your inventory, ten at a time (a hundred "
             "take about 20 seconds). It can't be undone: save first.").c_str(), missingOf(g_collectItems)), collect);
    m.action("Stop Collecting", "Stops after the ten on their way. What you have by then stays.", [] {
        if (!g_collecting) return util::notify("Nothing is being collected");
        g_collectStop = true;
    });
}
void collectRow(ui::Menu& m, const char* label, const std::string& title, const char* desc, const ItemList& items) {
    const std::string v = util::fmt("%d / %d", int(items.size()) - missingOf(items), int(items.size()));
    m.link(label, g_collectPage, desc, [title, items] { g_collectName = title; g_collectItems = items; }).val([v] { return v; });
}

void buildSets(ui::Menu& m) {
    refreshHave();
    ItemList all, cards;
    for (const CollSet& s : sets())
        for (const CatItem* it : s.items) {
            all.push_back(it);
            if (it->cat == kCatCards) cards.push_back(it);
        }
    if (all.empty()) {
        m.info("No Sets", collOk() ? "The game's collection is still empty: load your story first."
                                   : "The game's collection can't be read on this game build.");
        return;
    }
    collectRow(m, "Collect All Collectibles", i18n::tr("Collect All Collectibles"),
               "Every card, treasure, relic, doubloon and meteorite you're missing. It asks before it starts.", all);
    collectRow(m, "Collect All Cards", i18n::tr("Collect All Cards"), "Every STAKS card you're missing. It asks before it starts.",
               cards);
    for (size_t i = 0; i < sets().size(); ++i) {
        const CollSet& s = sets()[i];
        const int total = int(s.items.size()), miss = missingOf(s.items);
        if (g_missingOnly && !miss) continue;
        std::string names;
        for (int k = 0; k < std::min(total, 4); ++k) names += (k ? ", " : "") + shownName(*s.items[size_t(k)]);
        if (total > 4) names += util::fmt(i18n::tr(" and %d more").c_str(), total - 4);
        const std::string v = util::fmt("%d / %d", total - miss, total);
        m.link(setName(s), g_setPage, names, [i] { g_set = i; }).val([v] { return v; });
    }
}
void buildSet(ui::Menu& m) {
    if (g_set >= sets().size()) return;
    const CollSet& s = sets()[g_set];
    refreshHave();
    m.title = setName(s);
    collectRow(m, "Give the Missing Ones", m.title, "What you're missing of this set. It asks before it starts.", s.items);
    for (const CatItem* it : s.items)
        if (!g_missingOnly || missing(*it)) itemRow(m, *it);
}

void buildMain(ui::Menu& m) {
    refreshHave();
    m.action("Search Items", "Find any item as you type; part of a name is enough (\"doubloon\", \"issue\").", [] {
        ui::textInput(i18n::tr("Item name:"), g_query, [](const std::string& typed) {
            g_query = util::trim(typed);
            if (g_query.empty()) return;
            runSearch();
            ui::push(g_resultsPage);
        });
    }).val([] { return g_query; });
    m.toggle("Missing Only", &g_missingOnly, "Show only what you don't have and the game hasn't counted as found: "
             "what you missed.", [] { ui::refresh(); });
    m.integer("Amount", &g_amount, 1, 20, 1, "%d", "How many of each to give (food, drinks and other things that stack).");
    m.toggle("Mark Found in Collection", &g_markFound, "Also marks what you get as found in the game's collection, "
             "once, as picking it up would. Unlocks nothing else.").exp();
    for (int c = 0; c < kCatCount; ++c) {
        const Tally t = tally(c);
        const std::string v = util::fmt("%d / %d", t.mine, t.total);
        m.link(catName(c), g_catPage, catDesc(c), [c] { g_cat = c; }).val([v] { return v; });
        if (expCat(c)) m.exp();
    }
    m.link("Unique Weapon Variants", weapons::variantsMenu(), "The 130 one-of-a-kind weapons: shop exclusives, story "
           "signatures and ones named for who carries them.");
    m.link("Collections", g_setsPage, "The game's own sets of STAKS cards and treasures: what you're missing of each, and a "
           "way to get it. Mark Found in Collection applies.").markNew("0.15.1");
    m.action("Register What I Have", "Marks everything you carry that the collection hasn't counted yet as found. "
             "Gives and unlocks nothing.", [] {
        refreshHave(true);
        int n = 0, known = 0;
        for (const CatItem& it : kItems) {
            if (!have(it.hash) || !collCategory(it.hash)) continue;
            ++known;
            if (collFound(it.hash) == 0 && markFound(it.hash)) ++n;
        }
        util::log("items: register: %d of %d tracked items you have counted now", n, known);
        if (!collOk()) util::notify("This game build has no collection to register in");
        else if (!known) util::notify("Nothing you have is tracked by the game's collection");
        else util::notify("Registered %d (%d you have are tracked)", n, known);
        ui::refresh();
    }).exp();
    m.info("Items", "Every kind of item Jason and Lucia can keep, from the game's catalog. Have: how many you carry "
           "now.", [] { return util::fmt("%zu", kItemCount); });
    if (!g_haveOk) m.info("Your Inventory", "Can't be read: only Jason and Lucia keep items.", [] { return i18n::tr("none"); });
}
}  // namespace

std::function<bool(uint32_t, int, std::string*)> simGive;
std::vector<uint32_t> simIds;
const int& testAmount() { return g_amount; }

int buildMenu() {
    // Favorites (0.13.0): = on an item anywhere puts it on Favorites > Items, given from there as from its category.
    favorites::addKind("item", "Items", "Your favorite items: Enter adds one to your inventory (the Amount set in Item Spawner).",
                       [](ui::Menu& m, const std::string& id) {
        const CatItem* it = findItem(uint32_t(strtoul(id.c_str(), nullptr, 16)));
        if (!it) return false;
        itemRow(m, *it);
        return true;
    });
    g_main = ui::create("Item Spawner", "item_spawner");
    g_catPage = ui::create("Items", "item_category");
    g_groupPage = ui::create("Items", "item_group");
    g_resultsPage = ui::create("Search Results", "item_results");
    g_setsPage = ui::create("Collections", "item_collections");
    g_setPage = ui::create("Collection", "item_collection");
    g_collectPage = ui::create("Collect", "item_collect");
    ui::get(g_main).rebuild = buildMain;
    ui::get(g_catPage).rebuild = buildCategory;
    ui::get(g_groupPage).rebuild = buildGroup;
    ui::get(g_resultsPage).rebuild = buildResults;
    ui::get(g_setsPage).rebuild = buildSets;
    ui::get(g_setPage).rebuild = buildSet;
    ui::get(g_collectPage).rebuild = buildCollect;
    ui::get(g_setPage).noSearch = ui::get(g_collectPage).noSearch = true;  // their rows only mean something under their title
    // Search All (0.13.0): items by name, given as from the Item Spawner; More opens its own search with the text.
    search::addSource("Items", [](ui::Menu& m, const std::string& q) {
        const std::vector<std::string> words = wordsOf(q);
        if (words.empty()) return;
        refreshHave();
        size_t n = 0;
        for (const CatItem& it : kItems) {
            if (!matches(it, words)) continue;
            if (++n > kSearchAllMost) break;
            itemRow(m, it);
        }
    }, [](const std::string& q) {
        g_query = util::trim(q);
        runSearch();
        ui::push(g_resultsPage);
    });
    return g_main;
}

void off() { g_collectStop = true; }

// ---- Spawn by Hash ----------------------------------------------------------------------------------------------------
bool known(uint32_t h) { return findItem(h) != nullptr; }
std::string label(uint32_t h) {
    const CatItem* it = findItem(h);
    return it ? shownName(*it) : std::string();
}
std::string detail(uint32_t h) {
    const CatItem* it = findItem(h);
    if (!it) return std::string();
    return it->group ? catName(it->cat) + ", " + groupName(it->group) : catName(it->cat);
}
// 0.14.2 (#236): how many of an item the ped holds, by the game's own count (-1: not Jason or Lucia, or unreadable).
int heldCount(const Ped& p, uint32_t item) { return quantity(wardrobe::inventoryOf(p), item); }
void giveMe(uint32_t h) {
    const std::string nm = label(h).empty() ? util::fmt("0x%08X", h) : label(h);
    giveJob(h, nm);
}
std::vector<std::pair<uint32_t, std::string>> findItems(const std::string& text, size_t most) {
    std::vector<std::pair<uint32_t, std::string>> out;
    const std::vector<std::string> words = wordsOf(text);
    for (const CatItem& it : kItems) {
        if (out.size() >= most) break;
        if (matches(it, words)) out.emplace_back(it.hash, shownName(it));
    }
    return out;
}

// ---- lab --------------------------------------------------------------------------------------------------------------
// lab items: what the game's collection says about every item (tracked or not, its category, found), and your
// inventory's records against the inventory's own count native, for the log (research/items/CATALOG.md).
std::string scanLab() {
    refreshHave(true);
    int nodes = 0;
    std::unordered_map<uint32_t, int> c;
    inv::counts(game::me(), &c, &nodes);
    const int invId = wardrobe::inventoryOf(game::me());
    std::map<uint32_t, int> cats;
    int tracked = 0, found = 0, mine = 0;
    std::string ex;
    for (const CatItem& it : kItems) {
        const uint32_t cat = collCategory(it.hash);
        const int f = cat ? collFound(it.hash) : 0;
        const int n = have(it.hash);
        const auto rec = g_have.find(it.hash);
        const int records = rec == g_have.end() ? 0 : rec->second;
        if (cat) { ++tracked; ++cats[cat]; }
        found += f > 0;
        if (n) {
            ++mine;
            const int native = quantity(invId, it.hash);
            util::log("items: have %08X %s: quantity %d, records %d, collection %08X found %d", it.hash, it.name, native, records, cat, f);
        } else if (cat && tracked <= 40) {
            util::log("items: tracked %08X %s: category %08X, sub %08X, found %d", it.hash, it.name, cat,
                      vh::invoke<uint32_t>(0x99A897B09FAD4B21ull, idsOf(it.hash)[0]), f);
        }
        if (cat && ex.size() < 300) ex += util::fmt(" %s", it.name);
    }
    std::string catText;
    for (const auto& [k, v] : cats) catText += util::fmt(" %08X:%d", k, v);
    util::log("items: collection natives %s; %d of %zu items tracked (%s), %d found; you have %d; %d records read",
              collOk() ? "present" : "missing", tracked, kItemCount, catText.c_str(), found, mine, nodes);
    return util::fmt("items: %zu in the list; the collection tracks %d (%d found); you have %d (%d records read).%s", kItemCount,
                     tracked, found, mine, nodes, tracked ? (" e.g." + ex).c_str() : "");
}
std::string giveLab(uint32_t h, bool mark) { return giveNow(h, 1, mark); }
}  // namespace items
