// Kerosene - Skin (Wardrobe > Skin): skin tone, tan, every other kind of skin layer, wetness and sweat, on Jason, Lucia
// or the ped you became.
//
// The game's skin layers (pedskinappearance.zmt) are pieces like clothes, in categories by kind and part of the body,
// each with a strength of 0 to 100 that the game reads as it builds the skin. Every kind works the same way here, the
// tone and the tan too: a pick goes on, stays on, comes back after a restart for Jason and Lucia, and can be taken off
// or put back as the body had it. An NPC's look has skin layers of its own that aren't pieces: see "the look's layers".
//
// Data: skin_items.txt lists every layer with its category and the kits that define it (for looks::pinKit),
// skin_layer_numbers.txt each layer's number, skin_categories.txt and skin_tones.txt names and the tones' groups.
#include "kerosene.h"
#include "undo.h"
#include "version.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>

#if defined(_WIN32) && defined(_MSC_VER)
#include <tlhelp32.h>
#endif

namespace skin {
#if !defined(_MSC_VER)
std::map<uint32_t, int> simStrengths;  // tests only: item definitions, item -> strength
#endif

namespace {

// A text put together here, from its translated wording (a row's own label and description are translated by the menu).
template <class... A> std::string say(const char* f, A... a) { return util::fmt(i18n::tr(f).c_str(), a...); }
std::string tr(const char* s) { return i18n::tr(s); }


// ---- constants ---------------------------------------------------------------------------------

// Skin tone category.
constexpr uint32_t kToneCat = 0x2B7F9BC8u;

// Tanline categories: upper body, lower body, face.
constexpr uint32_t kTanCats[3] = {0xDAFC38D7u, 0x7DEF79EAu, 0x56B9E6B8u};
bool tanCat(uint32_t c) { return c == kTanCats[0] || c == kTanCats[1] || c == kTanCats[2]; }

constexpr const char* kTanParts[3] = {"Upper Body", "Lower Body", "Face"};
constexpr const char* kRegionNames[] = {"Upper Body", "Head", "Lower Body"};

constexpr uint32_t kNone = 0xFFFFFFFFu;  // a category Skin keeps empty

// Strength tag in a piece definition (AE947435).
constexpr uint32_t kStrengthTag = 0xAE947435u;

// ---- subcategory table -------------------------------------------------------------------------
// Each row is one "kind" of skin layer: its display name, the parent group, and its category hashes, one for each part
// of the body (upper body / head / lower body unless it names its own parts). 0: no layers there.

constexpr int kMaxParts = 9;
constexpr const char* kTorsoParts[kMaxParts] = {"Right Side", "Left Side", "Stomach"};
constexpr const char* kArmParts[kMaxParts] = {"Right Arm 1", "Right Arm 2", "Right Arm 3", "Right Arm 4", "Left Arm 1", "Left Arm 2", "Left Arm 3", "Left Arm 4", "Left Hand"};

struct SubCat {
    const char* name;
    const char* group;
    uint32_t cats[kMaxParts];
    const char* const* parts = kRegionNames;
    int page = -1;
};

// The groups, in menu order.
constexpr const char* kGroups[] = {
    "Pigmentation", "Complexion", "Injuries", "Environment", "Body Paint", "Special",
};
constexpr int kGroupCount = 6;

SubCat g_subCats[] = {
    // ---- Pigmentation ----
    {"Freckles",     "Pigmentation", {0x6B8CCA4Bu, 0x977963DFu, 0x5C4266FAu}},
    {"Moles",        "Pigmentation", {0xE52CCFE4u, 0x9DCAFACAu, 0xD9FD195Au}},
    {"Mottling",     "Pigmentation", {0xD8E6A04Cu, 0x13F0A23Fu, 0x84BBFE96u}},
    {"Liver Spots",  "Pigmentation", {0x9A87FA45u, 0x0C0F7B8Cu, 0x8ADA3404u}},
    {"Vitiligo",     "Pigmentation", {0xB7F1B845u, 0x422AB594u, 0x4C0DDB9Au}},
    // ---- Complexion ----
    {"Acne",         "Complexion",   {0x4DD613CDu, 0x98BF53E5u, 0}},
    {"Tired",        "Complexion",   {0,           0xB4FB53EBu, 0}},
    {"Blemish",      "Complexion",   {0x1695A1DEu, 0xD9388077u, 0x3D3727B6u}},
    {"Stretch Marks","Complexion",   {0x912221A2u, 0,           0x0884972Eu}},
    {"Body Hair",    "Complexion",   {0x4123FD21u, 0,           0x63F212BBu}},
    {"Pockmarks",    "Complexion",   {0,           0x0D0444DBu, 0}},
    {"Cellulite",    "Complexion",   {0,           0,           0x1F2D2638u}},
    {"Redness",      "Complexion",   {0x522444FAu, 0x44D4F837u, 0xAC71C6A9u}},
    {"Blush",        "Complexion",   {0,           0xF43D8A9Du, 0}},
    {"Eczema",       "Complexion",   {0x6826BC28u, 0x7A01F5DCu, 0xBE913665u}},
    {"Leather",      "Complexion",   {0x574AA143u, 0xF16CC6D9u, 0xBDA9F5ABu}},
    {"Blackhead",    "Complexion",   {0,           0xD6F9CC2Au, 0}},
    {"Detail",       "Complexion",   {0x2CBA01F1u, 0,           0}},
    // ---- Injuries ----
    {"Bruises",      "Injuries",     {0x40D9264Au, 0x9A4DDBBAu, 0xA4423CF4u}},
    {"Accidents",    "Injuries",     {0xFF8A872Cu, 0x685A0300u, 0xD6852E52u}},
    {"Scrapes",      "Injuries",     {0,           0xE0DABB22u, 0}},
    {"Blood",        "Injuries",     {0xFB5163A4u, 0x465C0192u, 0x4E548605u}},
    {"Cuts",         "Injuries",     {0,           0x475E41C6u, 0}},
    // The game's own scars_* layers are blotches, as burns leave them. The scars that are lines have categories the game's
    // files don't name, one or a few styles each: gang members wear them. Severe Burns (cs_raul) are open wounds.
    {"Burn Scars",   "Injuries",     {0x8FAF94B4u, 0x4DF80F3Au, 0x3C99DACAu}},
    {"Scars, Arms",  "Injuries",     {0x834701CBu, 0x4758F393u, 0xEFDBB318u, 0xA7D9CAF0u, 0x5349DE06u, 0x41983AA3u, 0xD7D99404u, 0xEFFC976Du, 0xB4C0E4BEu}, kArmParts},
    {"Scars, Torso", "Injuries",     {0x7900BAE7u, 0x6BAA89F8u, 0x106C0C58u}, kTorsoParts},
    {"Severe Burns", "Injuries",     {0x9FF7EF68u, 0x1C6AA108u, 0xF621D393u}},
    {"Damage",       "Injuries",     {0,           0x572E89A9u, 0}},
    // ---- Environment ----
    {"Dirt",         "Environment",  {0x372BA880u, 0x0F93A781u, 0x4BA99566u}},
    {"Peeling",      "Environment",  {0xD32F7503u, 0x103A5DD8u, 0x697E05C3u}},
    {"Mud",          "Environment",  {0x7EA19212u, 0xA8AE6803u, 0x7C30FD57u}},
    {"Sunburn",      "Environment",  {0x0CAF711Bu, 0x63C0F7BAu, 0xD5BF26C2u}},
    {"Spray Tan",    "Environment",  {0x1BC87520u, 0x9C7B6811u, 0xB3AF556Au}},
    {"Wetness Layers","Environment", {0x58ED0E60u, 0x2B0A99CEu, 0x0C674F6Eu}},
    // ---- Body Paint ----
    {"Standard",     "Body Paint",   {0x4FA7342Bu, 0xA7BC8111u, 0x2EBCA4DCu}},
    {"Hippi",        "Body Paint",   {0x250465A1u, 0x5BB3839Fu, 0xAB4D08C7u}},
    {"Narcos",       "Body Paint",   {0x22C1ABFAu, 0,           0x21E96CE5u}},
    // ---- Special ----
    {"Skin Doll",    "Special",      {0x4E9E55E1u, 0xC22DF922u, 0x1CF747ACu}},
    {"Cocaine",      "Special",      {0x42FC0227u, 0xFB276A6Du, 0}},
    {"Combo",        "Special",      {0x42C0027Au, 0x57C41EDEu, 0}},
};
constexpr int kSubCatCount = sizeof(g_subCats) / sizeof(g_subCats[0]);

// The categories of one kind, or of every kind in a group.
std::set<uint32_t> kindCats(int i) {
    std::set<uint32_t> out;
    for (const uint32_t c : g_subCats[i].cats)
        if (c) out.insert(c);
    return out;
}

std::set<uint32_t> groupCats(int group) {
    std::set<uint32_t> out;
    for (int i = 0; i < kSubCatCount; ++i)
        if (std::strcmp(g_subCats[i].group, kGroups[group]) == 0)
            for (const uint32_t c : kindCats(i)) out.insert(c);
    return out;
}

// All known category hashes (for identifying "uncategorised" items).
std::set<uint32_t> g_knownCats;
std::map<uint32_t, std::string> g_catNames;  // skin_categories.txt: names for categories the game's files don't name

// ---- data types --------------------------------------------------------------------------------

struct Piece {
    uint32_t cat = 0, item = 0;
    uint64_t lo = 0;
    uint32_t hi = 0;
    int gender = -1;
    int strength = -1;  // -1: none (a tone), or not known
    bool look = false;  // the look's own layer, not a piece of the body
};

struct SkinItem {
    uint32_t cat;
    uint32_t item;
    std::string kit;  // model name for pinning ("" = try without, "*" = always known, "0x..." = model key)
    std::vector<std::string> alts;  // other kits that define the item, tried when the first gives it no key
};

// What Skin holds a category at, for every kind of layer alike (tone and tan too).
struct Want {
    uint32_t item = 0;   // kNone: no layer here
    int strength = -1;   // -1: this kind has none (a tone)
    bool own = false;    // the look's own layer, worn by Skin in the look's place: not a change, so always kept on
};

// A pick from a menu list, put on a moment after the cursor stops (scrolling through a list puts on only the last).
struct Pending { uint32_t cat = 0, item = 0; int strength = -1; double at = 0; Ped who; uint64_t model = 0; bool worn = false; };  // worn: a strength, for a layer that's on
constexpr double kSettle = 0.35;
constexpr double kRedoAfterTone = 0.4;  // the layers go on again once the tone has stood this long

// ---- module state ------------------------------------------------------------------------------

bool g_loaded = false;
bool g_busy = false;
bool g_full = false;  // the game takes no more pieces (24 record limit)
bool g_noRoom = false;  // the last putOn was turned down by roomFor
// The list of records after the last pieces went on (roomFor): whose, how long, and Skin's added layers worn with it.
struct RoomMark { Ped ped; int records = 0, added = 0; };
RoomMark g_room;
std::set<uint32_t> g_packed;  // layers that share one record since the last pack
bool g_packBad = false;       // a pack freed nothing: not tried again on this body
bool g_twinPackBad = false;   // the same for the wardrobe's copies

// Data file items.
std::vector<SkinItem> g_items;
bool g_itemsLoaded = false;

// Menu pages.
int g_mainPage = -1;
int g_tanPage = -1;
int g_tonePage = -1;
int g_wetPage = -1;
int g_activePage = -1;
int g_presetPage = -1;
int g_groupPages[kGroupCount] = {};

// Preset slots.
constexpr int kPresetSlots = 15, kPresetMore = 5, kPresetMost = 100;  // as Wardrobe > Outfits
int g_presetSlots = kPresetSlots;
int g_presetSave = -1, g_presetDelete = -1;

// What Skin holds, by category: 0 Lucia, 1 Jason (both kept in skin.ini), 2 any other ped you are.
std::map<uint32_t, Want> g_want[3];
int g_jobLead = -1;            // whose changes the Skin job at work writes (-1: none is), and the ped it began on
Ped g_jobPed;
Ped g_wantPed;                 // the body, model and look g_want was last checked against
uint64_t g_wantModel = 0;
uint32_t g_wantLook = 0;
std::map<uint32_t, int> g_fails;  // by category: tries in a row that didn't hold
int g_missing = 0;
double g_keepNext = 0, g_keepNotBefore = 0, g_keepWait = 4.0, g_keepSteady = 0;
uint64_t g_keepWorn = 0, g_keepDress = 0;  // everything worn at the last look; the clothes when they last settled
double g_keepWornAt = 0, g_keepLook = 0;   // when what's worn last changed; when the slow check is due
double g_keepBodyAt = 0;                   // when this body was first seen: a new one gets a moment to be built
bool g_keepChanged = false;                // what's worn changed and hasn't been checked since
// A new tone went on: that body's layers go on again then, or once it's played again.
struct Redo { Ped who; uint64_t model; double at; };
std::vector<Redo> g_redo;

// Tan and tone pages.
int g_tanIdx[3] = {};
int g_tanStrength = 50;           // all parts
int g_tanPartStr[3] = {50, 50, 50};
int g_toneIdx = 0;
int g_toneGroupIdx = 0;
uint32_t g_toneActive = 0, g_toneSeen = 0;

// Menu picks waiting to be put on, by category.
std::map<uint32_t, Pending> g_pending;
Pending g_applying;  // the last one handed to the worker, while it's at work

// Wetness and sweat state.
float g_wetHeight = 0.0f;
float g_wetAmount = 0.0f;
bool g_wetLock = false;
float g_sweat = 0.0f;
bool g_sweatLock = false;
double g_wetLogAt = 0;         // when to log what the game has, after a change
Ped g_sweatPed;                // the ped whose sweat Skin holds: the game keeps it until it's told to let go
bool g_sweatHeld = false;
double g_sweatClearUntil = 0;  // sweat held at 0 until then, so the game's own sweat doesn't win right away

// The body's own skin, before Skin first changed it (Jason's and Lucia's are kept in skin.ini while a change is on).
Ped g_ownPed;
uint64_t g_ownModel = 0;
uint32_t g_ownLook = 0;
std::vector<Piece> g_own;
std::string g_ownSaved[2];
std::string g_ownNpc, g_ownNpcOf;  // another ped's, and which one: kept over a plugin reload, for this run of the game

// Kit pins (maintained in tick).
struct SkinPin { uint64_t model; double when; };
std::vector<SkinPin> g_skinPins;

// ---- path helpers ------------------------------------------------------------------------------

std::wstring path(const wchar_t* name) { return util::dataDir() + name; }

// ---- safe memory functions (MSVC SEH) ----------------------------------------------------------
// These use __try, which requires the function to have no C++ objects with destructors.

static bool safeCopy(void* dst, const void* src, size_t n) {
#if defined(_MSC_VER)
    __try { std::memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
#else
    (void)dst; (void)src; (void)n; return false;
#endif
}

template <class T> bool safeRd(uint64_t a, T& v) {
    return a > 0x10000 && safeCopy(&v, reinterpret_cast<const void*>(a), sizeof(T));
}

static bool safeWrite(uint64_t a, const void* src, size_t n) {
#if defined(_MSC_VER)
    __try { std::memcpy(reinterpret_cast<void*>(a), src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
#else
    (void)a; (void)src; (void)n; return false;
#endif
}

static bool gameBaseOk(uint64_t* out) {
    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0;
    if (!base || !safeRd(base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 ||
        !safeRd(base + pe + 8, stamp) || stamp != KEROSENE_GAME_BUILD) return false;
    *out = base;
    return true;
}

// ---- identity helpers --------------------------------------------------------------------------

bool storyLead(const Ped& p) {
    return game::exists(p) && p == game::me() && game::lead() >= 0;
}

int tanLead() {
    const int l = game::lead();
    return l == 1 ? 1 : (l == 0 ? 0 : 2);
}

// 0.15.5 (#494): someone whose clothes and body Kerosene never changes, or a lead in the look of one: not their skin either.
// The answer is kept for a quarter of a second: it's asked every frame.
bool leftAlone(const Ped& p) {
    static Ped who;
    static uint64_t model = 0;
    static double at = -1;
    static bool is = false;
    const double now = util::now();
    const uint64_t m = game::modelOf(p);
    if (at < 0 || now < at || now - at > 0.25 || !(p == who) || m != model) who = p, model = m, at = now, is = metaped::handsOff(p);
    return is;
}

bool eligible(const Ped& p) {
    return game::exists(p) && (storyLead(p) || metaped::bodyGender(p) >= 0) && !leftAlone(p);
}
const char* onlyOn(const Ped& p) { return leftAlone(p) ? metaped::kHandsOff : "Only on Jason, Lucia or human peds."; }

// Not while a shop menu of the game's is open where you stand either (0.15.5): it takes clothes off and puts them back.
bool safeNow() { return !wearlook::active() && !jobs::busy() && !nativeWardrobe::hereBusy(); }

// ---- category name helper (for Active Layers) -------------------------------------------------

std::string catName(uint32_t cat) {
    for (const SubCat& s : g_subCats)
        for (int p = 0; cat && p < kMaxParts; ++p)
            if (s.cats[p] == cat) return util::fmt("%s (%s)", tr(s.name).c_str(), tr(s.parts[p]).c_str());
    if (cat == kToneCat) return tr("Skin Tone");
    for (int p = 0; p < 3; ++p)
        if (cat == kTanCats[p]) return say("Tan (%s)", tr(kTanParts[p]).c_str());
    const auto n = g_catNames.find(cat);
    return n != g_catNames.end() ? n->second : tr("Other Layer");
}

// ---- item definition and strength --------------------------------------------------------------

static uint64_t callItemDef(uint64_t base, uint8_t table, uint32_t item) {
#if defined(_MSC_VER)
    __try {
        return reinterpret_cast<uint64_t (*)(uint8_t, uint32_t)>(base + 0x00065FB0ull)(table, item);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
#else
    (void)base; (void)table; (void)item; return 0;
#endif
}

int strengthIn(uint64_t base, uint8_t table, uint32_t item, int want) {
    const uint64_t def = callItemDef(base, table, item);
    uint32_t id = 0;
    uint64_t tags = 0;
    uint16_t n = 0;
    if (def < 0x10000 || !safeRd(def, id) || id != item ||
        !safeRd(def + 0x48, tags) || !safeRd(def + 0x50, n) || tags < 0x10000 || n > 64) return -1;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t key = 0, count = 0, v = 0;
        uint64_t at = 0;
        if (!safeRd(tags + i * 24ull, key)) return -1;
        if (key != kStrengthTag) continue;
        if (!safeRd(tags + i * 24ull + 0x0C, count) || count != 1 ||
            !safeRd(tags + i * 24ull + 0x10, at) || !safeRd(at, v) || v > 100) return -1;
        const uint32_t w = uint32_t(std::clamp(want, 0, 100));
        if (want >= 0 && w != v && !safeWrite(at, &w, sizeof w)) return -1;
        return int(v);
    }
    return -1;
}

int strengthRaw(uint32_t item, int want) {
#if !defined(_MSC_VER)
    if (const auto s = simStrengths.find(item); s != simStrengths.end()) {  // tests only
        const int v = s->second;
        if (want >= 0) s->second = std::clamp(want, 0, 100);
        return v;
    }
#endif
    uint64_t base = 0;
    const uint8_t sig[23] = {0x0F, 0xB6, 0xC1, 0x48, 0x8D, 0x0C, 0x40, 0xC1, 0xE1, 0x04, 0x48, 0x03,
                             0x0D, 0xFF, 0x06, 0xAF, 0x0A, 0xE9, 0x9A, 0xE4, 0xDB, 0x03, 0xCC};
    uint8_t b[sizeof sig] = {};
    if (!gameBaseOk(&base) || !safeCopy(b, reinterpret_cast<const void*>(base + 0x00065FB0ull), sizeof b) ||
        std::memcmp(b, sig, sizeof sig) != 0) return -1;
    int was = -1;
    for (uint8_t t = 0; t < 3; ++t) {
        const int v = strengthIn(base, t, item, want);
        if (v >= 0 && (was < 0 || (want >= 0 && was == want))) was = v;
    }
    return was;
}

// A strength lives in the item's definition, shared by every body: the first value is kept, Restore Original puts it back.
// skin.ini has it too, for this run of the game: a reload of the plugin leaves the definitions changed.
std::map<uint32_t, int> g_strOrig;
void saveIni();

// This run of the game: when its process started. "": not known.
std::string gameRun() {
#if defined(_MSC_VER)
    FILETIME made{}, gone{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &made, &gone, &kernel, &user)) return "";
    return util::fmt("%08X%08X", unsigned(made.dwHighDateTime), unsigned(made.dwLowDateTime));
#else
    return "sim";
#endif
}

bool g_off = false;  // Unload Kerosene: a job still at work changes nothing shared any more

int strengthOf(uint32_t item, int want = -1) {
    if (g_off) want = -1;
    if (want >= 0 && !g_strOrig.count(item)) {
        const int v = strengthRaw(item, -1);
        if (v >= 0) g_strOrig[item] = v, saveIni();
    }
    return strengthRaw(item, want);
}

// Every strength as the game had it. One that can't be written now is kept for the next try.
void strengthsBack() {
    for (auto it = g_strOrig.begin(); it != g_strOrig.end();) it = strengthRaw(it->first, it->second) >= 0 ? g_strOrig.erase(it) : std::next(it);
}

// ---- data loading ------------------------------------------------------------------------------

std::map<uint32_t, uint32_t> g_itemCat;  // item -> its category
std::set<uint32_t> g_skinCats;           // every skin layer category

bool skinCat(uint32_t cat) { return g_skinCats.count(cat) != 0; }

void loadItems() {
    if (g_itemsLoaded) return;
    g_itemsLoaded = true;
    g_items.clear();
    for (const std::string& l : util::readLines(path(L"skin_items.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        const std::vector<std::string> f = util::split(l, '|');
        if (f.size() < 2) continue;
        SkinItem si;
        si.cat = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
        si.item = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
        si.kit = f.size() >= 3 ? util::trim(f[2]) : "";
        if (f.size() >= 4)
            for (const std::string& a : util::split(f[3], ',')) {
                const std::string t = util::trim(a);
                if (!t.empty()) si.alts.push_back(t);
            }
        g_items.push_back(si);
        g_itemCat[si.item] = si.cat;
        g_skinCats.insert(si.cat);
    }
    for (const std::string& l : util::readLines(path(L"skin_categories.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        const std::vector<std::string> f = util::split(l, '|');
        if (f.size() >= 2) g_catNames[uint32_t(strtoul(f[0].c_str(), nullptr, 16))] = util::trim(f[1]);
    }
    // Build the known-categories set.
    g_knownCats.clear();
    g_knownCats.insert(kToneCat);
    for (int i = 0; i < 3; ++i) g_knownCats.insert(kTanCats[i]);
    for (int i = 0; i < kSubCatCount; ++i)
        for (const uint32_t c : kindCats(i)) g_knownCats.insert(c);
    util::log("skin: %zu items loaded from skin_items.txt, %zu categories known", g_items.size(), g_knownCats.size());
}

// Items in a category from the data file.
std::vector<uint32_t> itemsInCat(uint32_t cat) {
    std::vector<uint32_t> out;
    for (const SkinItem& si : g_items)
        if (si.cat == cat) out.push_back(si.item);
    return out;
}

// ---- the look on a ped --------------------------------------------------------------------------

uint64_t callMeta(uint64_t base, uint32_t ecs) {
#if defined(_MSC_VER)
    __try { return reinterpret_cast<uint64_t (*)(uint32_t)>(base + 0x00FE83B0ull)(ecs); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
#else
    (void)base; (void)ecs; return 0;
#endif
}

bool metaOk(uint64_t* base) {
    const uint8_t sig[24] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00,
                             0x75, 0x34, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x01};
    uint8_t b[sizeof sig] = {};
    return gameBaseOk(base) && safeCopy(b, reinterpret_cast<const void*>(*base + 0x00FE83B0ull), sizeof b) &&
           std::memcmp(b, sig, sizeof sig) == 0;
}

// ---- the look's layers, as the game reads them ---------------------------------------------------
// A look keeps its skin layers in two lists (outfit tags 37192355: layer numbers, AE947435: strengths) that every ped in
// that look shares. The game builds a body's skin (RVA 00FA1350) from both lists of the look, then those of the worn
// layers, read by two routines that are told whose body it is (the ped's MetaPed + 0xC8):
//   00FA1680 (body, tag, parts, out)  a tag's hashes; parts bit 0: the look, bit 1: the worn pieces
//   00FA1440 (body, tag, out)         a tag's numbers, look first, then the worn pieces, in the same order
// Skin wears a look's layers itself so they can be changed. The look's own then have to stop showing, on this body only:
// 00FA1680 is hooked, and in the copy it hands out for the body you are, the numbers of those layers are 0: no layer has
// that number, so the game skips them and both lists stay in step. A strength of 0 isn't enough: the game has room for
// only 1 to 4 layers of a kind on a part of the body (tan and sunburn together: 3) and drops the rest, and a layer that
// doesn't show takes a place too. The look's lists are never written, so no other ped in the look changes.

constexpr uint32_t kLayerTag = 0x37192355u;
constexpr uint64_t kReadHashes = 0x00FA1680ull, kReadNumbers = 0x00FA1440ull;
constexpr size_t kPatchLen = 16;
constexpr uint8_t kHashesSig[16] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48};
constexpr uint8_t kNumbersSig[16] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x18};

// Which layers of the look stay out of the skin of which body.
struct Hidden { uint64_t body; uint32_t n; uint32_t nums[64]; };
Hidden g_hidden = {};  // the hook reads it on the game's worker threads
int g_hookState = 0;   // 0 not tried, 1 in place, -1 can't be
volatile long g_builtMine = 0, g_builtOther = 0;

static bool codeIs(uint64_t a, const uint8_t* sig) {
    uint8_t b[kPatchLen] = {};
    return safeCopy(b, reinterpret_cast<const void*>(a), sizeof b) && std::memcmp(b, sig, sizeof b) == 0;
}

#if defined(_WIN32) && defined(_MSC_VER)
struct GameList { uint32_t cap; uint32_t n; uint32_t* at; };
using HashesFn = void(__fastcall*)(uint64_t, uint32_t, uint8_t, GameList*);
using NumbersFn = uint64_t(__fastcall*)(uint64_t, uint32_t, GameList*);

// The stub stays in the game for good and calls through cb, so Kerosene can be unloaded and loaded again (Insert):
// a new copy finds it by its address, kept in the process environment.
constexpr uint64_t kHookMagic = 0x314E494B534F524Bull;  // "KROSKIN1"
constexpr const char* kHookEnv = "KEROSENE_SKIN_HOOK2";
struct SkinHook {
    uint64_t magic;
    uint64_t target;
    void* volatile cb;    // HashesFn, or null: straight to the game's routine
    volatile LONG busy;   // threads that may be in our code
    uint32_t installed;
    uint64_t tramp;       // address of trampCode
    RUNTIME_FUNCTION rf;
    uint8_t unwind[8];
    uint8_t stub[0x50];
    uint8_t trampCode[0x30];
};
SkinHook* g_hook = nullptr;
SRWLOCK g_hiddenLock = SRWLOCK_INIT;

static void hideIn(HashesFn hashes, const Hidden& h, uint8_t parts, GameList* out, uint32_t from) {
    uint32_t buf[256];
    GameList nums = {256, 0, buf};
    __try {
        uint32_t look = out->n - from;  // the look's come first: how many of them are there
        if (parts != 1) {
            hashes(h.body, kLayerTag, 1, &nums);
            look = std::min(look, nums.n);
        }
        for (uint32_t i = from; i < from + look; ++i)
            for (uint32_t k = 0; k < h.n; ++k)
                if (out->at[i] == h.nums[k]) { out->at[i] = 0; break; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void __fastcall hashesHook(uint64_t body, uint32_t tag, uint8_t parts, GameList* out) {
    const uint32_t from = out ? out->n : 0;
    const HashesFn game = reinterpret_cast<HashesFn>(g_hook->tramp);
    game(body, tag, parts, out);
    if (tag != kLayerTag || !out || !(parts & 1)) return;
    Hidden h;
    AcquireSRWLockShared(&g_hiddenLock);
    h = g_hidden;
    ReleaseSRWLockShared(&g_hiddenLock);
    if (!h.n) return;
    if (h.body != body) { InterlockedIncrement(&g_builtOther); return; }
    hideIn(game, h, parts, out, from);
    InterlockedIncrement(&g_builtMine);
}

void hookJump(const SkinHook* h, uint8_t* out) {  // jmp [rip+0] to the stub, two nops
    std::memset(out, 0x90, kPatchLen);
    out[0] = 0xFF, out[1] = 0x25, out[2] = out[3] = out[4] = out[5] = 0;
    const uint64_t to = reinterpret_cast<uint64_t>(h->stub);
    std::memcpy(out + 6, &to, 8);
}

SkinHook* hookFind(uint64_t target) {
    char v[40] = {};
    if (!GetEnvironmentVariableA(kHookEnv, v, sizeof v)) return nullptr;
    const uint64_t a = strtoull(v, nullptr, 16);
    uint64_t magic = 0, at = 0;
    if (!safeRd(a, magic) || magic != kHookMagic || !safeRd(a + 8, at) || at != target) return nullptr;
    return reinterpret_cast<SkinHook*>(a);
}

SkinHook* hookMake(uint64_t target) {
    auto* h = static_cast<SkinHook*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!h) return nullptr;
    std::memset(h, 0, sizeof *h);
    h->magic = kHookMagic, h->target = target;
    // The routine's first bytes (pushes and sub rsp: they run anywhere), then on into it.
    uint8_t* t = h->trampCode;
    std::memcpy(t, reinterpret_cast<const void*>(target), kPatchLen);
    t += kPatchLen;
    const uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(t, jmp, 6);
    const uint64_t back = target + kPatchLen;
    std::memcpy(t + 6, &back, 8);
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);
    // The stub: sub rsp,28h; lock inc [busy]; mov rax,[cb]; if set: call rax; lock dec [busy]; add rsp,28h; ret.
    // If not: lock dec [busy]; add rsp,28h; jmp [tramp]. So busy counts only threads that may be in our code.
    // The three arguments go through untouched, and so does the result.
    uint8_t* p = h->stub;
    auto put = [&p](std::initializer_list<uint8_t> b) { for (uint8_t x : b) *p++ = x; };
    auto rel = [&p](const volatile void* to) {
        const int32_t r = int32_t(reinterpret_cast<intptr_t>(const_cast<const void*>(to)) - reinterpret_cast<intptr_t>(p + 4));
        std::memcpy(p, &r, 4);
        p += 4;
    };
    put({0x48, 0x83, 0xEC, 0x28, 0xF0, 0xFF, 0x05}), rel(&h->busy);
    put({0x48, 0x8B, 0x05}), rel(&h->cb);
    put({0x48, 0x85, 0xC0, 0x74, 0x0E});
    put({0xFF, 0xD0, 0xF0, 0xFF, 0x0D}), rel(&h->busy);
    put({0x48, 0x83, 0xC4, 0x28, 0xC3});
    put({0xF0, 0xFF, 0x0D}), rel(&h->busy);
    put({0x48, 0x83, 0xC4, 0x28, 0xFF, 0x25}), rel(&h->tramp);
    const uint8_t uw[8] = {0x01, 0x04, 0x01, 0x00, 0x04, 0x42, 0x00, 0x00};  // sub rsp,28h
    std::memcpy(h->unwind, uw, sizeof uw);
    const uint64_t at = reinterpret_cast<uint64_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uint64_t>(h->stub) - at);
    h->rf.EndAddress = DWORD(reinterpret_cast<uint64_t>(p) - at);
    h->rf.UnwindData = DWORD(reinterpret_cast<uint64_t>(h->unwind) - at);
    FlushInstructionCache(GetCurrentProcess(), h, 0x1000);
    RtlAddFunctionTable(&h->rf, 1, at);
    SetEnvironmentVariableA(kHookEnv, util::fmt("%llx", (unsigned long long)at).c_str());
    return h;
}

// Writes the jump while every other thread is held, and only if none of them is inside the bytes it replaces. Nothing
// in the held part allocates or takes a lock. True when written; *again: a thread was in there, try again.
bool hookWrite(uint64_t target, const uint8_t* bytes, bool* again) {
    static HANDLE th[1024];
    static bool held[1024];
    int count = 0;
    *again = false;
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 te = {};
    te.dwSize = sizeof te;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && count < 1024)
            if (HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID)) th[count++] = h;
    CloseHandle(snap);
    for (int i = 0; i < count; ++i) held[i] = SuspendThread(th[i]) != DWORD(-1);
    for (int i = 0; i < count && !*again; ++i) {
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        if (held[i] && GetThreadContext(th[i], &c) && c.Rip >= target && c.Rip < target + kPatchLen) *again = true;
    }
    bool done = false;
    DWORD old = 0;
    if (!*again && VirtualProtect(reinterpret_cast<void*>(target), kPatchLen, PAGE_EXECUTE_READWRITE, &old)) {
        std::memcpy(reinterpret_cast<void*>(target), bytes, kPatchLen);
        VirtualProtect(reinterpret_cast<void*>(target), kPatchLen, old, &old);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), kPatchLen);
        done = true;
    }
    for (int i = 0; i < count; ++i) {
        if (held[i]) ResumeThread(th[i]);
        CloseHandle(th[i]);
    }
    return done;
}

// Puts the hook in place the first time it's needed. False: this game's routines aren't the ones known, nothing is written.
bool hookReady() {
    if (g_off) return false;
    if (g_hookState) return g_hookState > 0;
    g_hookState = -1;
    uint64_t base = 0;
    if (!gameBaseOk(&base) || !codeIs(base + kReadNumbers, kNumbersSig)) {
        util::log("skin: the game's layer readers aren't what 1.0.2.1 has: a look's own layers stay as they are");
        return false;
    }
    const uint64_t target = base + kReadHashes;
    g_hook = hookFind(target);
    uint8_t jmp[kPatchLen];
    if (g_hook && g_hook->installed) {
        hookJump(g_hook, jmp);
        if (!codeIs(target, jmp)) { util::log("skin: something else changed the game's layer reader"); g_hook = nullptr; return false; }
    } else {
        if (!codeIs(target, kHashesSig)) { util::log("skin: another mod hooks the game's layer reader"); g_hook = nullptr; return false; }
        if (!g_hook) g_hook = hookMake(target);
        if (!g_hook) return false;
        hookJump(g_hook, jmp);
        bool done = false, again = true;
        for (int i = 0; i < 20 && !done && again; ++i) done = hookWrite(target, jmp, &again);
        if (!done) { util::log("skin: the hook on the layer reader couldn't be written"); g_hook = nullptr; return false; }
        g_hook->installed = 1;
    }
    InterlockedExchangePointer(&g_hook->cb, reinterpret_cast<void*>(&hashesHook));
    g_hookState = 1;
    util::log("skin: layer reader hooked at game+%llX", (unsigned long long)kReadHashes);
    return true;
}

// Our code out of the game before the plugin unloads (the stub stays and calls the game's routine). Only our own: on a
// reload the old copy goes a moment after the new one has started, which may have put its own in already.
void hookOff() {
    if (!g_hook) return;
    InterlockedCompareExchangePointer(&g_hook->cb, nullptr, reinterpret_cast<void*>(&hashesHook));
    for (int i = 0; i < 2000 && g_hook->busy > 0; ++i) Sleep(1);
    Sleep(1);  // the last one is out of our code by now, on its way back through the stub
    g_hook = nullptr, g_hookState = 0;
}

void hideSet(const Hidden& h) {
    AcquireSRWLockExclusive(&g_hiddenLock);
    g_hidden = h;
    ReleaseSRWLockExclusive(&g_hiddenLock);
}

static int readLists(uint64_t hashesFn, uint64_t numbersFn, uint64_t body, uint32_t* nums, uint32_t* strs, uint32_t cap) {
    __try {
        GameList a = {cap, 0, nums}, b = {cap, 0, strs};
        reinterpret_cast<HashesFn>(hashesFn)(body, kLayerTag, 1, &a);
        if (!a.n) return 0;
        reinterpret_cast<NumbersFn>(numbersFn)(body, kStrengthTag, &b);
        for (uint32_t i = b.n; i < a.n && i < cap; ++i) strs[i] = 100;
        return int(a.n);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// The numbers and strengths of the look on a body: how many, -1 when they can't be read.
int lookLists(uint64_t body, uint32_t* nums, uint32_t* strs, uint32_t cap) {
    uint64_t base = 0;
    if (!body || !gameBaseOk(&base) || !codeIs(base + kReadNumbers, kNumbersSig)) return -1;
    uint64_t fn = codeIs(base + kReadHashes, kHashesSig) ? base + kReadHashes : 0;
    if (!g_hook && !fn && hookFind(base + kReadHashes)) hookReady();  // hooked by the Kerosene before a reload
    if (g_hook) fn = g_hook->tramp;
    return fn ? readLists(fn, base + kReadNumbers, body, nums, strs, cap) : -1;
}
#else  // the simulator: no game code to hook, no look to read
bool hookReady() { return false; }
void hookOff() {}
void hideSet(const Hidden& h) { g_hidden = h; }
int lookLists(uint64_t, uint32_t*, uint32_t*, uint32_t) { return -1; }
#endif

// What the game's routines call a ped's body (0: none now).
uint64_t bodyOf(const Ped& p) {
    uint64_t base = 0;
    uint32_t ecs = 0;
    const uint64_t ped = game::exists(p) ? metaped::pedObject(p) : 0;
    if (!ped || !metaOk(&base) || !safeRd(ped + 0x9C, ecs) || !ecs) return 0;
    const uint64_t meta = callMeta(base, ecs);
    return meta > 0x10000 ? meta + 0xC8 : 0;
}

struct LookLayers { uint32_t name = 0; std::vector<std::pair<uint32_t, int>> layers; };

std::map<uint32_t, uint32_t> g_layerNum;  // item -> layer number (skin_layer_numbers.txt)
std::map<uint32_t, uint32_t> g_numItem;   // and back

void loadNumbers() {
    if (!g_layerNum.empty()) return;
    for (const std::string& l : util::readLines(path(L"skin_layer_numbers.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        const std::vector<std::string> f = util::split(l, '|');
        if (f.size() < 2) continue;
        const uint32_t item = uint32_t(strtoul(f[0].c_str(), nullptr, 16)), num = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
        g_layerNum[item] = num;
        if (g_itemCat.count(item)) g_numItem.emplace(num, item);
    }
}

// The layers of the look on a body, read from the game. Null: they can't be read (never on this body).
// While the game dresses a body the lists come and go: another list counts once it has stood for a moment.
const LookLayers* lookRead(const Ped& me) {
    static LookLayers now;
    static Ped ped;
    static bool ok = false;
    static uint32_t nextName = 0;
    static double nextAt = 0;
    if (ped != me) ped = me, ok = false, nextAt = 0;
    uint32_t nums[256], strs[256];
    const int n = lookLists(bodyOf(me), nums, strs, 256);
    if (n < 0) return ok ? &now : nullptr;
    uint32_t name = n ? 0x811C9DC5u : 0;
    for (int i = 0; i < n; ++i) name = ((name ^ nums[i]) * 16777619u ^ strs[i]) * 16777619u;
    if (ok && name == now.name) { nextAt = 0; return &now; }
    if (ok) {
        if (!nextAt || nextName != name) { nextName = name, nextAt = util::now(); return &now; }
        if (util::now() - nextAt < 1.5) return &now;
    }
    loadNumbers();
    now = LookLayers();
    now.name = name;
    std::string s;
    int unknown = 0;
    for (int i = 0; i < n; ++i) {
        const auto it = g_numItem.find(nums[i]);
        if (it == g_numItem.end()) { ++unknown; continue; }
        now.layers.push_back({it->second, int(std::min(strs[i], 100u))});
        s += util::fmt(" %08X:%u", it->second, strs[i]);
    }
    ok = true, nextAt = 0;
    util::log("skin: look %08X on this body: %d layers, %d not listed:%s", name, n, unknown, s.c_str());
    return &now;
}

struct Layer { uint32_t cat = 0, item = 0; int strength = -1; bool look = false; };
std::map<uint32_t, Layer> g_offRows;  // switched off in Active Layers on this body, by category: listed as Off
const LookLayers* g_lookOn = nullptr;  // the look layersOn found last

// ---- the layers on a body ----------------------------------------------------------------------

// The look's layers Skin wears itself on the body you are, so the look's own don't show there.
struct LookTake {
    Ped ped;
    uint32_t look = 0;
    std::set<uint32_t> taken;          // layer items kept out of this body's skin
    std::set<uint32_t> failed;         // ones the game wouldn't take as worn layers: left to the look
    std::map<uint32_t, Layer> want;    // to take over
};
LookTake g_take;

bool lookTaken(const Ped& me, uint32_t item) {
    return g_take.ped == me && g_lookOn && g_take.look == g_lookOn->name && g_take.taken.count(item) != 0;
}

// The skin layers on a body: its pieces first, then what its look puts on in categories no piece fills.
std::vector<Layer> layersOn(const Ped& me) {
    std::vector<Layer> out;
    std::vector<metaped::Worn> w;
    g_lookOn = nullptr;
    if (!game::exists(me)) return out;
    g_lookOn = lookRead(me);
    if (!metaped::worn(me, &w)) return out;
    std::set<uint32_t> cats;
    for (const metaped::Worn& x : w) {
        if (!x.item || cats.count(x.cat) || !skinCat(x.cat)) continue;
        cats.insert(x.cat);
        Layer l;
        l.cat = x.cat, l.item = x.item, l.strength = strengthOf(x.item);
        out.push_back(l);
    }
    if (g_lookOn)
        for (const auto& il : g_lookOn->layers) {
            const auto c = g_itemCat.find(il.first);
            if (c == g_itemCat.end() || cats.count(c->second) || lookTaken(me, il.first)) continue;
            cats.insert(c->second);
            Layer l;
            l.cat = c->second, l.item = il.first, l.strength = il.second, l.look = true;
            out.push_back(l);
        }
    return out;
}

const Layer* layerIn(const std::vector<Layer>& ls, uint32_t cat) {
    for (const Layer& l : ls)
        if (l.cat == cat) return &l;
    return nullptr;
}

// The look's own layers that still show in these categories, under a worn one too.
std::vector<Layer> lookShows(const Ped& me, const std::function<bool(uint32_t)>& in) {
    std::vector<Layer> out;
    g_lookOn = lookRead(me);
    if (!g_lookOn) return out;
    for (const auto& il : g_lookOn->layers) {
        const auto c = g_itemCat.find(il.first);
        if (c == g_itemCat.end() || c->second == kToneCat || !in(c->second) || lookTaken(me, il.first)) continue;
        Layer l;
        l.cat = c->second, l.item = il.first, l.strength = il.second, l.look = true;
        out.push_back(l);
    }
    return out;
}

// Tells the hook which layers stay out of which body's skin now.
void hidePublish() {
    Hidden h = {};
    const Ped me = game::me();
    if (g_hookState > 0 && !g_take.taken.empty() && me == g_take.ped) {
        h.body = bodyOf(me);
        for (uint32_t item : g_take.taken) {
            const auto it = g_layerNum.find(item);
            if (it != g_layerNum.end() && h.n < 64) h.nums[h.n++] = it->second;
        }
        if (!h.body) h.n = 0;
    }
    if (h.body == g_hidden.body && h.n == g_hidden.n && std::memcmp(h.nums, g_hidden.nums, sizeof h.nums) == 0) return;
    hideSet(h);
    util::log("skin: %u layers of the look kept out of body %llX", h.n, (unsigned long long)h.body);
}

// ---- kit pinning -------------------------------------------------------------------------------

bool hasKey(const Ped& me, uint32_t item) {
    metaped::PieceKey k;
    return metaped::pieceKey(me, item, &k);
}

void keepPin(uint64_t model) {
    for (const SkinPin& p : g_skinPins)
        if (p.model == model) return;
    if (g_skinPins.size() >= 16) g_skinPins.erase(g_skinPins.begin());
    g_skinPins.push_back({model, util::now()});
}

// Registers the kit of `model`. With an item: waits up to 3 s for the item to get a key on this body, and keeps the
// kit pinned only if it does.
bool pinSource(uint64_t model, const Ped& me, uint32_t item = 0) {
    if (!model) return false;
    if (model == game::modelOf(me)) return !item || hasKey(me, item);
    std::string why;
    if (!item) {
        const int r = looks::pinKit(model, &why);
        if (r <= 0) { util::log("skin: kit %016llX not registered: %s", (unsigned long long)model, why.c_str()); return false; }
        keepPin(model);
        return true;
    }
    bool ok = false;
    const double t0 = util::now();
    for (double next = 0; util::now() - t0 < 3.0; WAIT(100)) {
        if (util::now() >= next) {
            const int r = looks::pinKit(model, &why);
            if (r <= 0) {
                util::log("skin: kit %016llX not registered: %s", (unsigned long long)model, why.c_str());
                return false;
            }
            next = util::now() + 1.0;
        }
        if (hasKey(me, item)) { ok = true; break; }
    }
    util::log("skin: kit %016llX %s %08X (%.1f s)", (unsigned long long)model, ok ? "gave a key to" : "gave no key to",
              item, util::now() - t0);
    if (ok) keepPin(model);
    return ok;
}

uint64_t kitKey(const std::string& k) {
    if (k.size() > 2 && k[0] == '0' && (k[1] == 'x' || k[1] == 'X')) return strtoull(k.c_str() + 2, nullptr, 16);
    return util::modelKey(k);
}

// 1 female, 0 male, -1 unknown, from the gender part of a model name (a_f_..., cs_..._m_00).
int nameGender(const std::string& name) {
    const std::string s = "_" + name + "_";
    if (s.find("_f_") != std::string::npos) return 1;
    if (s.find("_m_") != std::string::npos) return 0;
    return -1;
}

int pedGender(const Ped& me) {
    const int lead = tanLead();
    if (lead == 0) return 1;
    if (lead == 1) return 0;
    return nameGender(peds::nameOf(game::modelOf(me)));
}

// Pins a kit that gives the item a key on this body: the listed kit first, then the others, those of the
// body's gender ahead. False when none does.
bool pinForItem(uint32_t item, const Ped& me) {
    for (const SkinItem& si : g_items) {
        if (si.item != item) continue;
        if (hasKey(me, item)) return true;
        std::vector<std::string> kits;
        if (!si.kit.empty() && si.kit != "*") kits.push_back(si.kit);
        kits.insert(kits.end(), si.alts.begin(), si.alts.end());
        // "*": in Jason's and Lucia's kit; any other body needs that kit pinned.
        if (si.kit == "*") kits.push_back("player_story000_00"), kits.push_back("player_story000_01");
        const int g = pedGender(me);
        auto rank = [g](const std::string& k) {
            const int kg = nameGender(k);
            return g < 0 || kg == g ? 0 : kg < 0 ? 1 : 2;
        };
        std::stable_sort(kits.begin(), kits.end(),
                         [&rank](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
        for (const std::string& k : kits)
            if (pinSource(kitKey(k), me, item)) return true;
        util::log("skin: no kit gives %08X a key on this body (%zu tried)", item, kits.size());
        return false;
    }
    return hasKey(me, item);
}

void repinKits() {
    std::string why;
    for (SkinPin& p : g_skinPins) looks::pinKit(p.model, &why);
}

// ---- piece operations --------------------------------------------------------------------------

bool hasItem(const Ped& me, uint32_t item, std::vector<metaped::Worn>* w = nullptr) {
    std::vector<metaped::Worn> local;
    std::vector<metaped::Worn>& use = w ? *w : local;
    if (use.empty()) metaped::worn(me, &use);
    for (const metaped::Worn& x : use)
        if (x.item == item) return true;
    return false;
}

bool waitLoaded(metaped::PieceKey& k) {
    for (double t0 = util::now(), ask = -1; util::now() - t0 < 6.0; WAIT(100)) {
        const int r = metaped::pieceLoaded(k);
        if (r == 1) return true;
        if (r < 0) return false;
        if (util::now() - ask > 1.0) { metaped::requestPiece(k); ask = util::now(); }
    }
    return false;
}

// ---- the game's list of records ---
// Each piece put on by itself is a record in a list of the body's (MetaPed + 0x150: capacity, count at +4). With 24 of them
// the game turns every piece down before it does anything else (0x02778520), a whole look too, and records nothing uses
// any more only go when a piece goes on. So a full list stays full whatever is taken off, and what came off can't go
// back on. Skin never lets it fill: a new layer needs two free places, one in a category already worn needs one.
// A whole look is one record however many pieces it has (NPC looks have up to 42 skin layers). So when the places run
// out on Jason or Lucia, they are built again as a whole from what they wear (pack), and there is room again.
constexpr int kRecords = 24, kRecordsNew = 22;

int recordCount(const Ped& p) {  // -1: can't be read
    const uint64_t body = bodyOf(p);
    uint32_t n = 0;
    return body && safeRd(body - 0xC8 + 0x154, n) && n <= 256 ? int(n) : -1;
}

// Skin layers the body didn't have of its own and no pack took in: each has a record to itself.
int addedLayers(const std::vector<metaped::Worn>& w) {
    int n = 0;
    for (const metaped::Worn& x : w)
        if (x.item && skinCat(x.cat) && !g_packed.count(x.item) &&
            std::none_of(g_own.begin(), g_own.end(), [&x](const Piece& p) { return p.item == x.item; })) ++n;
    return n;
}

void roomMark(const Ped& me, const std::vector<metaped::Worn>& w) {
    g_room.ped = me, g_room.records = recordCount(me), g_room.added = addedLayers(w);
}

// Layers taken off since the last ones went on: their records go as the next piece goes on.
int unusedRecords(const Ped& me, int n, const std::vector<metaped::Worn>& w) {
    return me == g_room.ped && n == g_room.records ? std::max(0, g_room.added - addedLayers(w)) : 0;
}

bool roomFor(const Ped& me, uint32_t cat) {
    const int n = recordCount(me);
    if (n < 0) return true;
    if (n >= kRecords) return false;
    std::vector<metaped::Worn> w;
    metaped::worn(me, &w);
    if (std::any_of(w.begin(), w.end(), [cat](const metaped::Worn& x) { return x.cat == cat && x.item; })) return true;
    return n - unusedRecords(me, n, w) < kRecordsNew;
}

// 0.15.5: the game holds 64 pieces on one ped and Kerosene stops there. A new layer goes on before the one it takes the
// place of comes off, so on a full ped that one goes first (`off`: it goes back on if the new one doesn't).
bool makeRoom(const Ped& me, const Piece& p, bool wait, std::vector<Piece>* off) {
    if (wait ? metaped::waitRoom(me, p.item) : !metaped::full(me, p.item)) return true;
    std::vector<metaped::Worn> w;
    metaped::worn(me, &w);
    for (const metaped::Worn& x : w) {
        if (!x.item || x.cat != p.cat || x.item == p.item) continue;
        Piece o;
        o.cat = x.cat, o.item = x.item;
        metaped::PieceKey k = x.key;
        if (x.keyAt >= 0 || (x.style && metaped::pieceKey(me, x.item, &k, nullptr, x.style))) o.lo = k.lo, o.hi = k.hi, o.gender = k.gender;
        off->push_back(o);
        metaped::removePiece(me, x.item);
    }
    return !off->empty() && metaped::waitRoom(me, p.item);
}

// Puts pieces on together: all asked for first, all put on, then one look at the body for all of them. It waits only
// for what the game hasn't loaded or has refused. How many went on.
int wearPieces(const Ped& me, const std::vector<Piece>& pieces, int* tried) {
    struct Go { std::vector<metaped::PieceKey> keys; std::vector<Piece> off; bool on = false, there = false, noRoom = false; };
    std::vector<Go> go(pieces.size());
    *tried = int(pieces.size());
    if (me == game::me())
        for (const Piece& p : pieces) g_packed.erase(p.item);  // a record of its own again
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece& p = pieces[i];
        std::vector<metaped::PieceKey>& keys = go[i].keys;
        if (p.lo) {
            metaped::PieceKey k;
            k.lo = p.lo, k.hi = p.hi, k.gender = p.gender;
            keys.push_back(k);
        }
        metaped::PieceKey built;
        if (metaped::pieceKey(me, p.item, &built) &&
            (keys.empty() || built.lo != keys[0].lo || built.hi != keys[0].hi))
            keys.push_back(built);
        if (keys.empty()) { util::log("skin: %08X has no key", p.item); continue; }
        if (pieces.size() > 1 && metaped::pieceLoaded(keys[0]) == 0) metaped::requestPiece(keys[0]);
    }
    bool again = false, crowded = false;
    for (size_t i = 0; i < go.size(); ++i) {
        Go& g = go[i];
        std::vector<metaped::PieceKey> loaded;
        for (metaped::PieceKey& k : g.keys) {
            if (!waitLoaded(k)) continue;
            if (loaded.empty() && !makeRoom(me, pieces[i], !crowded, &g.off)) { crowded = g.noRoom = true; break; }
            loaded.push_back(k);
            if (metaped::wearPiece(me, k)) { g.on = true; WAIT(0); break; }
        }
        g.keys = loaded;
        again |= !g.on && !loaded.empty();
    }
    // Refused: asked again for a second, all of them in the same turns.
    for (const double t0 = util::now(); again && util::now() - t0 < 1.0;) {
        WAIT(250);
        again = false;
        for (Go& g : go) {
            for (size_t k = 0; !g.on && k < g.keys.size(); ++k) g.on = metaped::wearPiece(me, g.keys[k]);
            again |= !g.on && !g.keys.empty();
        }
    }
    int refused = 0;
    for (const Go& g : go) {
        if (g.noRoom) continue;  // the ped is full: that isn't the game's list of records
        refused = g.on ? 0 : refused + 1;
        if (refused >= 3 && storyLead(me)) g_full = true;
    }
    if (crowded && me == game::me()) {
        g_noRoom = true;
        util::log("skin: %d pieces are on already: some layers were left out", metaped::kMostPieces);
    }
    auto putBack = [&] {  // what made room for one that didn't go on
        std::vector<Piece> back;
        for (const Go& g : go)
            if (!g.there) back.insert(back.end(), g.off.begin(), g.off.end());
        int n = 0;
        if (!back.empty()) wearPieces(me, back, &n);
    };
    if (std::none_of(go.begin(), go.end(), [](const Go& g) { return g.on; })) return putBack(), 0;
    std::vector<metaped::Worn> now;
    for (const double t0 = util::now();;) {
        WAIT(50);
        now.clear();
        metaped::worn(me, &now);
        bool all = true;
        for (size_t i = 0; i < go.size(); ++i) {
            const uint32_t item = pieces[i].item;
            go[i].there = go[i].on && std::any_of(now.begin(), now.end(), [item](const metaped::Worn& x) { return x.item == item; });
            all &= !go[i].on || go[i].there;
        }
        if (all || util::now() - t0 > 1.5) break;
    }
    if (me == game::me()) roomMark(me, now);  // before the ones they replace come off
    int ok = 0;
    for (size_t i = 0; i < go.size(); ++i) {
        if (!go[i].there) continue;
        for (const metaped::Worn& x : now)
            if (x.item && x.cat == pieces[i].cat && x.item != pieces[i].item) metaped::removePiece(me, x.item);
        ++ok;
    }
    putBack();
    return ok;
}

// p built again as a whole, and the length of its list once that landed (was: it didn't start, or freed nothing).
int rebuiltRecords(const Ped& p, int was) {
    const double t0 = util::now();
    std::string why;
    if (!metaped::rebuild(p, &why)) {
        util::log("skin: the layers couldn't be packed: %s", why.c_str());
        return was;
    }
    int now = was;
    for (int still = 0; still < 3 && util::now() - t0 < 4.0;) {  // it lands a moment later
        WAIT(100);
        if (!game::exists(p)) return was;
        const int n = recordCount(p);
        still = n == now && n < was ? still + 1 : 0;
        now = n;
    }
    return now;
}

// Everything worn into one record: the body built again as a whole by the game (metaped::rebuild). What the build leaves
// out goes back on by its key. Only Jason and Lucia as themselves: a look's own layers live in the look's record and
// would go with it. False: no places were freed.
bool pack(const Ped& me) {
    auto can = [&] { return !g_off && storyLead(me) && !wearlook::active(); };
    if (g_packBad || !can()) return false;
    if (!undo::ownClothesBack() || !can()) return false;  // an addon's clothes aren't built into it: they go on again after the job
    const int was = recordCount(me);
    if (was < 0 || was >= kRecords) return false;
    std::vector<metaped::Worn> before, after;
    if (!metaped::worn(me, &before) || before.empty()) return false;
    const double t0 = util::now();
    const int now = rebuiltRecords(me, was);
    if (!game::exists(me)) return false;
    metaped::worn(me, &after);
    std::vector<Piece> gone;
    std::string names;
    g_packed.clear();
    for (const metaped::Worn& x : before) {
        if (!x.item) continue;
        if (std::any_of(after.begin(), after.end(), [&x](const metaped::Worn& y) { return y.item == x.item; })) {
            if (skinCat(x.cat)) g_packed.insert(x.item);
            continue;
        }
        Piece p;
        p.cat = x.cat, p.item = x.item;
        metaped::PieceKey k = x.key;  // Jason's and Lucia's own pieces have none: built for the way it was worn (0.15.5)
        if (x.keyAt >= 0 || (x.style && metaped::pieceKey(me, x.item, &k, nullptr, x.style))) p.lo = k.lo, p.hi = k.hi, p.gender = k.gender;
        gone.push_back(p);
        names += util::fmt(" %08X", x.item);
    }
    g_packBad = now < 0 || now >= kRecordsNew;
    int back = 0, tried = 0;
    for (const Piece& p : gone)
        if (skinCat(p.cat)) pinForItem(p.item, me);
    if (!gone.empty() && !g_packBad) back = wearPieces(me, gone, &tried);
    util::log("skin: packed: records %d -> %d, %zu pieces -> %zu, %d of %zu put back:%s (%.2f s)", was, now, before.size(),
              after.size(), back, gone.size(), names.c_str(), util::now() - t0);
    return !g_packBad;
}

// ---- state management --------------------------------------------------------------------------

std::vector<Piece> skinPieces(const std::vector<metaped::Worn>& w) {
    std::vector<Piece> out;
    for (const metaped::Worn& x : w) {
        if (!x.item || !skinCat(x.cat)) continue;
        Piece p;
        p.cat = x.cat, p.item = x.item;
        if (x.keyAt >= 0) p.lo = x.key.lo, p.hi = x.key.hi, p.gender = x.key.gender;
        out.push_back(p);
    }
    return out;
}

void saveIni();

// "CATHEX:ITEMHEX:strength" lists, for skin.ini.
std::string piecesText(const std::vector<Piece>& v) {
    std::string s;
    for (const Piece& p : v)
        s += util::fmt("%s%08X:%08X:%d%s", s.empty() ? "" : ",", p.cat, p.item, p.strength, p.look ? ":look" : "");
    return s;
}

// own: a body's own layers, which skin_items.txt needn't list: the game's kit for that body has them. mine: those
// layers, which may be in a list of changes too (another strength).
std::vector<Piece> piecesFrom(const std::string& s, bool own = false, const std::vector<Piece>& mine = {}) {
    std::vector<Piece> out;
    for (const std::string& e : util::split(s, ',')) {
        const std::vector<std::string> f = util::split(e, ':');
        if (f.size() < 3) continue;
        Piece p;
        p.cat = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
        p.item = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
        p.strength = std::clamp(std::atoi(f[2].c_str()), -1, 100);
        p.look = f.size() > 3 && f[3] == "look";
        const bool known = p.item == kNone || g_itemCat.count(p.item) ||
                           std::any_of(mine.begin(), mine.end(), [&p](const Piece& o) { return o.item == p.item; });
        if (skinCat(p.cat) && (own ? p.item && p.item != kNone : known)) out.push_back(p);
    }
    return out;
}

// The same for a body's own skin. One without a single layer is "-", which piecesFrom reads as no layers: an empty text
// is a skin that was never read.
std::string ownText(const std::vector<Piece>& v) { return v.empty() ? "-" : piecesText(v); }

bool changedNow(int lead) {
    for (const auto& w : g_want[lead])
        if (!w.second.own) return true;
    return false;
}

const Want* wantIn(int lead, uint32_t cat) {
    const auto it = g_want[lead].find(cat);
    return it != g_want[lead].end() ? &it->second : nullptr;
}

// The changes a job writes: of the character it began on, also when the game has switched to the other one since. Any
// other ped's are gone with it.
std::map<uint32_t, Want>& jobWant() {
    static std::map<uint32_t, Want> gone;
    if (g_jobLead < 0) return g_want[tanLead()];
    if (g_jobLead < 2 || game::me() == g_jobPed) return g_want[g_jobLead];
    gone.clear();
    return gone;
}

void setWant(uint32_t cat, uint32_t item, int strength, bool own = false) {
    Want w;
    w.item = item, w.strength = cat == kToneCat ? -1 : strength, w.own = own;
    jobWant()[cat] = w;
    g_fails.erase(cat);
    g_keepWait = 4.0, g_keepNotBefore = 0, g_missing = 0;
}

void redoDone(const Ped& who) {
    g_redo.erase(std::remove_if(g_redo.begin(), g_redo.end(), [&who](const Redo& r) { return r.who == who; }), g_redo.end());
}

void redoSoon(const Ped& who) {
    redoDone(who);
    g_redo.push_back({who, game::modelOf(who), util::now() + kRedoAfterTone});
}

const Redo* redoOf(const Ped& me) {
    for (const Redo& r : g_redo)
        if (r.who == me && r.model == game::modelOf(me)) return &r;
    return nullptr;
}

// A new body, model or look: what belonged to the last one goes. Another model starts with nothing changed; Jason and
// Lucia keep their own changes, and so does the same model made again.
void bodySync(const Ped& me) {
    g_lookOn = lookRead(me);
    const uint32_t look = g_lookOn ? g_lookOn->name : 0;
    const uint64_t model = game::modelOf(me);
    if (me != g_wantPed || model != g_wantModel || look != g_wantLook) {
        if (tanLead() == 2 && model != g_wantModel) g_want[2].clear();
        for (auto& m : g_want)
            for (auto it = m.begin(); it != m.end();) it = it->second.own ? m.erase(it) : std::next(it);
        g_wantPed = me, g_wantModel = model, g_wantLook = look;
        g_fails.clear(), g_missing = 0, g_keepWait = 4.0, g_keepNotBefore = 0;
        g_keepWorn = g_keepDress = 0, g_keepBodyAt = util::now();
        g_full = false;
        g_packed.clear(), g_packBad = false;
        g_offRows.clear();
    }
    if (g_take.ped != me || g_take.look != look) {
        g_take = LookTake();
        g_take.ped = me, g_take.look = look;
        hidePublish();
    }
}

// Which ped it is, in which look: a ped's own skin is only good for that one.
std::string npcKey(const Ped& me, uint32_t look) {
    return util::fmt("%016llX:%016llX:%016llX:%08X", (unsigned long long)me.a, (unsigned long long)me.b, (unsigned long long)game::modelOf(me), look);
}

// The skin a body had before Skin first changed it: what Restore puts back. Jason's and Lucia's is kept in skin.ini for
// as long as a change is on, so a restart, or a switch between them, doesn't take the changed skin for their own.
void rememberOwn(const Ped& me) {
    bodySync(me);
    const uint32_t look = g_lookOn ? g_lookOn->name : 0;
    if (me == g_ownPed && game::modelOf(me) == g_ownModel && look == g_ownLook) return;
    std::vector<metaped::Worn> w;
    if (!metaped::worn(me, &w) || w.empty()) return;
    const int lead = tanLead();
    const bool sameBody = me == g_ownPed && game::modelOf(me) == g_ownModel;
    g_ownPed = me, g_ownModel = game::modelOf(me), g_ownLook = look;
    if (lead < 2 && changedNow(lead) && !g_ownSaved[lead].empty()) {
        g_own = piecesFrom(g_ownSaved[lead], true);
        util::log("skin: own skin of %s from skin.ini: %zu layers", lead ? "Jason" : "Lucia", g_own.size());
        return;
    }
    if (lead == 2 && !g_ownNpc.empty() && g_ownNpcOf == npcKey(me, look)) {
        g_own = piecesFrom(g_ownNpc, true);
        util::log("skin: own skin of this ped from before the reload: %zu layers", g_own.size());
        return;
    }
    std::vector<Piece> own;
    std::set<uint32_t> cats;
    for (Piece p : skinPieces(w)) {
        const Want* k = wantIn(lead, p.cat);
        if (sameBody && k && k->item == p.item) continue;  // Skin's, on a body that only changed its look
        const auto o = g_strOrig.find(p.item);
        p.strength = p.cat == kToneCat ? -1 : o != g_strOrig.end() ? o->second : strengthOf(p.item);
        cats.insert(p.cat);
        own.push_back(p);
    }
    if (g_lookOn)
        for (const auto& il : g_lookOn->layers) {
            const auto c = g_itemCat.find(il.first);
            if (c == g_itemCat.end() || c->second == kToneCat || !cats.insert(c->second).second) continue;
            Piece p;
            p.cat = c->second, p.item = il.first, p.strength = il.second, p.look = true;
            own.push_back(p);
        }
    if (lead < 2) {
        g_ownSaved[lead] = ownText(own);
    } else {
        g_ownNpc = ownText(own), g_ownNpcOf = npcKey(me, look);
    }
    saveIni();
    g_own = own;
    util::log("skin: own skin kept: %s", ownText(own).c_str());
}

// After a job: for the character it began on, also when the game has switched to the other one since.
void keepAsOwn(const Ped& who) {
    if (g_jobLead < 0 || g_jobLead > 1 || !game::exists(who) || wearlook::active()) return;
    std::vector<metaped::Worn> w;
    if (metaped::worn(who, &w)) wearlook::adopt(g_jobLead, w);
}

void sweatClear();

uint32_t toneWorn(const Ped& me) {
    std::vector<metaped::Worn> w;
    if (metaped::worn(me, &w))
        for (const metaped::Worn& x : w)
            if (x.cat == kToneCat && x.item) return x.item;
    return 0;
}

// A body can have no tone piece of its own (Lucia: her colour is in her body): then Skin's comes off, with none in its
// place. False: there was none, or it's still on.
bool toneOff(const Ped& me) {
    const uint32_t t = toneWorn(me);
    if (!t) return false;
    metaped::removePiece(me, t);
    for (int i = 0; i < 20 && toneWorn(me) == t; ++i) WAIT(50);
    const bool off = !toneWorn(me);
    util::log("skin: tone %08X %s: this skin has no tone piece", t, off ? "off" : "didn't come off");
    return off;
}

bool ownHasTone(const Ped& me);

// Medium, Style 0 is no tone piece at all (Lucia has none): the game shows the body's own colour then. A pick like the others: on a body that
// has a tone of its own it's a change, kept as one (kNone), on one without it's how it was.
bool toneBare(const Ped& me) {
    if (toneWorn(me) && !toneOff(me)) return false;
    if (ownHasTone(me)) setWant(kToneCat, kNone, -1);
    else jobWant().erase(kToneCat);
    return true;
}

// ---- changes, on the worker --------------------------------------------------------------------

bool skinCan(std::string* why) {
    const Ped me = game::me();
    if (!game::exists(me) || (!eligible(me) && !leftAlone(me))) { *why = "only on Jason, Lucia or human peds"; return false; }
    if (metaped::handsOff(me, why)) return false;  // asked now, not the answer kept
    if (wearlook::active()) { *why = "take the worn look off first"; return false; }
    if (nativeWardrobe::hereBusy()) { *why = "Close the shop menu first."; return false; }
    return true;
}

// One Skin job at a time. False: busy, or not on this ped (said, unless quiet).
bool skinJob(bool quiet, std::function<void(const Ped&)> fn) {
    std::string why;
    if (g_busy || jobs::busy()) { if (!quiet) util::toast("Skin: busy"); return false; }
    if (!skinCan(&why)) { if (!quiet) util::notify("Skin: %s", tr(why.c_str()).c_str()); return false; }
    g_busy = true;
    const Ped who = game::me();
    if (!jobs::post("Skin", [fn, who, quiet] {
        if (!g_off && game::me() == who && !wearlook::active() && !metaped::handsOff(who)) {
            g_jobLead = tanLead(), g_jobPed = who;
            rememberOwn(who);
            if (!quiet) failsafe::beforeChange("Skin");
            fn(who);
            saveIni();
            keepAsOwn(who);
        }
        g_jobLead = -1;
        g_missing = 0;
        g_applying = {};
        g_busy = false;
    })) {
        g_busy = false;
        return false;
    }
    return true;
}

void takeNow(const std::vector<Layer>& ls) {
    for (const Layer& l : ls) g_take.taken.insert(l.item);
    if (!ls.empty()) hidePublish();
}

// Puts a layer on at a strength (-1: as it is). The game reads the strength when it builds the skin, so a worn layer
// whose strength changes is put on again. The new piece goes on before the old one of its category comes off.
// The look's own layers of the category stop showing (lookOwn: only this one, which goes on in its place).
bool putOn(const Ped& me, uint32_t cat, uint32_t item, int strength, bool lookOwn = false) {
    g_noRoom = false;
    if (!pinForItem(item, me)) return false;
    std::vector<Layer> under;
    if (hookReady())
        for (const Layer& l : lookShows(me, [cat](uint32_t c) { return c == cat; }))
            if (!lookOwn || l.item == item) under.push_back(l);
    takeNow(under);
    const bool on = hasItem(me, item);
    const int was = strength >= 0 ? strengthOf(item, strength) : -1;
    if (on && under.empty() && (was < 0 || was == strength)) return true;
    if (!roomFor(me, cat) && !(pack(me) && roomFor(me, cat))) {  // before anything comes off: it couldn't go back on
        util::log("skin: no room for %08X (%s): %d records", item, catName(cat).c_str(), recordCount(me));
        if (was >= 0) strengthOf(item, was);
        for (const Layer& l : under) g_take.taken.erase(l.item);
        if (!under.empty()) hidePublish();
        g_noRoom = true;
        return false;
    }
    if (on) metaped::removePiece(me, item), WAIT(150);
    Piece pc;
    pc.cat = cat, pc.item = item;
    int tried = 0;
    if (wearPieces(me, {pc}, &tried) > 0) return true;
    if (was >= 0) strengthOf(item, was);  // other bodies may wear it too
    for (const Layer& l : under) g_take.taken.erase(l.item);
    if (!under.empty()) hidePublish();
    return false;
}

// Many pieces, as many together as there are places for. The first `sure` were worn a moment ago, so each has a place.
int wearMany(const Ped& me, const std::vector<Piece>& ps, size_t sure) {
    int ok = 0, tried = 0;
    for (size_t at = 0; at < ps.size();) {
        int n = recordCount(me);
        if (n >= kRecords) { g_noRoom = true; break; }
        if (n >= 0 && kRecordsNew - n < 4 && int(ps.size() - at) > std::max(at < sure ? 1 : 0, kRecordsNew - n)) {
            std::vector<metaped::Worn> w;
            metaped::worn(me, &w);
            if (unusedRecords(me, n, w) < 4 && pack(me)) n = recordCount(me);
        }
        size_t room = n < 0 ? ps.size() : size_t(std::max(0, kRecordsNew - n));
        if (!room) {
            if (at >= sure && !roomFor(me, ps[at].cat)) {
                util::log("skin: no room for %08X (%s): %d records", ps[at].item, catName(ps[at].cat).c_str(), n);
                g_noRoom = true, ++at;
                continue;
            }
            room = 1;
        }
        const size_t end = std::min(ps.size(), at + room);
        ok += wearPieces(me, std::vector<Piece>(ps.begin() + at, ps.begin() + end), &tried);
        at = end;
    }
    return ok;
}

// putOn for many layers (no tone): what has to change comes off together and goes on together, so the skin is built once
// or twice, not once a layer. again: also those already as asked (the tone under them changed). Which are on after.
std::set<uint32_t> putAll(const Ped& me, const std::vector<Piece>& ps, bool again = false) {
    std::set<uint32_t> ok;
    std::vector<Piece> go, fresh;
    std::map<uint32_t, int> before;  // the strengths changed here
    g_noRoom = false;
    const bool full = recordCount(me) >= kRecords;
    for (const Piece& p : ps) {
        const uint32_t cat = p.cat;
        if (full || (hookReady() && !lookShows(me, [cat](uint32_t c) { return c == cat; }).empty())) {
            if (putOn(me, p.cat, p.item, p.strength, p.look)) ok.insert(p.item);  // the look's own is taken over one by one
            continue;
        }
        if (!pinForItem(p.item, me)) continue;
        const bool on = hasItem(me, p.item);
        const int was = p.strength >= 0 ? strengthOf(p.item, p.strength) : -1;
        if (on && !again && (was < 0 || was == p.strength)) { ok.insert(p.item); continue; }
        if (was >= 0) before[p.item] = was;
        Piece q;
        q.cat = p.cat, q.item = p.item;
        (on ? go : fresh).push_back(q);
    }
    const size_t sure = go.size();
    for (const Piece& p : go) metaped::removePiece(me, p.item);
    if (sure) WAIT(150);
    go.insert(go.end(), fresh.begin(), fresh.end());
    if (go.empty()) return ok;
    wearMany(me, go, sure);
    std::vector<metaped::Worn> now;
    for (const Piece& p : go)
        if (hasItem(me, p.item, &now)) ok.insert(p.item);
    for (size_t i = 0; i < sure; ++i)  // none that was on is left off: once more by itself
        if (!ok.count(go[i].item) && wearMany(me, {go[i]}, 1) > 0) ok.insert(go[i].item);
    for (const auto& b : before)
        if (!ok.count(b.first)) strengthOf(b.first, b.second);  // it isn't on: other bodies may wear it too
    return ok;
}

// The look's layers go on as worn layers of the same style and strength, and the look's own stop showing on this body.
// In a category a piece already fills, the look's is left as it is.
int lookWear(const Ped& me, const std::vector<Layer>& ls) {
    if (ls.empty() || !hookReady()) return 0;
    int ok = 0;
    std::string names;
    for (const Layer& l : ls) {
        std::vector<metaped::Worn> w;
        metaped::worn(me, &w);
        if (std::any_of(w.begin(), w.end(), [&l](const metaped::Worn& x) { return x.cat == l.cat && x.item; })) continue;
        const bool on = putOn(me, l.cat, l.item, l.strength, true);
        names += util::fmt(" %08X:%d%s", l.item, l.strength, on ? "" : "(no)");
        if (!on) { g_take.failed.insert(l.item); continue; }
        ++ok;
        if (!jobWant().count(l.cat)) setWant(l.cat, l.item, l.strength, true);
    }
    if (!names.empty()) util::log("skin: %d of %zu layers of the look worn by Skin:%s", ok, ls.size(), names.c_str());
    return ok;
}

// Every layer in these categories off, the look's own too. How many.
int takeOff(const Ped& me, const std::function<bool(uint32_t)>& in) {
    if (hookReady()) {
        lookWear(me, lookShows(me, in));  // worn first: taking them off then makes the game build the skin without them
        takeNow(lookShows(me, in));       // and any the look has under a piece
    }
    std::vector<metaped::Worn> w;
    metaped::worn(me, &w);
    int off = 0;
    for (const metaped::Worn& x : w)
        if (x.item && x.cat != kToneCat && skinCat(x.cat) && in(x.cat)) metaped::removePiece(me, x.item), ++off;
    if (off) g_full = false, WAIT(150);
    return off;
}

// A new tone makes the game build the skin from the tone up and the layers on it are lost, though they're still worn:
// they all go on again. `fresh`: items that went on after the tone.
void layersAgain(const Ped& me, const std::set<uint32_t>& fresh = {}) {
    const double t0 = util::now();
    lookWear(me, lookShows(me, [](uint32_t c) { return g_knownCats.count(c) != 0; }));
    std::vector<metaped::Worn> w;
    metaped::worn(me, &w);
    std::vector<Piece> ps;
    for (const Piece& p : skinPieces(w))
        if (p.cat != kToneCat && !fresh.count(p.item)) ps.push_back(p);
    if (ps.empty()) return;
    if (recordCount(me) >= kRecords) { util::log("skin: the list of records is full: the layers stay as they are"); return; }
    // Only what can go back on comes off.
    ps.erase(std::remove_if(ps.begin(), ps.end(), [&me](const Piece& p) { return !p.lo && !pinForItem(p.item, me); }), ps.end());
    for (const Piece& p : ps) metaped::removePiece(me, p.item);
    WAIT(200);
    int tried = 0;
    int ok = wearMany(me, ps, ps.size());
    const int first = ok;
    if (ok < int(ps.size())) {  // one more try for those the game didn't take, one at a time
        std::vector<metaped::Worn> now;
        std::vector<Piece> left;
        for (const Piece& p : ps)
            if (!hasItem(me, p.item, &now)) left.push_back(p);
        for (const Piece& p : left) ok += wearPieces(me, {p}, &tried);
    }
    util::log("skin: %d of %zu layers on again over the tone (%.2f s, %d together, %d records)", ok, ps.size(), util::now() - t0, first,
              recordCount(me));
}

// A pick from a page.
void layerApply(uint32_t cat, uint32_t item, int str) {
    skinJob(false, [cat, item, str](const Ped& me) {
        if (cat == kToneCat && item == kNone) {
            const uint32_t was = toneWorn(me);
            if (!toneBare(me)) { util::notify("Skin: the game didn't take the tone off"); return; }
            if (was) redoSoon(me);
            return;
        }
        if (g_full && !hasItem(me, item)) { util::notify("Skin: the game takes no more pieces: Restore Original first"); return; }
        if (!pinForItem(item, me)) { util::notify("Skin: this style has no version for this body"); return; }
        const uint32_t toneWas = cat == kToneCat ? toneWorn(me) : 0;
        if (!putOn(me, cat, item, cat == kToneCat ? -1 : str)) {
            util::notify(g_noRoom ? "Skin: no room for another layer: take one off to add this one"
                                : g_full ? "Skin: the game takes no more pieces: Restore Original first"
                                : "Skin: the game didn't take the layer");
            return;
        }
        setWant(cat, item, str >= 0 ? str : strengthOf(item));
        g_offRows.erase(cat);
        if (cat == kToneCat) {
            g_toneActive = item;
            if (toneWas != item) redoSoon(me);
        }
    });
}

void removeCats(const std::set<uint32_t>& cats, bool told) {
    for (uint32_t c : cats) g_pending.erase(c);
    skinJob(false, [cats, told](const Ped& me) {
        auto in = [&cats](uint32_t c) { return cats.count(c) != 0; };
        std::vector<metaped::Worn> w;
        metaped::worn(me, &w);
        std::set<uint32_t> had;
        for (const metaped::Worn& x : w)
            if (x.item && in(x.cat)) had.insert(x.cat);
        for (const Layer& l : lookShows(me, in)) had.insert(l.cat);
        for (const Piece& p : g_own)
            if (in(p.cat)) had.insert(p.cat);
        const int off = takeOff(me, in);
        for (uint32_t c : cats)
            if (had.count(c)) setWant(c, kNone, -1);
            else jobWant().erase(c);
        if (told) util::notify("Skin: %d layers removed", off);
        if (g_pending.empty()) ui::refresh();
    });
}

// Restore: the body's skin layers as they were before Skin changed them, in some categories (empty: all of them).
// Only skin layers: the character, its clothes and its look stay as they are.
void restoreSkin(const std::set<uint32_t>& only, const char* what) {
    const bool all = only.empty();
    auto in = [only, all](uint32_t cat) { return all || only.count(cat) != 0; };
    const std::string label = what;
    if (!skinJob(false, [in, all, label](const Ped& me) {
        if (all) {  // here and not at the press: a job that doesn't run (another character by then) changes nothing at all
            g_wetHeight = 0, g_wetAmount = 0, g_wetLock = false;
            PED::CLEAR_PED_WETNESS(me);
            sweatClear();
            g_wetLogAt = util::now() + 1.0;
        }
        if (recordCount(me) >= kRecords) {  // nothing would go back on: nothing comes off either
            util::log("skin: %s: the list of records is full, left as it is", label.c_str());
            util::notify("Skin: the game takes no more pieces: restart it, then Restore");
            return;
        }
        const int records = recordCount(me);
        auto& want = jobWant();
        for (auto it = want.begin(); it != want.end();) it = in(it->first) ? want.erase(it) : std::next(it);
        for (auto it = g_offRows.begin(); it != g_offRows.end();) it = in(it->first) ? g_offRows.erase(it) : std::next(it);
        // Strengths back first: a worn layer whose strength changed goes on again to show it.
        std::set<uint32_t> redo;
        for (auto it = g_strOrig.begin(); it != g_strOrig.end();) {
            const auto c = g_itemCat.find(it->first);
            if (c != g_itemCat.end() && !in(c->second)) { ++it; continue; }
            const int was = strengthRaw(it->first, it->second);
            if (was >= 0 && was != it->second) redo.insert(it->first);
            it = was >= 0 ? g_strOrig.erase(it) : std::next(it);
        }
        std::vector<Piece> own;
        for (const Piece& p : g_own)
            if (in(p.cat) && !(p.look && !lookTaken(me, p.item))) own.push_back(p);  // the look still shows its own itself
        std::vector<metaped::Worn> w;
        metaped::worn(me, &w);
        int off = 0;
        const uint32_t toneWas = toneWorn(me);
        for (const metaped::Worn& x : w) {
            if (!x.item || x.cat == kToneCat || !skinCat(x.cat) || !in(x.cat)) continue;
            const bool mine = std::any_of(own.begin(), own.end(), [&x](const Piece& p) { return p.item == x.item; });
            if (!mine || redo.count(x.item)) metaped::removePiece(me, x.item), ++off;
        }
        if (off) WAIT(150);
        if (all || off) g_full = false;
        int ok = 0, todo = 0;
        for (const Piece& p : own)  // the tone is the lowest layer
            if (p.cat == kToneCat && p.item != toneWas) ++todo, ok += putOn(me, p.cat, p.item, -1) ? 1 : 0;
        const bool ownTone = std::any_of(own.begin(), own.end(), [](const Piece& p) { return p.cat == kToneCat; });
        if (in(kToneCat) && toneWas && !ownTone && me == g_ownPed) {
            if (toneOff(me)) ++off;
            else ++todo;
        }
        std::set<uint32_t> fresh;
        std::vector<Piece> need;
        for (const Piece& p : own) {
            if (p.cat == kToneCat) continue;
            const bool there = hasItem(me, p.item);
            const int s = there ? strengthOf(p.item) : -1;
            if (!there || (p.strength >= 0 && s != p.strength)) need.push_back(p);
            else if (p.look) setWant(p.cat, p.item, p.strength, true);
        }
        todo += int(need.size());
        if (!need.empty()) fresh = putAll(me, need);
        ok += int(fresh.size());
        for (const Piece& p : need)
            if (fresh.count(p.item)) { if (p.look) setWant(p.cat, p.item, p.strength, true); }
            else if (!p.look) setWant(p.cat, p.item, p.strength);  // keepTick tries on, and skin.ini keeps what's the body's own
        g_toneActive = toneWorn(me);
        if (g_toneActive != toneWas) layersAgain(me, fresh), redoDone(me);
        util::log("skin: %s: %d off, %d of %d back (records %d -> %d)", label.c_str(), off, ok, todo, records, recordCount(me));
        // Keep Changes in Save (0.14.2) may have written the changed skin into the save with their clothes: written again.
        if (g_jobLead < 2) wardrobe::skinRestored(g_jobLead);
        if (ok < todo) util::notify("Skin: some own layers didn't come back");
        else util::toast("Skin: %s", tr(label.c_str()).c_str());
        ui::refresh();
    })) return;
    for (auto it = g_pending.begin(); it != g_pending.end();) it = in(it->first) ? g_pending.erase(it) : std::next(it);
}

void restoreOwn() { restoreSkin({}, "own skin back"); }

// ---- INI persistence ---------------------------------------------------------------------------

void saveIni() {
    if (!g_loaded) return;
    util::Ini ini;
    ini.set("preset.slots", util::fmt("%d", g_presetSlots));
    ini.set("wet.lock", g_wetLock ? "1" : "0");
    ini.set("wet.height", util::fmt("%.2f", g_wetHeight));
    ini.set("wet.amount", util::fmt("%.2f", g_wetAmount));
    ini.set("sweat.lock", g_sweatLock ? "1" : "0");
    ini.set("sweat.value", util::fmt("%.1f", g_sweat));
    for (int l = 0; l < 2; ++l) {
        std::vector<Piece> v;
        for (const auto& w : g_want[l]) {
            if (w.second.own) continue;
            Piece p;
            p.cat = w.first, p.item = w.second.item, p.strength = w.second.strength;
            v.push_back(p);
        }
        ini.set(util::fmt("skin.%d", l), piecesText(v));
        ini.set(util::fmt("own.%d", l), g_ownSaved[l]);
    }
    std::string orig;
    for (const auto& s : g_strOrig) orig += util::fmt("%s%08X:%d", orig.empty() ? "" : ",", s.first, s.second);
    ini.set("strength.run", orig.empty() ? "" : gameRun());
    ini.set("strength.orig", orig);
    ini.set("ped.run", g_ownNpc.empty() ? "" : gameRun());
    ini.set("ped.of", g_ownNpcOf);
    ini.set("ped.own", g_ownNpc);
    ini.set("sweat.run", g_sweatHeld ? gameRun() : "");
    ini.set("sweat.ped", g_sweatHeld ? util::fmt("%016llX:%016llX", (unsigned long long)g_sweatPed.a, (unsigned long long)g_sweatPed.b) : "");
    ini.saveSoon(path(L"skin.ini"), "# Kerosene Skin: 0 Lucia, 1 Jason; skin: what Skin changed, own: what was there before\n");
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    loadItems();
    loadNumbers();
    util::Ini ini;
    ini.load(path(L"skin.ini"));
    g_wetLock = ini.get("wet.lock", "0") != "0";
    g_wetHeight = std::clamp(float(std::atof(ini.get("wet.height", "0").c_str())), 0.0f, 2.0f);
    g_wetAmount = std::clamp(float(std::atof(ini.get("wet.amount", "0").c_str())), 0.0f, 1.0f);
    g_sweatLock = ini.get("sweat.lock", "0") != "0";
    g_sweat = std::clamp(float(std::atof(ini.get("sweat.value", "0").c_str())), 0.0f, 100.0f);
    if (g_wetLock || g_sweatLock) g_wetLogAt = util::now() + 3.0;
    g_presetSlots = std::clamp(std::atoi(ini.get("preset.slots", "15").c_str()), kPresetSlots, kPresetMost);
    if (const std::string run = ini.get("strength.run", ""); !run.empty() && run == gameRun()) {
        for (const std::string& e : util::split(ini.get("strength.orig", ""), ',')) {
            const std::vector<std::string> f = util::split(e, ':');
            const uint32_t item = f.size() == 2 ? uint32_t(strtoul(f[0].c_str(), nullptr, 16)) : 0;
            if (item) g_strOrig.emplace(item, std::clamp(std::atoi(f[1].c_str()), 0, 100));
        }
        if (!g_strOrig.empty()) util::log("skin: %zu strengths as the game had them, from before the reload", g_strOrig.size());
    }
    if (const std::string run = ini.get("ped.run", ""); !run.empty() && run == gameRun())
        g_ownNpc = ini.get("ped.own", ""), g_ownNpcOf = ini.get("ped.of", "");
    if (const std::string run = ini.get("sweat.run", ""); !run.empty() && run == gameRun()) {  // held before a reload
        const std::vector<std::string> f = util::split(ini.get("sweat.ped", ""), ':');
        if (f.size() == 2) {
            g_sweatPed.a = strtoull(f[0].c_str(), nullptr, 16), g_sweatPed.b = strtoull(f[1].c_str(), nullptr, 16);
            g_sweatHeld = true;
            if (!g_sweatLock && g_sweat <= 0.1f) g_sweatClearUntil = util::now();  // Clear Sweat: let go on the next tick
        }
    }
    for (int l = 0; l < 2; ++l) {
        g_ownSaved[l] = ini.get(util::fmt("own.%d", l), "");
        for (const Piece& p : piecesFrom(ini.get(util::fmt("skin.%d", l), ""), false, piecesFrom(g_ownSaved[l], true))) {
            Want w;
            w.item = p.item, w.strength = p.strength;
            g_want[l][p.cat] = w;
        }
    }
    util::log("skin: changes kept: Lucia %zu, Jason %zu", g_want[0].size(), g_want[1].size());
}

// ---- kept on -----------------------------------------------------------------------------------
// The game takes layers off when it dresses the character again (a respawn, other clothes, a load). What Skin put on,
// or took off, is put right again, whatever kind of layer it is.

std::vector<uint32_t> keepMissing(const Ped& me) {
    std::vector<uint32_t> out;
    const int lead = tanLead();
    std::vector<metaped::Worn> w;
    if (!metaped::worn(me, &w) || w.empty()) return out;
    const std::vector<Layer> shows = g_hookState >= 0 ? lookShows(me, [](uint32_t) { return true; }) : std::vector<Layer>();
    for (const auto& kv : g_want[lead]) {
        const uint32_t cat = kv.first;
        const Want& k = kv.second;
        const auto f = g_fails.find(cat);
        if (f != g_fails.end() && f->second >= 3) continue;
        if (k.item != kNone && lead < 2 && wardrobe::skinLayerOff(me, k.item)) continue;  // kept off in Body Layers
        bool on = false, any = false;
        for (const metaped::Worn& x : w)
            if (x.cat == cat && x.item) any = true, on |= x.item == k.item;
        const bool under = layerIn(shows, cat) != nullptr;
        bool ok = k.item == kNone ? !any && !under : on && (k.own || !under);
        if (ok && k.item != kNone && k.strength >= 0) {
            const int s = strengthOf(k.item);
            ok = s < 0 || s == k.strength;
        }
        if (!ok) out.push_back(cat);
    }
    return out;
}

void keepPut(const Ped& me, const std::vector<uint32_t>& cats) {
    const std::map<uint32_t, Want> want = jobWant();
    auto done = [](uint32_t cat, bool ok) { if (ok) g_fails.erase(cat); else ++g_fails[cat]; };
    int ok = 0;
    bool tone = false;
    std::set<uint32_t> none, fresh;
    std::vector<Piece> put;
    for (uint32_t c : cats) {
        const auto k = want.find(c);
        if (k == want.end()) continue;
        if (k->second.item == kNone) none.insert(c);
        else if (c == kToneCat) {
            tone = putOn(me, c, k->second.item, -1);
            done(c, tone), ok += tone ? 1 : 0;
        }
    }
    if (none.count(kToneCat)) tone = toneOff(me);
    if (!none.empty()) {
        takeOff(me, [&none](uint32_t c) { return none.count(c) != 0; });
        std::vector<metaped::Worn> w;
        metaped::worn(me, &w);
        for (uint32_t c : none) {
            const bool gone = std::none_of(w.begin(), w.end(), [c](const metaped::Worn& x) { return x.cat == c && x.item; });
            done(c, gone), ok += gone ? 1 : 0;
        }
    }
    for (uint32_t c : cats) {
        const auto k = want.find(c);
        if (k == want.end() || c == kToneCat || k->second.item == kNone) continue;
        Piece p;
        p.cat = c, p.item = k->second.item, p.strength = k->second.strength, p.look = k->second.own;
        put.push_back(p);
    }
    if (!put.empty()) fresh = putAll(me, put);
    for (const Piece& p : put) {
        const bool on = fresh.count(p.item) != 0;
        ok += on ? 1 : 0;
        done(p.cat, on);
    }
    if (tone) layersAgain(me, fresh), redoDone(me);
    std::string names;
    for (uint32_t c : cats) names += " " + catName(c) + ",";
    util::log("skin: kept on: %d of %zu put right:%s", ok, cats.size(), names.c_str());
}

// What's worn, in any order: all of it, and the clothes alone (no skin layer, no tone).
bool wornSums(const Ped& me, uint64_t* all, uint64_t* dress) {
    std::vector<metaped::Worn> w;
    if (!metaped::worn(me, &w) || w.empty()) return false;
    *all = *dress = 1;
    for (const metaped::Worn& x : w) {
        uint64_t h = ((uint64_t(x.cat) << 32) | x.item) * 0x9E3779B97F4A7C15ull;
        h = (h ^ (h >> 29)) * 0xBF58476D1CE4E5B9ull;
        h ^= h >> 32;
        *all += h;
        if (x.cat != kToneCat && !skinCat(x.cat)) *dress += h;
    }
    return true;
}

// ---- the wardrobe's copy ---
// The game's wardrobe hides Jason or Lucia and shows a copy of them, made with what they wear. Each outfit tried on
// dresses the copy again with their own skin, so what Skin changed goes on the copy as well.

struct Twin {
    Ped ped;
    uint64_t all = 0, dress = 0;  // what it wore at the last look; its clothes at the last repair
    double at = 0, notBefore = 0; // when what it wears last changed; no repair before
    int tries = 0;                // repairs in the same clothes
};
Twin g_twin;

// Your own nearby list holds about 16 peds, so in a street the copy may not be on it: once a second the game is asked for
// the ped at this very spot, and the lists of a few peds around are read too. Once found it's kept while it stands there.
Ped twinOf(const Ped& me, double now) {
    const bool hidden = !ENTITY::IS_ENTITY_VISIBLE(me);
    if (!hidden && now - g_keepWornAt > 20.0) return Ped();
    const uint64_t model = game::modelOf(me);
    const Vector3 at = game::coords(me);
    auto is = [&](const Ped& p) {
        return game::exists(p) && p != me && game::modelOf(p) == model &&
               game::dist(game::coords(p), at) < (hidden ? 1.5f : 0.3f) && ENTITY::IS_ENTITY_VISIBLE(p);
    };
    if (g_twin.ped.valid() && is(g_twin.ped)) return g_twin.ped;
    for (const Ped& p : game::nearbyPeds(3.f, 16))
        if (is(p)) return p;
    static double wide = 0;
    if (!hidden || now < wide || game::npcSwitchBlocked() ||
        game::dist(CAM::GET_FINAL_RENDERED_CAM_COORD(), at) > 10.f) return Ped();
    wide = now + 1.0;
    Entity e;
    if (PED::GET_CLOSEST_PED(at, 2.f, TRUE, TRUE, reinterpret_cast<Any>(&e), FALSE, FALSE, FALSE, FALSE) && is(e)) return e;
    int lists = 0;
    for (const Ped& near1 : game::nearbyPeds(40.f, 6)) {
        ++lists;
        for (const Ped& p : game::pedsNear(near1, 32))
            if (is(p)) return p;
    }
    static double said = 0;
    if (now > said) {
        said = now + 10.0;
        util::log("skin: this body is hidden and no wardrobe copy was found (the closest ped here: %s, %d lists read)",
                  !e.valid() ? "none" : e == me ? "this body" : "another", lists);
    }
    return Ped();
}

// The kept changes the copy doesn't show.
std::vector<Piece> twinMissing(const Ped& me, const std::map<uint32_t, Want>& want, const std::vector<metaped::Worn>& w) {
    std::vector<Piece> out;
    for (const auto& kv : want) {
        const uint32_t item = kv.second.item;
        if (item != kNone && wardrobe::skinLayerOff(me, item)) continue;  // kept off in Body Layers
        bool on = false, any = false;
        for (const metaped::Worn& x : w)
            if (x.cat == kv.first && x.item) any = true, on |= x.item == item;
        if (item == kNone ? !any : on) continue;
        Piece p;
        p.cat = kv.first, p.item = item, p.strength = kv.second.strength;
        out.push_back(p);
    }
    return out;
}

// The copy is on screen, so everything is loaded first and then changed in as few frames as the game allows.
void twinPut(const Ped& me, const Ped& twin, const std::map<uint32_t, Want>& want) {
    const double t0 = util::now();
    std::vector<metaped::Worn> w;
    if (!metaped::worn(twin, &w) || w.empty()) return;
    struct Go { Piece piece; metaped::PieceKey key; };
    std::vector<Go> put, tone;
    auto ready = [&twin](const Piece& p, std::vector<Go>* to) {
        Go g;
        g.piece = p;
        if (p.lo) g.key.lo = p.lo, g.key.hi = p.hi, g.key.gender = p.gender;
        else if (!metaped::pieceKey(twin, p.item, &g.key)) return false;
        if (!waitLoaded(g.key)) return false;
        to->push_back(g);
        return true;
    };
    // A layer that ends up on neither body gets the strength it had back: other bodies may wear it too.
    struct Strengths {
        const Ped &me, &twin;
        std::map<uint32_t, int> was;
        ~Strengths() {
            for (const auto& s : was)
                if (!hasItem(twin, s.first) && !hasItem(me, s.first)) strengthOf(s.first, s.second);
        }
    } strengths{me, twin, {}};
    std::set<uint32_t> cats;
    bool bare = false;  // the tone comes off, with none in its place
    const std::vector<Piece> miss = twinMissing(me, want, w);
    for (const Piece& p : miss) {
        if (p.cat == kToneCat && p.item == kNone) { bare = true; continue; }
        if (p.item == kNone) { cats.insert(p.cat); continue; }
        if (!pinForItem(p.item, twin)) continue;
        if (p.cat != kToneCat && p.strength >= 0)
            if (const int s = strengthOf(p.item, p.strength); s >= 0 && s != p.strength) strengths.was[p.item] = s;
        if (ready(p, p.cat == kToneCat ? &tone : &put)) cats.insert(p.cat);
    }
    // The layers the copy keeps go on again over a new tone, as on the body itself.
    std::vector<uint32_t> off;
    for (const Piece& p : skinPieces(w)) {
        if (p.cat == kToneCat) {
            if (bare) off.push_back(p.item);
            continue;
        }
        if (!cats.count(p.cat) && ((tone.empty() && !bare) || !ready(p, &put))) continue;
        off.push_back(p.item);
    }
    if (!game::exists(twin)) return;
    // A copy whose list of records is full takes no more clothes either: the wardrobe would show the old ones. So it's
    // packed between two lots, and where that can't be done it gets only as many layers as leave it places.
    constexpr int kTwinMost = kRecordsNew - 1;
    if (g_twinPackBad && recordCount(twin) >= kTwinMost) return;
    for (uint32_t item : off) metaped::removePiece(twin, item);
    for (const Go& g : tone) metaped::wearPiece(twin, g.key);
    if (!off.empty() || !tone.empty()) WAIT(150);
    const int before = recordCount(twin);
    size_t at = 0;
    while (at < put.size() && game::exists(twin)) {
        const int n = recordCount(twin);
        const size_t room = n < 0 ? put.size() : size_t(std::max(0, kTwinMost - n));
        if (!room) {
            if (g_twinPackBad || n >= kRecords) break;
            const int now = rebuiltRecords(twin, n);
            if (now < 0 || now >= kTwinMost) { g_twinPackBad = true; break; }
            continue;
        }
        const size_t end = std::min(put.size(), at + room);
        for (; at < end; ++at) metaped::wearPiece(twin, put[at].key);
        for (int i = 0; at < put.size() && i < 20 && game::exists(twin) && !hasItem(twin, put[at - 1].piece.item); ++i) WAIT(50);
        if (at < put.size()) WAIT(100);
        if (at < put.size() && recordCount(twin) == n) break;  // nothing landed: the careful way, or the next try
    }
    const size_t skipped = put.size() - at;
    put.resize(at);
    const double t1 = util::now();
    WAIT(100);
    // Whatever the game didn't take at once goes on the careful way.
    std::vector<metaped::Worn> now;
    if (!game::exists(twin) || !metaped::worn(twin, &now)) return;
    std::vector<Piece> left;
    for (const std::vector<Go>* v : {&tone, &put})
        for (const Go& g : *v)
            if (!hasItem(twin, g.piece.item, &now)) left.push_back(g.piece);
    int tried = 0;
    const int room = kTwinMost - std::max(0, recordCount(twin));
    if (int(left.size()) > room) left.resize(size_t(std::max(0, room)));
    const int later = left.empty() ? 0 : wearPieces(twin, left, &tried);
    util::log("skin: wardrobe copy: %zu changes were missing, %zu of %zu pieces put on at once, %d after%s, %zu left out (%.2f s, records %d -> %d)", miss.size(),
              put.size() + tone.size() - left.size(), put.size() + tone.size(), later, tone.empty() ? "" : ", with the tone", skipped,
              t1 - t0, before, recordCount(twin));
}

void twinTick(double now) {
    static double next = 0;
    if (now < next) return;
    next = now + (g_twin.ped.valid() ? 0.03 : 0.25);
    const Ped me = game::me();
    const int lead = tanLead();
    if (!g_loaded || lead > 1 || g_want[lead].empty() || g_busy || !safeNow() || !g_pending.empty() || redoOf(me) ||
        !game::exists(me)) return;
    const Ped twin = twinOf(me, now);
    if (!twin.valid()) { g_twin = Twin(); return; }
    if (twin != g_twin.ped) g_twin = Twin(), g_twin.ped = twin, util::log("skin: wardrobe copy found");
    uint64_t all = 0, dress = 0;
    if (!wornSums(twin, &all, &dress)) return;
    if (all != g_twin.all) { g_twin.all = all, g_twin.at = now; return; }
    if (now - g_twin.at < 0.1) return;
    std::vector<metaped::Worn> w;
    const std::map<uint32_t, Want> want = g_want[lead];
    if (!metaped::worn(twin, &w) || w.empty() || twinMissing(me, want, w).empty()) return;
    if (dress != g_twin.dress) g_twin.dress = dress, g_twin.tries = 0, g_twin.notBefore = 0;
    if (now < g_twin.notBefore || g_twin.tries >= 4) return;
    g_busy = true;
    if (!jobs::post("Skin", [me, twin, want] {
            if (!g_off && game::me() == me && game::exists(twin) && !wearlook::active()) twinPut(me, twin, want);
            g_busy = false;
        })) {
        g_busy = false;
        return;
    }
    ++g_twin.tries;
    g_twin.notBefore = now + 1.0;
}

// Looks at what's worn four times a second and checks the skin as soon as a change has settled, so trying clothes on in
// the wardrobe doesn't leave the skin bare. Nothing changed: a check every 2 s, and two in a row have to miss something.
// The wait between repairs grows only while the clothes stay the same: then something keeps undoing them.
void keepTick(double now) {
    if (now < g_keepNext) return;
    g_keepNext = now + 0.25;
    const Ped me = game::me();
    if (!g_loaded || !game::exists(me) || !eligible(me) || g_busy || !safeNow() || !g_pending.empty() || redoOf(me)) {
        g_missing = 0, g_keepWorn = 0;
        return;
    }
    bodySync(me);
    if (g_want[tanLead()].empty() || g_full) { g_missing = 0; return; }
    uint64_t all = 0, dress = 0;
    if (!wornSums(me, &all, &dress)) { g_missing = 0, g_keepWorn = 0; return; }
    if (all != g_keepWorn) {
        g_keepWorn = all, g_keepWornAt = now, g_keepChanged = true;
        return;
    }
    if (now - g_keepWornAt < 0.5 || now - g_keepBodyAt < 3.0) return;
    if (dress != g_keepDress) {  // other clothes: a fresh start
        g_keepDress = dress;
        g_fails.clear(), g_keepWait = 4.0, g_keepNotBefore = 0;
    }
    if (now < g_keepNotBefore || (!g_keepChanged && now < g_keepLook)) return;
    const bool changed = g_keepChanged;
    g_keepChanged = false, g_keepLook = now + 2.0;
    const std::vector<uint32_t> cats = keepMissing(me);
    if (cats.empty()) {
        g_missing = 0;
        if (g_keepSteady == 0) g_keepSteady = now;
        else if (now - g_keepSteady > 60.0) g_keepWait = 4.0;
        return;
    }
    g_keepSteady = 0;
    if (++g_missing < 2 && !changed) return;
    const double wait = std::min(g_keepWait * 2.0, 120.0), after = now - g_keepWornAt;
    if (!skinJob(true, [cats, changed, after](const Ped& p) {
            if (changed) util::log("skin: worn pieces changed on this body, skin checked %.1f s later", after);
            keepPut(p, cats);
        })) {
        g_keepChanged = changed;
        return;
    }
    g_keepNotBefore = now + g_keepWait;
    g_keepWait = wait;
}

// ---- picks -------------------------------------------------------------------------------------

// A menu pick: put on once the cursor has rested for kSettle (item 0: take the category's layer off).
void schedule(uint32_t cat, uint32_t item, int strength = -1) {
    Pending p;
    p.cat = cat, p.item = item, p.strength = strength, p.at = util::now() + kSettle;
    p.who = game::me(), p.model = game::modelOf(p.who);
    g_pending[cat] = p;
}

// A strength from a page: of the style just picked while it's still on its way, else of the layer that's on.
void scheduleStrength(const std::vector<Layer>& on, uint32_t cat, int strength) {
    const auto it = g_pending.find(cat);
    const Pending* p = it != g_pending.end() ? &it->second : g_busy && g_applying.cat == cat ? &g_applying : nullptr;
    if (p && (p->who != game::me() || p->model != game::modelOf(p->who))) return;  // picked for another body
    const Layer* l = p ? nullptr : layerIn(on, cat);
    const uint32_t item = p ? p->item : l ? l->item : 0;
    const bool pick = p && p != &g_applying && !p->worn;  // not on yet
    if (!item) return;
    schedule(cat, item, strength);
    g_pending[cat].worn = !pick;
}

void pendingTick(double now) {
    if (g_busy || jobs::busy()) return;
    for (auto it = g_pending.begin(); it != g_pending.end(); ++it) {
        if (now < it->second.at) continue;
        const Pending p = it->second;
        g_pending.erase(it);
        if (p.who != game::me() || p.model != game::modelOf(p.who)) return;  // picked for another body
        if (p.worn) {  // taken off in the meantime (Remove All): its strength doesn't bring it back
            const std::vector<Layer> on = layersOn(p.who);
            const Layer* l = layerIn(on, p.cat);
            if (!l || l->item != p.item) return;
        }
        if (p.item) layerApply(p.cat, p.item, p.strength);
        else removeCats({p.cat}, false);
        if (g_busy) g_applying = p;  // until its job is done
        return;
    }
    if (g_redo.empty()) return;
    g_redo.erase(std::remove_if(g_redo.begin(), g_redo.end(), [](const Redo& r) { return !game::exists(r.who) || game::modelOf(r.who) != r.model; }), g_redo.end());
    const Redo* r = redoOf(game::me());
    if (r && now >= r->at && !g_pending.count(kToneCat)) skinJob(true, [](const Ped& me) { redoDone(me), layersAgain(me); });
}

// ---- tan patterns ------------------------------------------------------------------------------

// Patterns of a part, in data file order; ones met on a body but missing from the file come after them.
std::vector<uint32_t> g_tanExtra[3];

std::vector<uint32_t> tanList(int p) {
    std::vector<uint32_t> out = itemsInCat(kTanCats[p]);
    out.insert(out.end(), g_tanExtra[p].begin(), g_tanExtra[p].end());
    return out;
}

void tanSeen(int p, uint32_t item) {
    if (!item) return;
    const std::vector<uint32_t> l = tanList(p);
    if (std::find(l.begin(), l.end(), item) == l.end()) g_tanExtra[p].push_back(item);
}

std::string tanLabel(uint32_t v) {
    if (!v) return tr("None");
    for (int p = 0; p < 3; ++p) {
        const std::vector<uint32_t> l = tanList(p);
        const auto at = std::find(l.begin(), l.end(), v);
        if (at != l.end()) return say("Pattern %d", int(at - l.begin()) + 1);
    }
    return tr("Pattern");
}

// ---- wetness and sweat -------------------------------------------------------------------------

// The game keeps two kinds of water on a body: a line (everything below it is wet) and the whole body, as from rain.
// Its height counts from the middle of the body: -1 the feet, +1 the top of the head. _SET_PED_WETNESS_AMOUNT sets both
// kinds at once, so below full height the whole-body one is put back to what it was, or the line can't be seen.
// Sweat is 0 to 1, and stays where SET_PED_SWEAT put it until it gets a negative value.
//   04E726B0 (ped's number)  the ped's wetness and sweat: +94 line, +9C its level, +3A0 +3A4 +3A8 +3AC whole body, +374 sweat
constexpr float kWetFull = 2.0f;
constexpr uint64_t kWetRva = 0x04E726B0ull;
using WetFn = uint64_t (*)(uint32_t);

static uint64_t callWet(uint64_t fn, uint32_t ecs) {
#if defined(_MSC_VER)
    __try { return reinterpret_cast<WetFn>(fn)(ecs); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
#else
    (void)fn; (void)ecs; return 0;
#endif
}

uint64_t wetData(const Ped& p) {
    static const uint8_t sig[24] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00,
                                    0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x01};
    uint64_t base = 0;
    uint32_t ecs = 0;
    uint8_t code[sizeof sig] = {};
    const uint64_t ped = game::exists(p) ? metaped::pedObject(p) : 0;
    if (!ped || !gameBaseOk(&base) || !safeCopy(code, reinterpret_cast<const void*>(base + kWetRva), sizeof code) ||
        std::memcmp(code, sig, sizeof sig) != 0 || !safeRd(ped + 0x9C, ecs) || !ecs) return 0;
    const uint64_t d = callWet(base + kWetRva, ecs);
    return d > 0x10000 ? d : 0;
}

// fresh: a new choice in the menu, so water on the whole body from an earlier one goes. Otherwise rain stays as it is.
void wetApply(bool fresh) {
    const Ped me = game::me();
    if (!game::exists(me) || leftAlone(me)) return;
    if (g_wetHeight < 0.01f || g_wetAmount < 0.01f) return;
    const bool full = g_wetHeight >= kWetFull - 0.01f;
    const uint64_t d = full ? 0 : wetData(me);
    float body[4] = {};
    const bool known = d && safeCopy(body, reinterpret_cast<const void*>(d + 0x3A0), sizeof body);
    PED::SET_PED_WETNESS_HEIGHT(me, g_wetHeight - 1.0f);
    PED::_SET_PED_WETNESS_AMOUNT(me, g_wetAmount);
    PED::SET_PED_WETNESS_ENABLED_THIS_FRAME(me);
    if (!known) return;
    if (fresh) body[0] = body[1] = body[3] = 0.0f;
    safeWrite(d + 0x3A0, body, sizeof body);
}

void wetClear() {
    const Ped me = game::me();
    if (game::exists(me)) PED::CLEAR_PED_WETNESS(me);
}

void sweatRelease();
void sweatApply() {
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (leftAlone(me)) return sweatRelease();  // the ped before gets its own back
    if (g_sweatHeld && g_sweatPed != me && game::exists(g_sweatPed)) PED::SET_PED_SWEAT(g_sweatPed, -1.0f);
    PED::SET_PED_SWEAT(me, g_sweat * 0.01f);
    const bool known = g_sweatHeld && g_sweatPed == me;
    g_sweatPed = me, g_sweatHeld = true;
    if (!known) saveIni();  // a reload of the plugin has to know
}

// The game's own sweat works again.
void sweatRelease() {
    g_sweatClearUntil = 0;
    if (!g_sweatHeld) return;
    if (game::exists(g_sweatPed)) PED::SET_PED_SWEAT(g_sweatPed, -1.0f);
    g_sweatHeld = false;
    saveIni();
}

void sweatClear() {
    g_sweat = 0;
    g_sweatLock = false;
    g_sweatClearUntil = util::now() + 3.0;
    sweatApply();
}

// What the game has now, for the log.
void wetLog() {
    const uint64_t d = wetData(game::me());
    float line = 0, level = 0, body = 0, sweat = 0;
    if (!d || !safeRd(d + 0x94, line) || !safeRd(d + 0x9C, level) || !safeRd(d + 0x3A0, body) || !safeRd(d + 0x374, sweat)) {
        util::log("skin: wetness and sweat of this body can't be read, water height does nothing");
        return;
    }
    util::log("skin: water %.1f m %.0f%%%s, sweat %.0f%%%s; the game has line %.2f level %.2f, whole body %.2f, sweat %.2f",
              g_wetHeight, g_wetAmount * 100.0f, g_wetLock ? " locked" : "", g_sweat, g_sweatLock ? " locked" : "",
              line, level, body, sweat);
}

// The same for the menu, read four times a second.
std::string wetNowText() {
    static std::string text;
    static double at = -1;
    const double now = util::now();
    if (at >= 0 && now >= at && now - at < 0.25) return text;
    at = now;
    const uint64_t d = wetData(game::me());
    float line = 0, level = 0, body = 0, sweat = 0;
    if (!d || !safeRd(d + 0x94, line) || !safeRd(d + 0x9C, level) || !safeRd(d + 0x3A0, body) || !safeRd(d + 0x374, sweat))
        return text = "-";
    text.clear();
    if (level > 0.005f && line > -0.995f) text = say("Water %.1f m, %.0f%%", std::clamp(line + 1.0f, 0.0f, kWetFull), level * 100.0f);
    if (body > 0.005f) text += (text.empty() ? "" : ", ") + say("wet all over %.0f%%", body * 100.0f);
    if (text.empty()) text = tr("Dry");
    return text += ", " + say("sweat %.0f%%", std::max(0.0f, sweat) * 100.0f);
}

void wetTick() {
    if (g_wetLock) wetApply(false);
    const double now = util::now();
    if (g_sweatLock) sweatApply();
    else if (g_sweatClearUntil > now && g_sweatPed == game::me()) sweatApply();
    else if (g_sweatClearUntil > 0) sweatRelease();  // held at 0 long enough, or another character is played now
    if (g_wetLogAt > 0 && now > g_wetLogAt) g_wetLogAt = 0, wetLog();
}

// ---- menu builders: tan ------------------------------------------------------------------------

// A page opened: the look's layers of its categories are taken over, so they can be changed like any other.
void lookTake(const Ped& me, const std::vector<Layer>& on, const std::set<uint32_t>& cats) {
    bodySync(me);
    std::vector<Layer> want;
    for (const Layer& l : on)
        if (l.look && l.cat != kToneCat && cats.count(l.cat) && !g_take.failed.count(l.item)) want.push_back(l);
    if (want.empty() || wearlook::active()) return;
    if (!hookReady()) {
        static bool said = false;
        if (!said) util::notify("Skin: this look's own layers can't be changed here");
        said = true;
        return;
    }
    for (const Layer& l : want) g_take.want[l.item] = l;
}

void lookTick(double now) {
    if (!g_take.want.empty()) {
        std::vector<Layer> put;
        for (const auto& w : g_take.want) put.push_back(w.second);
        if (game::me() != g_take.ped) g_take.want.clear();
        else if (safeNow() && skinJob(true, [put](const Ped& me) { lookWear(me, put); })) g_take.want.clear();
    }
    // The body's place in memory can change when the game makes it again.
    if (!g_take.taken.empty() || g_hidden.n) hidePublish();
    static double next = 0;
    static long mine = 0, other = 0;
    if (now < next) return;
    next = now + 5.0;
    const long m = g_builtMine, o = g_builtOther;
    if (m != mine || o != other)
        util::log("skin: strengths read: this body %ld times (%u layers of its look kept out), other bodies %ld times (left alone)",
                  m - mine, g_hidden.n, o - other);
    mine = m, other = o;
}

// ---- On Now: what's on the body, first on every page --------------------------------------------

bool ownLayer(const Ped& me, uint32_t cat, uint32_t item);
bool menuLayer(uint32_t cat, uint32_t item);
std::string layerStyle(const Layer& l);
std::string toneLabel(uint32_t item);

// The layers on the body, read again four times a second: the rows ask on every frame.
const std::vector<Layer>& layersNow() {
    static std::vector<Layer> on;
    static Ped ped;
    static double at = -1;
    const Ped me = game::me();
    const double now = util::now();
    if (at < 0 || ped != me || now < at || now - at > 0.25) {
        ped = me, at = now;
        on = eligible(me) ? layersOn(me) : std::vector<Layer>();
    }
    return on;
}

std::string layerNow(uint32_t cat) {
    const Layer* l = layerIn(layersNow(), cat);
    if (!l) return tr("None");
    const std::string style = layerStyle(*l);
    return l->look || ownLayer(game::me(), cat, l->item) ? say("Own, %s", style.c_str()) : style;
}

std::string toneNow() {
    const Ped me = game::me();
    if (!eligible(me)) return "-";
    const uint32_t on = toneWorn(me);
    const std::string style = toneLabel(on ? on : kNone);
    return (on ? ownLayer(me, kToneCat, on) : !ownHasTone(me)) ? say("Own tone, %s", style.c_str()) : style;
}

std::string layerCountNow() {
    int n = 0;
    for (const Layer& l : layersNow())
        if (l.cat != kToneCat && menuLayer(l.cat, l.item)) ++n;
    return say(n == 1 ? "%d layer" : "%d layers", n);
}

// One row for each part the page has.
void onNowParts(ui::Menu& m, const uint32_t* cats, const char* const* parts, int n = 3) {
    for (int p = 0; p < n; ++p)
        if (const uint32_t c = cats[p])
            m.info(say("On Now, %s", tr(parts[p]).c_str()).c_str(), "What this part of the body has now. Own: it had it before Skin changed anything.",
                   [c] { return layerNow(c); });
}

void buildTan(ui::Menu& m) {
    load();
    const Ped me = game::me();
    if (!eligible(me)) { m.info("Tan", onlyOn(me)); return; }
    // The lists start at what the body has now.
    uint32_t now[3] = {};
    int str = -1;
    const std::vector<Layer> on = layersOn(me);
    lookTake(me, on, {kTanCats[0], kTanCats[1], kTanCats[2]});
    for (int p = 0; p < 3; ++p)
        if (const Layer* l = layerIn(on, kTanCats[p])) {
            now[p] = l->item;
            tanSeen(p, l->item);
            if (str < 0) str = l->strength;
        }
    if (str >= 0) g_tanStrength = std::clamp(str, 0, 100);
    for (int p = 0; p < 3; ++p) {
        const Layer* l = layerIn(on, kTanCats[p]);
        g_tanPartStr[p] = l && l->strength >= 0 ? std::clamp(l->strength, 0, 100) : g_tanStrength;
    }
    onNowParts(m, kTanCats, kTanParts);
    static std::vector<uint32_t> choices[3];
    for (int p = 0; p < 3; ++p) {
        choices[p] = {0};
        const std::vector<uint32_t> l = tanList(p);
        choices[p].insert(choices[p].end(), l.begin(), l.end());
        std::vector<std::string> opts;
        for (uint32_t v : choices[p]) opts.push_back(tanLabel(v));
        const auto at = std::find(choices[p].begin(), choices[p].end(), now[p]);
        g_tanIdx[p] = at != choices[p].end() ? int(at - choices[p].begin()) : 0;
        m.list(kTanParts[p], &g_tanIdx[p], opts,
               "The tan on this part. A pattern goes on as soon as you stop on it. None: no tan here.",
               [p] {
                   const uint32_t v = choices[p][size_t(std::clamp(g_tanIdx[p], 0, int(choices[p].size()) - 1))];
                   schedule(kTanCats[p], v, v ? g_tanPartStr[p] : -1);
               }).noSave();
        m.integer(say("%s Strength", tr(kTanParts[p]).c_str()).c_str(), &g_tanPartStr[p], 0, 100, 5, "%d%%",
                  "How tanned this part is. The other parts keep theirs.",
                  [p] {
                      const std::vector<Layer> has = layersOn(game::me());
                      scheduleStrength(has, kTanCats[p], g_tanPartStr[p]);
                  }).noSave();
    }
    m.integer("Strength, All Parts", &g_tanStrength, 0, 100, 5, "%d%%",
              "How tanned the skin around the lines is, for all three parts. Most peds have 25 to 65; at 100 the skin "
              "goes much darker.",
              [] {
                  const std::vector<Layer> on = layersOn(game::me());
                  for (int p = 0; p < 3; ++p) {
                      g_tanPartStr[p] = g_tanStrength;
                      scheduleStrength(on, kTanCats[p], g_tanStrength);
                  }
              }).noSave();
    m.action("Remove All", "Takes the tan off all three parts.",
             [] { removeCats({kTanCats[0], kTanCats[1], kTanCats[2]}, true); });
    m.action("Restore Own Tan", "Puts back the tan this body had before Skin changed it.",
             [] { restoreSkin({kTanCats[0], kTanCats[1], kTanCats[2]}, "own tan back"); });
}

// ---- menu builders: skin tone ------------------------------------------------------------------

// Tones in groups, in skin_tones.txt order (ITEMHEX|Group|Name; ITEMHEX|=OTHERHEX hides a duplicate). Tones the file
// doesn't list go in Other.
struct ToneGroup { std::string name; std::vector<uint32_t> items; };
std::vector<ToneGroup> g_toneGroups;
bool g_toneGroupsLoaded = false;

const std::vector<ToneGroup>& toneGroups() {
    if (g_toneGroupsLoaded) return g_toneGroups;
    g_toneGroupsLoaded = true;
    g_toneGroups.clear();
    const std::vector<uint32_t> known = itemsInCat(kToneCat);
    std::set<uint32_t> listed;
    auto add = [](const std::string& group, uint32_t item) {
        for (ToneGroup& g : g_toneGroups)
            if (g.name == group) { g.items.push_back(item); return; }
        g_toneGroups.push_back({group, {item}});
    };
    for (const std::string& l : util::readLines(path(L"skin_tones.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        const std::vector<std::string> f = util::split(l, '|');
        if (f.size() < 2) continue;
        const uint32_t h = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
        const std::string group = util::trim(f[1]);
        if (std::find(known.begin(), known.end(), h) == known.end() || listed.count(h)) continue;
        listed.insert(h);
        if (!group.empty() && group[0] == '=') continue;
        add(f.size() >= 3 && !group.empty() ? group : std::string("Other"), h);
    }
    for (uint32_t t : known)
        if (!listed.count(t)) add("Other", t), listed.insert(t);
    for (ToneGroup& g : g_toneGroups)  // Style 0: no tone piece, the body's own colour
        if (g.name == "Medium") g.items.insert(g.items.begin(), kNone);
    return g_toneGroups;
}

std::string toneLabel(uint32_t item) {
    for (const ToneGroup& g : toneGroups()) {
        const auto at = std::find(g.items.begin(), g.items.end(), item);
        const int first = !g.items.empty() && g.items[0] == kNone ? 0 : 1;  // the number of the first style
        if (at != g.items.end()) return say("%s, Style %d", tr(g.name.c_str()).c_str(), int(at - g.items.begin()) + first);
    }
    return tr("Style");
}

int toneGroupOf(uint32_t item) {
    const std::vector<ToneGroup>& gs = toneGroups();
    for (size_t i = 0; i < gs.size(); ++i)
        if (std::find(gs[i].items.begin(), gs[i].items.end(), item) != gs[i].items.end()) return int(i);
    return -1;
}

void buildTone(ui::Menu& m) {
    load();
    const Ped me = game::me();
    if (!eligible(me)) { m.info("Skin Tone", onlyOn(me)); return; }
    const std::vector<ToneGroup>& gs = toneGroups();
    if (gs.empty()) { m.info("Skin Tone", "No tones in skin_items.txt."); return; }
    g_toneActive = toneWorn(me);
    if (!g_toneActive) g_toneActive = kNone;
    m.info("On Now", "The tone on this body. Own tone: the one it had before Skin changed it.", [] { return toneNow(); });
    // The group follows the tone on the body, until another group is picked.
    if (g_toneActive != g_toneSeen) {
        g_toneSeen = g_toneActive;
        const int gi = toneGroupOf(g_toneActive);
        if (gi >= 0) g_toneGroupIdx = gi;
    }
    g_toneGroupIdx = std::clamp(g_toneGroupIdx, 0, int(gs.size()) - 1);
    std::vector<std::string> groupNames;
    for (const ToneGroup& g : gs) groupNames.push_back(g.name);
    m.list("Group", &g_toneGroupIdx, groupNames, "Which tones the list below shows, lightest first.",
           [] {
               const uint32_t on = toneWorn(game::me());
               g_toneSeen = on ? on : kNone;  // the tone picked here is seen already
               ui::refresh();
           }).noSave();
    // The list starts at the tone on the body now.
    static std::vector<uint32_t> choices;
    const ToneGroup& g = gs[size_t(g_toneGroupIdx)];
    choices = g.items;
    std::vector<std::string> labels;
    for (size_t i = 0; i < choices.size(); ++i) labels.push_back(say("Style %zu", choices[0] == kNone ? i : i + 1));
    const auto at = std::find(choices.begin(), choices.end(), g_toneActive);
    g_toneIdx = at != choices.end() ? int(at - choices.begin()) : 0;
    m.list("Tone", &g_toneIdx, labels, "A tone goes on as soon as you stop on it.", [] {
        const uint32_t pick = choices[size_t(std::clamp(g_toneIdx, 0, int(choices.size()) - 1))];
        if (pick) schedule(kToneCat, pick);
    }).noSave();
    m.action("Restore Own Tone", "Puts back the tone this body had before Skin changed it.",
             [] { restoreSkin({kToneCat}, "own tone back"); });
}

// ---- menu builders: generic subcategory --------------------------------------------------------

struct RegState { std::vector<uint32_t> opts; int idx; uint32_t cat; };
static std::map<uint64_t, RegState> g_regStates;
static int sStr = 100;  // the Strength row of the open layer page: all parts
static int sPartStr[kMaxParts] = {};

void buildSubCatMenu(ui::Menu& m, int scIdx) {
    load();
    const SubCat& sc = g_subCats[scIdx];
    const Ped me = game::me();
    if (!eligible(me)) { m.info(sc.name, onlyOn(me)); return; }
    // The lists start at what the body has now (its pieces and its look).
    const std::vector<Layer> on = layersOn(me);
    lookTake(me, on, kindCats(scIdx));
    sStr = -1;
    const uint32_t* const cats = sc.cats;
    const int parts = int(kindCats(scIdx).size());
    if (parts <= 3) onNowParts(m, cats, sc.parts);
    else
        m.info("On Now", "How many of these scars are on the body. The game shows up to 4 of them at once.", [scIdx] {
            int n = 0;
            for (const uint32_t c : kindCats(scIdx)) n += layerIn(layersNow(), c) ? 1 : 0;
            return say(n == 1 ? "%d layer" : "%d layers", n);
        });
    for (int r = 0; r < kMaxParts; ++r)
        if (const Layer* l = cats[r] ? layerIn(on, cats[r]) : nullptr)
            if (sStr < 0) sStr = l->strength;
    if (sStr < 0) sStr = 100;
    for (int r = 0; r < kMaxParts; ++r) {
        const Layer* l = cats[r] ? layerIn(on, cats[r]) : nullptr;
        sPartStr[r] = l && l->strength >= 0 ? l->strength : sStr;
    }
    for (int r = 0; r < kMaxParts; ++r) {
        if (!cats[r]) continue;
        const uint32_t cat = cats[r];
        const Layer* cl = layerIn(on, cat);
        const uint32_t current = cl ? cl->item : 0;
        // All items from data file for this category.
        std::vector<uint32_t> items = itemsInCat(cat);
        // Ensure current is in the list.
        if (current && std::find(items.begin(), items.end(), current) == items.end())
            items.insert(items.begin(), current);
        // Build options: None + items.
        std::vector<uint32_t> opts = {0};
        opts.insert(opts.end(), items.begin(), items.end());
        std::vector<std::string> labels;
        for (size_t i = 0; i < opts.size(); ++i) {
            if (!opts[i]) labels.push_back("None");
            else labels.push_back(say("Style %zu", i));
        }
        const uint64_t key = (uint64_t(scIdx) << 32) | uint64_t(r);
        RegState& rs = g_regStates[key];
        rs.opts = opts;
        rs.cat = cat;
        rs.idx = 0;
        if (current) {
            const auto ci = std::find(opts.begin(), opts.end(), current);
            if (ci != opts.end()) rs.idx = int(ci - opts.begin());
        }
        m.list(sc.parts[r], &rs.idx, labels,
               "The layer on this part of the body. A style goes on as soon as you stop on it. None: no layer here.",
               [key, r] {
                   auto it = g_regStates.find(key);
                   if (it == g_regStates.end()) return;
                   const RegState& st = it->second;
                   const uint32_t pick = st.opts[size_t(std::clamp(st.idx, 0, int(st.opts.size()) - 1))];
                   schedule(st.cat, pick, pick ? sPartStr[r] : -1);
               }).noSave();
        if (parts > 1)
            m.integer(say("%s Strength", tr(sc.parts[r]).c_str()).c_str(), &sPartStr[r], 0, 100, 5, "%d%%",
                      "How visible the layer on this part is. The other parts keep theirs.",
                      [cat, r] {
                          const std::vector<Layer> has = layersOn(game::me());
                          scheduleStrength(has, cat, sPartStr[r]);
                      }).noSave();
    }
    // Strength: of the layers on the body now.
    m.integer(parts > 1 ? "Strength, All Parts" : "Strength", &sStr, 0, 100, 5, "%d%%",
              "How visible these layers are (0 = invisible, 100 = full). Applies as soon as you stop on a value.",
              [scIdx] {
                  const std::vector<Layer> on = layersOn(game::me());
                  for (int r = 0; r < kMaxParts; ++r) {
                      sPartStr[r] = sStr;
                      const uint32_t c = g_subCats[scIdx].cats[r];
                      if (c) scheduleStrength(on, c, sStr);
                  }
              }).noSave();
    m.action("Remove All", "Takes off all layers in this category from all regions.", [scIdx] { removeCats(kindCats(scIdx), true); });
    m.action("Restore Own", "Puts back these layers as this body had them before Skin changed them.",
             [scIdx] { restoreSkin(kindCats(scIdx), "own layers back"); });
}

// ---- menu builders: group pages ----------------------------------------------------------------

void buildGroup(ui::Menu& m, int groupIdx) {
    load();
    const char* group = kGroups[groupIdx];
    {
        const Ped me = game::me();
        if (eligible(me)) lookTake(me, layersOn(me), groupCats(groupIdx));
        m.info("On Now", "The kinds of layers from this page that are on the body.", [groupIdx] {
            std::string names;
            int more = 0, shown = 0;
            for (int i = 0; i < kSubCatCount; ++i) {
                const SubCat& s = g_subCats[i];
                if (std::strcmp(s.group, kGroups[groupIdx]) != 0) continue;
                bool any = false;
                for (const uint32_t c : kindCats(i)) any |= layerIn(layersNow(), c) != nullptr;
                if (!any) continue;
                if (shown == 2) { ++more; continue; }
                names += (shown++ ? ", " : "") + tr(s.name);
            }
            return names.empty() ? tr("None") : more ? names + util::fmt(" +%d", more) : names;
        });
    }
    for (int i = 0; i < kSubCatCount; ++i) {
        if (std::strcmp(g_subCats[i].group, group) != 0) continue;
        const SubCat& sc = g_subCats[i];
        // Count items.
        int count = 0;
        const std::set<uint32_t> cats = kindCats(i);
        for (const uint32_t c : cats) count += int(itemsInCat(c).size());
        // Current layer active?
        const Ped me = game::me();
        bool active = false;
        if (eligible(me))
            for (const Layer& l : layersNow()) active |= cats.count(l.cat) != 0;
        m.link(sc.name, sc.page, say("%d styles", count).c_str())
            .val([active, count] { return active ? tr("on") : std::string(count ? "" : "0"); });
    }
    m.action("Remove All", say("Takes off every %s layer.", tr(group).c_str()).c_str(), [groupIdx] { removeCats(groupCats(groupIdx), true); });
    m.action("Restore Own", say("Puts back the %s layers this body had before Skin changed them.", tr(group).c_str()).c_str(),
             [groupIdx] { restoreSkin(groupCats(groupIdx), "own layers back"); });
}

// ---- menu builders: wetness and sweat ----------------------------------------------------------

void buildWetness(ui::Menu& m) {
    load();
    m.info("Character", "", [] {
        const Ped me = game::me();
        if (!game::exists(me)) return std::string("-");
        return tr(eligible(me) ? "ready" : "not supported");
    });
    m.info("On Now", "The water and sweat the game has on this body right now, from here or from the game itself (sea, rain, running).",
           [] { return wetNowText(); });
    // --- Wetness ---
    static float sWetH = 0;
    static int sWetA = 0;
    sWetH = g_wetHeight;
    sWetA = int(g_wetAmount * 100.0f + 0.5f);
    static auto wetNow = [] {
        g_wetHeight = sWetH;
        g_wetAmount = float(sWetA) * 0.01f;
        if (g_wetHeight > 0.01f && g_wetAmount > 0.01f) wetApply(true);
        else wetClear();
        g_wetLogAt = util::now() + 1.0;
        saveIni();
    };
    m.real("Water Height", &sWetH, 0.0f, kWetFull, 0.1f, "%.1f m",
              "How high the water line reaches from the feet (0 = dry, 1 m = about the waist, 2 m = the whole body). Needs some Water Amount.",
              wetNow).noSave();
    m.integer("Water Amount", &sWetA, 0, 100, 5, "%d%%", "How wet the surface looks (0 = dry, 100 = dripping). With the height at 0 it wets the whole body.",
              [] {
                  if (sWetA > 0 && sWetH < 0.01f) sWetH = kWetFull;
                  wetNow();
              })
        .noSave();
    m.toggle("Lock Wetness", &g_wetLock,
             "Keeps the wetness on every frame, so the character stays wet (the game dries them otherwise).",
             [] { saveIni(); }).noSave();
    m.action("Clear Wetness", "Dries the character and unlocks the wetness.", [] {
        g_wetHeight = 0, g_wetAmount = 0, sWetH = 0, sWetA = 0, g_wetLock = false;
        wetClear();
        g_wetLogAt = util::now() + 1.0;
        saveIni();
        ui::refresh();
    });
    // --- Sweat ---
    static int sSweat = 0;
    sSweat = int(g_sweat + 0.5f);
    m.integer("Sweat", &sSweat, 0, 100, 5, "%d%%",
              "A glossy sheen on the skin (0 = none, 100 = drenched). Different from wetness: no water line, just shine.",
              [] {
                  g_sweat = float(sSweat);
                  g_sweatClearUntil = g_sweat > 0.1f ? 0 : util::now() + 3.0;
                  sweatApply();
                  g_wetLogAt = util::now() + 1.0;
                  saveIni();
              }).noSave();
    m.toggle("Lock Sweat", &g_sweatLock, "Keeps the sweat at this level. Off: the game's own sweat works again.", [] {
        if (!g_sweatLock) g_sweat = 0, sSweat = 0, sweatRelease();
        g_wetLogAt = util::now() + 1.0;
        saveIni();
    }).noSave();
    m.action("Clear Sweat", "Takes the sweat off and unlocks it.", [] {
        sweatClear();
        sSweat = 0;
        g_wetLogAt = util::now() + 1.0;
        saveIni();
        ui::refresh();
    });
}

// ---- menu builders: active layers --------------------------------------------------------------

// The layers the menu has a page for: what Active Layers lists and a preset's count means. A body's own tan can be a
// pattern skin_items.txt doesn't have.
bool menuLayer(uint32_t cat, uint32_t item) {
    if (tanCat(cat)) return true;
    if (!g_knownCats.count(cat)) return false;
    const std::vector<uint32_t> s = itemsInCat(cat);
    return std::find(s.begin(), s.end(), item) != s.end();
}

// The body's own layer, not one Skin added: the same piece it had before Skin changed the skin. A restore or a preset
// asks for own layers too, so what's wanted alone doesn't tell.
std::vector<Piece> ownPieces(const Ped& me) {
    if (me == g_ownPed && game::modelOf(me) == g_ownModel) return g_own;
    const int lead = tanLead();
    return lead < 2 ? piecesFrom(g_ownSaved[lead], true) : std::vector<Piece>();
}

bool ownHasTone(const Ped& me) {
    for (const Piece& p : ownPieces(me))
        if (p.cat == kToneCat && p.item) return true;
    return false;
}

bool ownLayer(const Ped& me, uint32_t cat, uint32_t item) {
    for (const Piece& p : ownPieces(me))
        if (p.cat == cat && p.item == item) return true;
    const Want* k = wantIn(tanLead(), cat);
    return !k || k->own || (k->item != item && k->item != kNone);
}

std::string layerStyle(const Layer& l) {
    std::string style = tr("Style");
    if (tanCat(l.cat)) style = tanLabel(l.item);
    else if (l.cat == kToneCat) return toneLabel(l.item);
    else {
        const std::vector<uint32_t> s = itemsInCat(l.cat);
        const auto it = std::find(s.begin(), s.end(), l.item);
        if (it != s.end()) style = say("Style %d", int(it - s.begin()) + 1);
    }
    return l.strength >= 0 ? style + util::fmt(", %d%%", l.strength) : style;
}

// Layers switched off in Active Layers, on again as they were.
void layersBack(const std::vector<Layer>& ls) {
    skinJob(false, [ls](const Ped& me) {
        const std::vector<Piece> own = ownPieces(me);
        std::vector<Piece> put;
        for (const Layer& l : ls) {
            Piece p;
            p.cat = l.cat, p.item = l.item, p.strength = l.strength, p.look = l.look;
            put.push_back(p);
        }
        const std::set<uint32_t> on = putAll(me, put);
        for (const Piece& p : put) {
            if (!on.count(p.item)) continue;
            g_offRows.erase(p.cat);
            const bool asBefore = !p.look && std::any_of(own.begin(), own.end(), [&p](const Piece& o) {
                return o.cat == p.cat && o.item == p.item && o.strength == p.strength;
            });
            if (asBefore) jobWant().erase(p.cat);  // nothing is changed here any more
            else setWant(p.cat, p.item, p.strength, p.look);
        }
        util::log("skin: active layers: %zu of %zu back on", on.size(), put.size());
        if (on.size() < put.size())
            util::notify(g_noRoom ? "Skin: %d of %d layers back on, no room for more" : "Skin: %d of %d layers back on", int(on.size()), int(put.size()));
        ui::refresh();
    });
}

// On and Off as in Wardrobe > Body Layers: a layer switched off stays in the list, to be switched on again.
void buildActive(ui::Menu& m) {
    load();
    const Ped me = game::me();
    if (!game::exists(me) || !eligible(me)) {
        m.info("Active Layers", onlyOn(me));
        return;
    }
    m.info("On Now", "How many skin layers are on the body.", [] { return layerCountNow(); });
    // Only skin layers, by category: the ones the body wears as pieces, then the ones its look puts on.
    struct Row { Layer l; bool on; };
    std::vector<Row> rows;
    std::set<uint32_t> cats;
    for (const Layer& l : layersOn(me)) {
        cats.insert(l.cat);
        if (menuLayer(l.cat, l.item)) rows.push_back({l, true});
    }
    std::vector<Layer> off;
    for (const auto& o : g_offRows)
        if (cats.insert(o.first).second) off.push_back(o.second);
    for (const Piece& p : ownPieces(me)) {  // the body's own, taken off here, on its page or before a restart
        const Want* k = wantIn(tanLead(), p.cat);
        if (p.cat == kToneCat || !k || k->item != kNone || !menuLayer(p.cat, p.item) || !cats.insert(p.cat).second) continue;
        Layer l;
        l.cat = p.cat, l.item = p.item, l.strength = p.strength, l.look = p.look;
        off.push_back(l);
    }
    for (const Layer& l : off) rows.push_back({l, false});
    if (!toneWorn(me)) m.link("Skin Tone", g_tonePage, "The base colour of this body's skin.").val([] { return toneNow(); });
    std::stable_sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) {
        const Layer &a = x.l, &b = y.l;
        const int ra = a.cat == kToneCat ? 0 : tanCat(a.cat) ? 1 : 2, rb = b.cat == kToneCat ? 0 : tanCat(b.cat) ? 1 : 2;
        return ra != rb ? ra < rb : catName(a.cat) < catName(b.cat);
    });
    for (const Row& r : rows)
        for (int p = 0; p < 3; ++p)
            if (r.l.cat == kTanCats[p]) tanSeen(p, r.l.item);
    for (const Row& r : rows) {
        const Layer l = r.l;
        const std::string style = layerStyle(l);
        if (l.cat == kToneCat) {
            m.link(catName(l.cat).c_str(), g_tonePage, "The base colour of this body's skin.").val([style] { return style; });
            continue;
        }
        const bool own = l.look || ownLayer(me, l.cat, l.item);
        const std::string desc = style + ". " + tr(own ? "This body's own layer." : "Put on by Skin.") + " " +
                                 tr(r.on ? "Select to take it off; select again to put it back." : "Taken off and kept off. Select to put it back.");
        const std::string val = own ? say("Own, %s", tr(r.on ? "On" : "Off").c_str()) : tr(r.on ? "On" : "Off");
        m.action(catName(l.cat).c_str(), desc, [l, on = r.on] {
            if (!on) return layersBack({l});
            g_offRows[l.cat] = l;
            schedule(l.cat, 0);
            g_pending[l.cat].at = 0;
        }).val([val] { return val; });
    }
    if (!off.empty()) m.action("Put All Back", "Every layer that is Off here goes on again.", [off] { layersBack(off); });
    if (rows.empty()) m.info("No skin layers", "This body has no skin layers right now.");
}

// ---- presets -----------------------------------------------------------------------------------

std::wstring presetPath(int slot) { return path((L"skin_preset_" + std::to_wstring(slot) + L".txt").c_str()); }

bool presetExists(int slot) { return util::fileExists(presetPath(slot)); }

struct PresetEntry { uint32_t cat; uint32_t item; int strength; };

std::string presetInfo(int slot) {
    if (!presetExists(slot)) return tr("empty");
    int n = 0;
    for (const std::string& l : util::readLines(presetPath(slot)))
        if (!l.empty() && l[0] != '#') {
            const std::vector<std::string> f = util::split(l, '|');
            if (f.size() >= 3 && menuLayer(uint32_t(strtoul(f[0].c_str(), nullptr, 16)), uint32_t(strtoul(f[1].c_str(), nullptr, 16)))) ++n;
        }
    return say("%d layers", n);
}

void presetSave(int slot) {
    const Ped me = game::me();
    if (!game::exists(me) || !eligible(me)) { util::notify("Skin: not available on this ped"); return; }
    std::string out = "# Kerosene Skin Preset\n";
    for (const Layer& l : layersOn(me))  // the body's own details without a page too: a preset is the whole skin
        out += util::fmt("%08X|%08X|%d\n", l.cat, l.item, l.strength >= 0 ? l.strength : 100);
    if (!util::writeFile(presetPath(slot), out)) { util::notify("Skin: can't write preset file"); return; }
    util::notify("Skin: saved to Preset %d, %s", slot, presetInfo(slot).c_str());
    ui::refresh();
}

void presetLoad(int slot) {
    if (!presetExists(slot)) { util::notify("Skin: preset %d is empty", slot); return; }
    if (g_busy || jobs::busy()) { util::toast("Skin: busy"); return; }
    const Ped me = game::me();
    if (!eligible(me)) { util::notify("Skin: not available on this ped"); return; }
    std::vector<PresetEntry> entries;
    bool header = false;
    for (const std::string& l : util::readLines(presetPath(slot))) {
        header |= l.rfind("# Kerosene Skin Preset", 0) == 0;
        if (l.empty() || l[0] == '#') continue;
        const std::vector<std::string> f = util::split(l, '|');
        if (f.size() < 3) continue;
        PresetEntry e;
        e.cat = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
        e.item = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
        e.strength = std::clamp(std::atoi(f[2].c_str()), 0, 100);
        if (e.cat && e.item) entries.push_back(e);
    }
    if (entries.empty() && !header) { util::notify("Skin: preset is empty"); return; }  // with the header: a bare skin
    g_pending.clear();
    skinJob(false, [entries, slot](const Ped& me) {
        const double t0 = util::now();
        g_offRows.clear();
        if (recordCount(me) >= kRecords) {
            util::log("skin: preset: the list of records is full, left as it is");
            util::notify("Skin: the game takes no more pieces: restart it, then load the preset");
            return;
        }
        const int records = recordCount(me);
        // The preset is the whole skin: layers in categories it doesn't have come off.
        std::set<uint32_t> cats, had;
        for (const PresetEntry& e : entries) cats.insert(e.cat);
        auto out = [&cats](uint32_t c) { return cats.count(c) == 0; };
        std::vector<metaped::Worn> w;
        metaped::worn(me, &w);
        for (const metaped::Worn& x : w)
            if (x.item && x.cat != kToneCat && skinCat(x.cat) && out(x.cat)) had.insert(x.cat);
        for (const Layer& l : lookShows(me, out)) had.insert(l.cat);
        takeOff(me, out);
        for (uint32_t c : had) setWant(c, kNone, -1);
        bool toneWanted = false;
        for (auto& k : jobWant()) {  // asked for but not on now: it would come back over the preset
            if (cats.count(k.first) || k.second.item == kNone) continue;
            if (k.first == kToneCat) toneWanted = true;
            else k.second = Want(), k.second.item = kNone;
        }
        int ok = 0;
        const uint32_t toneWas = toneWorn(me);
        std::vector<Piece> put;
        for (const PresetEntry& e : entries) {
            if (e.cat == kToneCat) {  // first: it's the lowest layer
                if (putOn(me, e.cat, e.item, -1)) ++ok, setWant(e.cat, e.item, -1);
                continue;
            }
            Piece p;
            p.cat = e.cat, p.item = e.item, p.strength = e.strength;
            put.push_back(p);
        }
        if ((toneWas || toneWanted) && !cats.count(kToneCat)) toneBare(me);
        const std::set<uint32_t> on = putAll(me, put, toneWorn(me) != toneWas);
        for (const Piece& p : put)
            if (on.count(p.item)) ++ok, setWant(p.cat, p.item, p.strength);
        if (toneWorn(me) != toneWas) layersAgain(me, on);
        redoDone(me);
        g_toneActive = toneWorn(me);
        util::log("skin: preset: %d of %zu layers on, %zu kinds off (records %d -> %d, %.2f s)", ok, entries.size(), had.size(), records, recordCount(me),
                  util::now() - t0);
        if (ok == int(entries.size())) util::notify("Skin: Preset %d on, %s", slot, presetInfo(slot).c_str());
        else util::notify("Skin: Preset %d on, %d of %d layers", slot, ok, int(entries.size()));
        ui::refresh();
    });
}

void presetDelete(int slot) {
    if (!presetExists(slot)) return;
    DeleteFileW(presetPath(slot).c_str());
    util::notify("Skin: preset %d deleted", slot);
    ui::refresh();
}

// Laid out as Wardrobe > Outfits: the saved ones to wear, then a page to save on and a page to delete from.
void presetSlotsRow(ui::Menu& m) {
    if (g_presetSlots >= kPresetMost) return;
    m.action("Add More Slots", say("%d more preset slots here (%d now, up to %d).", kPresetMore, g_presetSlots, kPresetMost), [] {
        g_presetSlots = std::min(kPresetMost, g_presetSlots + kPresetMore);
        saveIni();
        ui::refresh();
    });
}

void buildPresets(ui::Menu& m) {
    load();
    m.info("On Now", "The skin the character has now.", [] { return toneNow() + "; " + layerCountNow(); });
    int saved = 0;
    for (int s = 1; s <= g_presetSlots; ++s) {
        if (!presetExists(s)) continue;
        ++saved;
        m.action(say("Wear Preset %d", s), "Change into this saved skin: its tone and layers go on, other skin layers come off.",
                 [s] { presetLoad(s); }).val([info = presetInfo(s)] { return info; });
    }
    if (!saved)
        m.info("No Saved Presets", "Save the skin the character has with Save Current As... below: the tone and every layer with its strength.",
               [] { return util::fmt("0 / %d", g_presetSlots); });
    m.link("Save Current As...", g_presetSave, "Save the skin the character has now, the tone and every layer, in one of the slots.");
    m.link("Delete a Preset...", g_presetDelete, "Empty one of the preset slots.");
    presetSlotsRow(m);
}

void buildPresetSave(ui::Menu& m) {
    load();
    m.info("On Now", "The skin the character has now.", [] { return toneNow() + "; " + layerCountNow(); });
    for (int s = 1; s <= g_presetSlots; ++s)
        m.action(say("Save Current As Preset %d", s), "Remember the character's skin tone and every skin layer with its strength.",
                 [s] { presetSave(s); }).val([info = presetInfo(s)] { return info; });
    presetSlotsRow(m);
}

void buildPresetDelete(ui::Menu& m) {
    load();
    m.info("On Now", "The skin the character has now.", [] { return toneNow() + "; " + layerCountNow(); });
    int listed = 0;
    for (int s = 1; s <= g_presetSlots; ++s) {
        if (!presetExists(s)) continue;
        ++listed;
        m.action(say("Delete Preset %d", s), "Empty this slot.", [s] { presetDelete(s); }).val([info = presetInfo(s)] { return info; });
    }
    if (!listed) m.info("Presets", "No saved presets.", [] { return std::string("0"); });
}

// ---- menu builders: main page ------------------------------------------------------------------

void buildMain(ui::Menu& m) {
    load();
    m.info("Character", "Skin works on Jason, Lucia and human peds from Model Changer.", [] {
        const Ped me = game::me();
        if (!game::exists(me)) return std::string("-");
        if (!eligible(me)) return tr("not supported");
        if (storyLead(me)) return std::string(game::lead() == 1 ? "Jason" : "Lucia");
        const std::string name = models::prettyName(peds::nameOf(game::modelOf(me)));
        return name.empty() ? std::string("ped") : name;
    });
    m.info("On Now", "How many skin layers are on the body.", [] { return layerCountNow(); });
    m.link("Skin Tone", g_tonePage, "The base colour of this body's skin: 128 tones.")
        .val([] { return toneNow(); });
    m.link("Tan", g_tanPage, "Tan: upper body, lower body and face, each with its own pattern.")
        .val([] {
            for (uint32_t c : kTanCats)
                if (const Want* k = wantIn(tanLead(), c))
                    if (!k->own) return tr("changed");
            return std::string("");
        });
    // Group links.
    for (int g = 0; g < kGroupCount; ++g) {
        int total = 0;
        for (int i = 0; i < kSubCatCount; ++i)
            if (std::strcmp(g_subCats[i].group, kGroups[g]) == 0) ++total;
        m.link(kGroups[g], g_groupPages[g], say("%d categories", total).c_str());
    }
    m.link("Wetness & Sweat", g_wetPage, "Water height, wetness amount, sweat: shader effects on the character's skin.")
        .val([] { return g_wetLock || g_sweatLock ? tr("locked") : std::string(""); });
    m.link("Active Layers", g_activePage, "What skin layers are on the character right now, with a way to take each one off.");
    m.link("Presets", g_presetPage, "Save and load skin setups.");
    m.action("Restore Original", "Puts back every skin layer as this body had it before Skin changed it, and clears wetness and sweat.",
             [] { restoreOwn(); });
}

}  // namespace

// ---- module interface --------------------------------------------------------------------------

// Unload Kerosene: the game's reader back to itself, its own strengths and sweat back. What's worn stays until the game
// dresses the character again; skin.ini keeps the changes for the next start.
void off() {
    g_off = true;
    hookOff();
    g_pending.clear();
    strengthsBack();
    saveIni();
    sweatRelease();
}

// Turn Everything Off: the locks on wetness and sweat go. The skin itself stays, as Body Shape does.
void effectsOff() {
    load();
    if (g_wetLock) wetClear();
    g_wetHeight = 0, g_wetAmount = 0, g_wetLock = false;
    g_sweat = 0, g_sweatLock = false;
    sweatRelease();
    saveIni();
}

// Reset Kerosene, from its job: no job of Skin's is at work, so none can bring a change back. Nothing is held any more
// (Jason's and Lucia's restore points put the skin itself back).
void resetAll() {
    load();
    strengthsBack();
    g_pending.clear(), g_offRows.clear();
    for (auto& w : g_want) w.clear();
    g_redo.clear();
    g_wetHeight = 0, g_wetAmount = 0, g_wetLock = false;
    if (g_sweatLock || g_sweat > 0) sweatClear();
    saveIni();
}

int buildMenu() {
    // Create all pages.
    g_mainPage = ui::create("Skin");
    g_tanPage = ui::create("Tan");
    g_tonePage = ui::create("Skin Tone");
    g_wetPage = ui::create("Wetness & Sweat");
    g_activePage = ui::create("Active Layers");
    g_presetPage = ui::create("Presets");
    g_presetSave = ui::create("Save Current As", "skin_preset_save");
    g_presetDelete = ui::create("Delete a Preset", "skin_preset_delete");
    for (int g = 0; g < kGroupCount; ++g)
        g_groupPages[g] = ui::create(kGroups[g]);
    for (int i = 0; i < kSubCatCount; ++i)
        g_subCats[i].page = ui::create(g_subCats[i].name);
    // Set rebuild callbacks.
    ui::get(g_mainPage).rebuild = [](ui::Menu& m) { buildMain(m); };
    ui::get(g_mainPage).remember = false;
    ui::get(g_tanPage).rebuild = [](ui::Menu& m) { buildTan(m); };
    ui::get(g_tanPage).remember = false;
    ui::get(g_tonePage).rebuild = [](ui::Menu& m) { buildTone(m); };
    ui::get(g_tonePage).remember = false;
    ui::get(g_wetPage).rebuild = [](ui::Menu& m) { buildWetness(m); };
    ui::get(g_wetPage).remember = false;
    ui::get(g_activePage).rebuild = [](ui::Menu& m) { buildActive(m); };
    ui::get(g_activePage).remember = false;
    ui::get(g_presetPage).rebuild = [](ui::Menu& m) { buildPresets(m); };
    ui::get(g_presetPage).remember = false;
    ui::get(g_presetSave).rebuild = [](ui::Menu& m) { buildPresetSave(m); };
    ui::get(g_presetSave).remember = false;
    ui::get(g_presetDelete).rebuild = [](ui::Menu& m) { buildPresetDelete(m); };
    ui::get(g_presetDelete).remember = false;
    for (int g = 0; g < kGroupCount; ++g) {
        const int gi = g;
        ui::get(g_groupPages[g]).rebuild = [gi](ui::Menu& m) { buildGroup(m, gi); };
        ui::get(g_groupPages[g]).remember = false;
    }
    for (int i = 0; i < kSubCatCount; ++i) {
        const int si = i;
        ui::get(g_subCats[i].page).rebuild = [si](ui::Menu& m) { buildSubCatMenu(m, si); };
        ui::get(g_subCats[i].page).remember = false;
    }
    return g_mainPage;
}

void tick(double now) {
    if (!g_loaded) {  // what was changed on Jason or Lucia comes back without the menu being opened
        static double since = 0;
        if (!game::exists(game::me())) since = 0;
        else if (since == 0) since = now;
        else if (now - since > 10.0) load();
    }
    pendingTick(now);
    lookTick(now);
    twinTick(now);  // before keepTick: the copy is what you see
    keepTick(now);
    wetTick();
    // Re-pin kits periodically.
    static double pinNext = 0;
    if (now > pinNext && !g_skinPins.empty()) {
        pinNext = now + 5.0;  // pinKit: a kit stays registered only while asked again every few seconds
        repinKits();
    }
}

void shutdown(bool processExit) {
    if (!processExit) hookOff();
    g_skinPins.clear();
}


#if !defined(_MSC_VER)
void simReload() {  // tests only: the plugin loaded again, the game still as Skin left it
    g_strOrig.clear(), g_pending.clear(), g_offRows.clear(), g_own.clear();
    for (auto& w : g_want) w.clear();
    for (auto& o : g_ownSaved) o.clear();
    g_ownNpc.clear(), g_ownNpcOf.clear();
    g_ownPed = Ped(), g_ownModel = 0;
    g_wantPed = Ped(), g_wantModel = 0, g_wantLook = 0, g_fails.clear(), g_missing = 0;
    g_applying = {}, g_take = LookTake(), g_twin = Twin(), g_room = RoomMark(), g_packed.clear();
    g_off = g_full = g_noRoom = g_packBad = g_twinPackBad = g_sweatHeld = false;
    g_sweatPed = Ped(), g_sweatClearUntil = g_wetLogAt = 0, g_redo.clear();
    g_loaded = false;
    load();
}
#endif

}  // namespace skin
