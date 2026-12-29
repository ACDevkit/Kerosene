// Kerosene - Mod Shop and Wheels & Tires (0.11.1): every slot the vehicle you're in has, every part the game lists for
// it, the parts its other kits carry, and every part in the game for a slot.
//
// The base is Gamen0ut's pull request #133 (issue #128 by fraustiz; see release/THIRD-PARTY.txt): the game lists a
// car's slots (vmods::slotList) and the parts each slot accepts (vmods::slotParts). #133 used ten slots with numbered
// parts and fitted "the last listed" as the best everywhere, body parts included. Here:
//   - every slot the car has, grouped as a mod shop groups them (Performance, Body, Wheels & Tires, Paint & Wraps,
//     Lights, Windows & Interior, Police & Emergency, Plates, Advanced), named from the game files: a slot's hash is
//     joaat of its name in _common/modtypes, a part's name is the catalog's English name (data\vehicle_parts.txt,
//     tools/re/gen_vehicle_data.py);
//   - Full Upgrade changes performance only (engine, brakes, gearbox, suspension, intake, engine parts), and picks the
//     highest "Stage" / "Level" by name, the last listed only when the names don't say; the looks stay;
//   - Back to Stock puts back every slot Kerosene changed on that car (the last six cars are remembered);
//   - Parts for This Vehicle: the parts its other kits' presets carry (police bars, service liveries...: about 333 a model,
//     data\vehicle_model_parts.txt), and Every Part in the Game for that slot (the game's mod item catalog). Those aren't
//     in the car's kit, so the fit native refuses them: they go on with the game's own add routine (no kit check,
//     vmods::addPart). A part made for another model may not show on this one.
// Fitting is the mod shop's way: what's in the slot off, the new part on (fit native 0xF8D9720AB9633C40), checked in its
// slot 0.4 s later; a part the native didn't take is tried once more with the game's add. Everything on the UI fiber,
// except fits made by a job (Saved Vehicles), which only queue their checks.
//
// 0.14.2 (#363 Vektor010, #146 Eisbrecher17; the ideas and the slots from Eisbrecher17's reworked vehshop.cpp on #146):
//   - parts go on and off through ViceHook's part calls (addVehiclePart / removeVehiclePart, ViceHook 0.9.0 and newer):
//     the add replaces the part in its slot, takes the parts the fit native refuses and shows them. The game's add
//     (vmods::addPart), the retry for a refused part, put it on beside what was there and out of the slot read's
//     sight, so a refused part fitted again and again piled up: two tire sets front and rear, a lift kit on a lift kit
//     (#363's logs: Random Look pressed six times in two seconds, its fits and checks overlapping). Without those
//     calls, the way before 0.14.2, except that Random Look no longer retries with the game's add;
//   - Back to Stock puts back the car's whole part list as it was before Kerosene's first change (getVehicleParts):
//     everything added since comes off, the factory parts go back on. A slot-by-slot put-back missed the parts no slot
//     read shows (a forced tire read 00000000, so "Stock: 15 of 15" left the wheels off);
//   - the game's "wheels" slot (975AC445) is where a wheel's position part sits ("Wheel 38"), not the rims: picking from
//     it at random took the wheels off. Rims are the game's "rims" slot (5FBD8E4D), 475 named styles, now its own page
//     (every car, the ones that fit the model: vehicleModFits);
//   - Random Look leaves the wheels slot alone, takes its rims from the rim styles and only parts that fit the model,
//     and Random Look and Full Upgrade wait while the last one's parts are still being checked;
//   - part names without the game's text markup ("00~case_lower~s~case_end~ Classic Six Rims" -> "00s Classic Six Rims").
#include "kerosene.h"
#include "vehshop_stock.h"
#include "vehcolors.h"
#include "carstats.h"
#include "units.h"
#include "vhx.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>

namespace vshop {
namespace {
constexpr uint64_t kGetSlot = 0x5F92584040AFFA8Bull;
constexpr uint64_t kFit = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemove = 0xBAF45734DD937C4Eull;
constexpr uint64_t kItemSlot = 0xAC7E989CA0303B7Aull;  // (item) -> the slot it goes in

// ---- data\vehicle_parts.txt -------------------------------------------------------------------------------------
struct SlotInfo { uint32_t hash = 0; std::string group, name, about; };  // about: what it does ("" when not known)
std::vector<SlotInfo> g_slots;                       // in the Mod Shop's order
std::unordered_map<uint32_t, size_t> g_slotIndex;    // hash -> g_slots
std::unordered_map<uint32_t, std::string> g_parts;   // item hash -> English name
struct Standout { uint32_t item = 0, preset = 0; std::string model, name; bool anywhere = false; };  // anywhere: it shows on other models
std::vector<Standout> g_standouts;                   // the liveries of the Standout Vehicles, by name
std::map<std::string, std::vector<Kit>> g_kits;      // model -> its kits, its own first
bool g_loaded = false;
bool g_missing = false;  // data\vehicle_parts.txt isn't there (Kerosene.asi copied without its data folder)

const char* const kGroups[] = {"Performance", "Body", "Wheels & Tires", "Paint & Wraps", "Lights", "Windows & Interior",
                               "Police & Emergency", "Plates", "Advanced"};
constexpr int kGroupCount = int(sizeof(kGroups) / sizeof(kGroups[0]));
const char* const kGroupAbout[] = {
    "Engine, brakes, gearbox, suspension, nitrous and the rest that makes it faster. The vehicle's stats too.",
    "Bumpers, hood, spoiler, skirts, exhaust, roof, truck bed and what the vehicle carries.",
    "",  // Wheels & Tires has a page and a line of its own
    "Liveries, stickers and the color of single parts: doors, hood, roof, engine. The whole car is in Colors.",
    "Headlights, tail lights, neon and lights in the rims, on the roof and in the bed.",
    "Window tint, seats, steering wheel, roll cage and the colors of everything inside.",
    "Sirens, light bars, the alarm, the tracker and police equipment.",
    "What the plate says, its design, its frame and where it is.",
    "The rest: how worn and dirty the vehicle is, clear coats, and small color areas with no name in the game."};
constexpr int kWheels = 2, kAdvanced = 8;
constexpr uint32_t kLiverySlot = 0x805D8F10u;  // joaat("livery")
constexpr uint32_t kWheelsSlot = 0x975AC445u;  // joaat("wheels"): a wheel's position part ("Wheel 38"), not its rims
constexpr uint32_t kRimsSlot = 0x5FBD8E4Du;    // joaat("rims"): the rim styles
constexpr uint32_t kRimStyles[] = {
#include "rim_styles.inc"
};

// The colours you can change on the Colors page, each with the slot its finish goes in and the one of its sheen (the
// colour metallic, pearl and flip finishes shine in, a part of its own).
struct ColorPart { uint32_t slot, finish, sheen; const char* name; const char* finishName; };
// What each colour covers, as seen in the game on about 40 vehicles.
constexpr const char* kColorCovers[] = {
    "Primary is most of the vehicle.",
    "Secondary shows only on a few vehicles, like the lower half of the Journey. Most cars take it but look the same.",
    "Third shows only on a few vehicles, like the cargo box of a truck. Most cars take it but look the same."};
constexpr ColorPart kColorParts[] = {{0xFDB508CBu, 0xC22B0BD3u, 0xACE68306u, "Primary", "Primary Finish"},
                                     {0x96853611u, 0x1FD596CBu, 0x7F520968u, "Secondary", "Secondary Finish"},
                                     {0x5A3D8325u, 0xDD9E4400u, 0x05271C29u, "Third", "Third Finish"}};
// Every slot of plain colours: paint1..5, their premixes, the factory paint and its type.
constexpr uint32_t kColorSlots[] = {0xFDB508CBu, 0x96853611u, 0x5A3D8325u, 0xE2A9482Fu, 0xCA4430C4u, 0x6111A819u,
                                    0x0EE0D415u, 0xAF7C31ECu, 0x6B7CD98Du, 0xFCC27E2Bu, 0x45080836u, 0x1B060A0Cu};

// The Colors page has the colours: their slots out of the way, and the finishes' slots named (joaat of paint1_type...).
void placeColorSlots() {
    for (uint32_t h : kColorSlots)
        if (const auto it = g_slotIndex.find(h); it != g_slotIndex.end()) g_slots[it->second].group = "Advanced";
    for (const ColorPart& p : kColorParts)
        if (!g_slotIndex.count(p.finish)) {
            g_slotIndex[p.finish] = g_slots.size();
            g_slots.push_back({p.finish, "Advanced", p.finishName, ""});
        }
}

// The finishes' names: over the "Paint Type 6" the data file has for some of them.
struct FinishName { uint32_t item[3]; const char* name; };
const FinishName kFinishNames[] = {
#include "finish_names.inc"
};
// The sheen of each colour (Primary, Secondary, Third).
struct ColorSheen { uint32_t color[3], sheen[3], rgb; };
const ColorSheen kColorSheens[] = {
#include "color_sheens.inc"
};
// Finishes that are a whole surface (the primary part of each): Gold Leaf and the carbons. The game takes the colour and its
// sheen off when one goes on, and takes no colour while it's on (seen in the game, 2026-12-25).
constexpr uint32_t kCoverFinishes[] = {0x9615891Cu, 0x2DEF39FAu, 0x7A3F9757u, 0x2C9B95F4u, 0x2E356CC9u, 0xA5EEEDC1u, 0x06A10A40u};
constexpr uint32_t kGloss[3] = {0xFB76CEB1u, 0x6FDFBF3Fu, 0xF33FD98Eu};
bool coverFinish(uint32_t item) {
    for (const FinishName& f : kFinishNames)
        for (const uint32_t i : f.item)
            if (i == item) return std::find(std::begin(kCoverFinishes), std::end(kCoverFinishes), f.item[0]) != std::end(kCoverFinishes);
    return false;
}
int paintIndex(uint32_t slot) {  // -1: not a slot of the Colors pages
    for (int i = 0; i < int(std::size(kColorParts)); ++i)
        if (kColorParts[i].slot == slot || kColorParts[i].finish == slot || kColorParts[i].sheen == slot) return i;
    return -1;
}
std::unordered_map<uint32_t, int> g_finishOrder;  // item hash -> its place on the page
void nameFinishes() {
    int place = 0;
    for (const FinishName& f : kFinishNames) {
        for (const uint32_t item : f.item) g_parts[item] = f.name, g_finishOrder[item] = place;
        ++place;
    }
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    const std::wstring path = util::dataDir() + L"vehicle_parts.txt";
    const std::vector<std::string> lines = util::readLines(path);
    for (const std::string& l : lines) {
        if (l.size() < 3 || l[1] != '|') continue;
        const std::vector<std::string> p = util::split(l, '|');
        if (l[0] == 'P' && p.size() >= 3) {
            g_parts[uint32_t(strtoul(p[1].c_str(), nullptr, 16))] = vshop_stock::plainName(p[2]);
        } else if (l[0] == 'S' && p.size() >= 4) {
            SlotInfo s;
            s.hash = uint32_t(strtoul(p[1].c_str(), nullptr, 16));
            s.group = p[2];
            s.name = p[3];
            if (p.size() >= 5) s.about = p[4];
            if (!g_slotIndex.count(s.hash)) {
                g_slotIndex[s.hash] = g_slots.size();
                g_slots.push_back(s);
            }
        } else if (l[0] == 'K' && p.size() >= 4) {
            Kit k;
            k.kit = uint32_t(strtoul(p[2].c_str(), nullptr, 16));
            k.name = p[3];
            if (p.size() >= 5)
                for (const std::string& h : util::split(p[4], ','))
                    if (const uint32_t v = uint32_t(strtoul(util::trim(h).c_str(), nullptr, 16))) k.presets.push_back(v);
            g_kits[p[1]].push_back(k);
        } else if (l[0] == 'L' && p.size() >= 6) {
            g_standouts.push_back({uint32_t(strtoul(p[1].c_str(), nullptr, 16)), uint32_t(strtoul(p[3].c_str(), nullptr, 16)), p[2], p[4], p[5] == "1"});
        }
    }
    for (const Standout& s : g_standouts) g_parts.emplace(s.item, s.name);  // a livery the game's files don't name: its vehicle's name
    nameFinishes();
    // 0.14.2 (#146): vehicle_parts.txt calls the wheels slot "Rims" and has no rims slot; the two named apart, the rims
    // just before the wheels in Wheels & Tires.
    const bool noFile = g_slots.empty();
    if (const auto it = g_slotIndex.find(kWheelsSlot); it != g_slotIndex.end()) g_slots[it->second].name = "Wheels";
    if (!noFile && !g_slotIndex.count(kRimsSlot)) {
        size_t at = g_slots.size();
        if (const auto it = g_slotIndex.find(kWheelsSlot); it != g_slotIndex.end()) at = it->second;
        g_slots.insert(g_slots.begin() + long(at), SlotInfo{kRimsSlot, "Wheels & Tires", "Rims", ""});
        g_slotIndex.clear();
        for (size_t i = 0; i < g_slots.size(); ++i) g_slotIndex[g_slots[i].hash] = i;
    }
    if (!noFile) placeColorSlots();
    util::log("mod shop: %s: %zu slots, %zu part names, %zu models' kits", util::toUtf8(path).c_str(), g_slots.size(),
              g_parts.size(), g_kits.size());
    if (noFile) {
        g_missing = true;
        util::notify("Kerosene\\vehicle_parts.txt is missing: copy Kerosene's whole data folder, not only Kerosene.asi "
                     "(the Mod Shop can't name or group anything without it)");
    }
}

// What a slot does, in the menu's language ("" when vehicle_parts.txt doesn't say).
std::string slotAbout(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    return it == g_slotIndex.end() || g_slots[it->second].about.empty() ? std::string() : i18n::tr(g_slots[it->second].about);
}
// A part's line: what its slot does, then how the part goes on.
std::string partAbout(uint32_t slot, const char* how) {
    const std::string about = slotAbout(slot);
    return about.empty() ? i18n::tr(how) : about + " " + i18n::tr(how);
}

int groupOf(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    if (it == g_slotIndex.end()) return kAdvanced;
    for (int g = 0; g < kGroupCount; ++g)
        if (g_slots[it->second].group == kGroups[g]) return g;
    return kAdvanced;
}

// The parts a vehicle stands on: a new one changes how high it sits. A vehicle that stands still sleeps, and only came up
// or down once it moved, so it's woken (settleRide, tick); the 3D workshop, which holds it still, lets it go for a moment.
constexpr uint32_t kSuspensionSlot = 0xE6DE018F;  // joaat("suspension")
int g_rides = 0;
void noteRide(uint32_t slot) {
    if (groupOf(slot) == kWheels || slot == kSuspensionSlot) ++g_rides;
}
void settleRide(double now) {
    static int seen = 0;
    static double again = 0.;  // the part can come a moment after the change
    if (g_rides != seen) again = now + 0.5;
    else if (again <= 0. || now < again) return;
    else again = 0.;
    seen = g_rides;
    const Vehicle v = game::vehicle();
    if (game::exists(v)) PHYSICS::ACTIVATE_PHYSICS(v);
}
// "Lowered 5 cm" -5, "Raised 12 cm" 12, "Standard Height" 0; a part that doesn't say goes last.
int rideHeight(uint32_t item) {
    if (!named(item)) return 1000;
    const std::string& name = g_parts.find(item)->second;  // as the data has it, in centimetres
    int cm = 0;
    if (std::sscanf(name.c_str(), "Lowered %d cm", &cm) == 1) return -cm;
    if (std::sscanf(name.c_str(), "Raised %d cm", &cm) == 1) return cm;
    return name == "Standard Height" ? 0 : 999;
}

// ---- reading and fitting ------------------------------------------------------------------------------------------
bool natives() { return game::nativeOk(kGetSlot) && game::nativeOk(kFit) && game::nativeOk(kRemove); }
void nativeFit(const Vehicle& v, uint32_t item) { vh::invoke<void>(kFit, v, uint64_t(item), uint64_t(0)); }
void nativeRemove(const Vehicle& v, uint32_t item) { vh::invoke<void>(kRemove, v, uint64_t(item)); }

// 0.14.2: ViceHook's part calls (main.h, "Vehicle parts"), looked up so an older ViceHook still runs the natives' way.
struct PartApi {
    int (*get)(Vehicle, uint32_t*, int) = nullptr;
    BOOL (*add)(Vehicle, uint32_t) = nullptr;
    BOOL (*remove)(Vehicle, uint32_t) = nullptr;
    int (*fits)(Vehicle, uint32_t) = nullptr;  // vehicleModFits: 1 suits the model, 0 only other models', -1 can't tell
    bool looked = false;
};
PartApi& api() {
    static PartApi a;
    if (!a.looked) {
        a.looked = true;
        if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
            a.get = reinterpret_cast<int (*)(Vehicle, uint32_t*, int)>(reinterpret_cast<void*>(GetProcAddress(vh, "getVehicleParts")));
            a.add = reinterpret_cast<BOOL (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "addVehiclePart")));
            a.remove = reinterpret_cast<BOOL (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "removeVehiclePart")));
            a.fits = reinterpret_cast<int (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "vehicleModFits")));
        }
        util::log("mod shop: ViceHook's part calls %s", a.get && a.add && a.remove ? "found" : "missing: the natives' way");
    }
    return a;
}
bool apiParts() { const PartApi& a = api(); return a.get && a.add && a.remove; }
// The car's whole part list (factory parts, the shops', the ones added since). False: can't be read.
bool allParts(const Vehicle& v, std::vector<uint32_t>* out) {
    out->clear();
    if (!api().get || !game::exists(v)) return false;
    std::vector<uint32_t> buf(512);
    int n = api().get(v, buf.data(), int(buf.size()));
    if (n > int(buf.size())) {
        buf.resize(size_t(n));
        n = api().get(v, buf.data(), int(buf.size()));
    }
    if (n < 0 || n > int(buf.size())) return false;
    out->assign(buf.begin(), buf.begin() + n);
    return true;
}
// The same, read at most every 0.25 s (pages, slot reads and checks ask often); a fit reads it again.
struct NowParts { Vehicle v; double at = 0; bool ok = false; std::vector<uint32_t> ids; };
NowParts g_nowParts;
const NowParts& nowParts(const Vehicle& v) {
    const double t = util::now();
    if (g_nowParts.v != v || t >= g_nowParts.at) {
        g_nowParts.v = v;
        g_nowParts.at = t + 0.25;
        g_nowParts.ok = allParts(v, &g_nowParts.ids);
    }
    return g_nowParts;
}
void forgetNowParts() { g_nowParts.at = 0; }
bool onCar(const Vehicle& v, uint32_t item) {
    const NowParts& n = nowParts(v);
    return n.ok && std::find(n.ids.begin(), n.ids.end(), item) != n.ids.end();
}
// The slot a part goes in, by the game's slot native, kept (a part's slot never changes).
uint32_t partSlot(uint32_t id) {
    static std::unordered_map<uint32_t, uint32_t> s_slot;
    const auto it = s_slot.find(id);
    if (it != s_slot.end()) return it->second;
    const uint32_t s = slotOf(id);
    if (s_slot.size() < 50000) s_slot[id] = s;
    return s;
}
// The part the car's whole list has in SLOT (0: none). A part the fit native refuses, put on by ViceHook's add,
// reads 00000000 in its slot and is still on this list (a forced tire, a lift kit, a factory bumper).
uint32_t listedOnCar(const Vehicle& v, uint32_t slot) {
    const NowParts& n = nowParts(v);
    if (!n.ok) return 0;
    for (uint32_t id : n.ids)
        if (id != slot && partSlot(id) == slot) return id;
    return 0;
}
// Whether a part suits the car's model (-1 can't tell: kept).
bool fitsModel(const Vehicle& v, uint32_t item) { return !api().fits || api().fits(v, item) != 0; }

// The car's mod component, found once a second at most: finding it reads memory with VirtualQuery, about 3 ms a call under
// larp (research/vehicles/NOTES.md), and a group page reads every slot of the car.
struct InfoCache { Vehicle v; vmods::Info in; bool ok = false; double at = 0; };
InfoCache g_info;
const vmods::Info* infoOf(const Vehicle& v) {
    const double now = util::now();
    if (g_info.v != v || now >= g_info.at) {
        g_info.v = v;
        g_info.at = now + 1.0;
        g_info.ok = game::exists(v) && vmods::inspect(Entity(v), &g_info.in) && g_info.in.ecs;
    }
    return g_info.ok ? &g_info.in : nullptr;
}

bool gameAdd(const Vehicle& v, uint32_t item) {
    const vmods::Info* info = infoOf(v);
    if (!info || !info->compC1E) return false;
    const vmods::Info& in = *info;
    uint64_t def = 0;
    if (!vmods::findItems(&item, 1, &def) || !def) return false;
    return vmods::addPart(in, def);
}

// The parts Kerosene changed on a car, as they were before (Back to Stock). The last six cars.
// 0.14.2: and the car's whole part list before the first change (parts; ViceHook's getVehicleParts), which Back to
// Stock puts back as it was.
// touched: every slot Kerosene changed on it (Back to Stock leaves the others, a paint from another page say, alone).
struct Stock {
    Vehicle v;
    std::map<uint32_t, uint32_t> items;
    std::vector<uint32_t> parts;
    bool snapped = false;
    std::set<uint32_t> touched;
};
std::vector<Stock> g_stock;
Stock* stockOf(const Vehicle& v, bool make) {
    for (Stock& s : g_stock)
        if (s.v == v) return &s;
    if (!make) return nullptr;
    if (g_stock.size() >= 6) g_stock.erase(g_stock.begin());
    g_stock.push_back(Stock{});
    g_stock.back().v = v;
    return &g_stock.back();
}
void snapStock(const Vehicle& v) {
    Stock* s = stockOf(v, true);
    if (s->snapped) return;
    s->snapped = true;
    if (allParts(v, &s->parts)) util::log("mod shop: %zu parts on the car before the first change, kept for Back to Stock", s->parts.size());
}
void rememberStock(const Vehicle& v, uint32_t slot, int64_t cur) {
    snapStock(v);
    Stock* s = stockOf(v, true);
    s->touched.insert(slot);
    if (cur < 0) return;  // unknown: nothing to put back
    if (!s->items.count(slot)) s->items[slot] = uint32_t(cur);
}

// Fits waiting for their check, and batches (Full Upgrade, a saved vehicle) that say how many took when all are checked.
// again: tries left for a part of the paint; quiet: one that only goes along with what you chose, nothing on screen about it.
struct Pending { Vehicle v; uint32_t slot = 0, item = 0; double at = 0; bool added = false; int batch = 0; int again = 0; bool quiet = false; };
bool g_paintFit = false, g_quietFit = false;
struct Batch { int id = 0; std::string what; int total = 0, done = 0, took = 0; bool noForce = false; };
std::vector<Pending> g_pending;
std::vector<Batch> g_batches;
int g_nextBatch = 1, g_openBatch = 0;
// The open batch never forces a part the fit native refused on with the game's add (Random Look, without ViceHook's
// part calls: that add puts the part on beside the one there, so presses piled parts up).
void openBatchNoForce() {
    for (Batch& b : g_batches)
        if (b.id == g_openBatch) b.noForce = true;
}
// A batch of the car's still being checked (a second Random Look or Full Upgrade waits for it).
bool busyWith(const Vehicle& v) {
    for (const Pending& p : g_pending)
        if (p.v == v && p.batch) return true;
    return false;
}
bool batchNoForce(int id) {
    for (const Batch& b : g_batches)
        if (b.id == id) return b.noForce;
    return false;
}
bool g_saidRefused = false;
// Back to Stock's check, a moment after: what's still off or still on, in the log and on screen.
struct StockCheck { Vehicle v; double at = 0; vshop_stock::Plan want; int again = 2; };  // again: tries left for what is missing
std::vector<StockCheck> g_stockChecks;

void finish(int batch, bool took) {
    if (!batch) return;
    for (size_t i = 0; i < g_batches.size(); ++i) {
        Batch& b = g_batches[i];
        if (b.id != batch) continue;
        ++b.done;
        b.took += took ? 1 : 0;
        if (b.done >= b.total) {
            util::log("mod shop: %s: %d of %d parts in their slots", b.what.c_str(), b.took, b.total);
            util::notify(i18n::tr("%s: %d of %d parts on").c_str(), b.what.c_str(), b.took, b.total);
            g_batches.erase(g_batches.begin() + long(i));
        }
        return;
    }
}

// ---- the 3D Vehicle Workshop (showroom.cpp) -----------------------------------------------------------------------------
// The part of the selected row is on the car before you choose it. kept: the parts the car has for real, its whole list.
struct Look {
    bool on = false, fitting = false;
    Vehicle v, firstCar;
    std::vector<uint32_t> kept, first;
    Row shown;           // the part shown now (part: there is one)
    double settle = 0.;  // a part was chosen: the list is read again then, and nothing is shown until it is
    double check = 0.;   // put back: checked then
    int tries = 0;
    Row dropped;         // the part put back last, until it's seen that it is
    int again = 0;
};
Look g_look;
std::map<int, std::map<int, Row>> g_rowsOf;  // page -> row -> what it stands for
uint32_t keptIn(uint32_t slot) {
    for (uint32_t id : g_look.kept)
        if (id != slot && partSlot(id) == slot) return id;
    return 0;
}
void forgetPending(const Vehicle& v, uint32_t slot) {
    for (size_t i = 0; i < g_pending.size();) {
        if (g_pending[i].v == v && g_pending[i].slot == slot && !g_pending[i].batch) g_pending.erase(g_pending.begin() + long(i));
        else ++i;
    }
}
// Every single part of the car's still waiting for its check: it's about to get others, and a try again would fight those.
void forgetPending(const Vehicle& v) {
    g_pending.erase(std::remove_if(g_pending.begin(), g_pending.end(), [&v](const Pending& p) { return p.v == v && !p.batch; }), g_pending.end());
}
// A colour goes on only with its finish on the car, so the finishes go first.
void finishesFirst(std::vector<uint32_t>& on) {
    std::stable_partition(on.begin(), on.end(), [](uint32_t id) {
        const uint32_t s = partSlot(id);
        return std::any_of(std::begin(kColorParts), std::end(kColorParts), [s](const ColorPart& p) { return p.finish == s; });
    });
}
// The car's list made WANT again: the parts that are missing go on first (each replaces the one in its slot, so a car is never
// without its wheels), then what's still too many comes off, but nothing of the wheels'. The number of changes.
int putBack(const std::vector<uint32_t>& want) {
    std::vector<uint32_t> now;
    if (!allParts(g_look.v, &now)) return 0;
    int n = 0;
    std::vector<uint32_t> on = vshop_stock::back(now, want).on;
    finishesFirst(on);
    for (uint32_t id : on) n += api().add(g_look.v, id) ? 1 : 0;
    if (allParts(g_look.v, &now))
        for (uint32_t id : vshop_stock::back(now, want).off) {
            const uint32_t s = partSlot(id);
            if (s != kWheelsSlot && s != kRimsSlot) n += api().remove(g_look.v, id) ? 1 : 0;
        }
    forgetNowParts();
    return n;
}

// ---- the car's slots and parts ------------------------------------------------------------------------------------
// Read for the car you're in when a page opens (the game's own lists, vmods); empty off build 1.0.2.1.
struct Car {
    Vehicle v;
    uint64_t model = 0;
    bool readable = false;
    std::vector<uint32_t> slots;
    std::map<uint32_t, std::vector<uint32_t>> parts;
};
Car g_car;
const Car& car(bool fresh) {
    const Vehicle v = game::vehicle();
    if (!fresh && v == g_car.v && game::exists(v)) return g_car;
    g_car = Car{};
    g_car.v = v;
    if (!game::exists(v)) return g_car;
    g_car.model = game::modelOf(v);
    const vmods::Info* in = infoOf(v);
    if (!in || !vmods::slotList(*in, &g_car.slots)) return g_car;
    g_car.readable = true;
    for (uint32_t s : g_car.slots) vmods::slotParts(*in, s, &g_car.parts[s]);
    // What the game listed, once per car (ViceHook.log): every slot, how many parts, and the part in it.
    static Vehicle s_logged;
    if (s_logged != v) {
        s_logged = v;
        size_t withParts = 0, total = 0;
        std::string line;
        for (uint32_t s : g_car.slots) {
            const size_t n = g_car.parts[s].size();
            withParts += n ? 1 : 0;
            total += n;
            line += util::fmt(" %s=%zu", slotName(s).c_str(), n);
        }
        util::log("mod shop: %s: %zu slots, %zu with parts listed, %zu parts:%s", models::vehicleName(g_car.model).c_str(),
                  g_car.slots.size(), withParts, total, line.c_str());
    }
    return g_car;
}
// Outside the functions that return it: as a static in one, the compiler makes one of two versions of the code by chance.
const std::vector<uint32_t> kNoParts;
const std::vector<uint32_t>& listed(uint32_t slot) {
    const auto it = g_car.parts.find(slot);
    return it == g_car.parts.end() ? kNoParts : it->second;
}
bool hasSlot(uint32_t slot) { return std::find(g_car.slots.begin(), g_car.slots.end(), slot) != g_car.slots.end(); }

// Parts for This Vehicle: its model's parts across all its kits (data\vehicle_model_parts.txt), by the slot the game
// says each goes in. Read for one model at a time.
uint64_t g_mpModel = 0;
std::map<uint32_t, std::vector<uint32_t>> g_modelParts;
const std::vector<uint32_t>& modelParts(uint32_t slot) {
    if (g_mpModel != g_car.model) {
        g_mpModel = g_car.model;
        g_modelParts.clear();
        const models::Model* m = models::find(models::VEHICLES, g_car.model);
        if (m && game::nativeOk(kItemSlot)) {
            const std::string prefix = util::lower(m->name) + "|";
            for (const std::string& l : util::readLines(util::dataDir() + L"vehicle_model_parts.txt")) {
                if (l.compare(0, prefix.size(), prefix) != 0) continue;
                int n = 0;
                for (const std::string& h : util::split(l.substr(prefix.size()), ',')) {
                    const uint32_t item = uint32_t(strtoul(h.c_str(), nullptr, 16));
                    if (!item) continue;
                    const uint32_t s = vh::invoke<uint32_t>(kItemSlot, uint64_t(item));
                    if (s && s != item) g_modelParts[s].push_back(item), ++n;
                }
                util::log("mod shop: %s: %d parts of its kits in %zu slots", m->name.c_str(), n, g_modelParts.size());
                break;
            }
        }
    }
    const auto it = g_modelParts.find(slot);
    return it == g_modelParts.end() ? kNoParts : it->second;
}

// Every Part in the Game: the catalog by slot. The slot each item's meta names is used when the game's own slot native
// agrees with it on a sample; otherwise the native is asked for every item, a thousand a frame (vshop::tick).
std::vector<vmods::CatalogItem> g_catalog;
std::unordered_map<uint32_t, std::vector<uint32_t>> g_bySlot;
int g_catalogState = 0;  // 0 not read, 1 reading by native, 2 ready, -1 unreadable
size_t g_classifyAt = 0;
void readCatalog() {
    if (g_catalogState) return;
    if (!vmods::catalog(&g_catalog) || g_catalog.empty()) {
        g_catalogState = -1;
        return;
    }
    int sample = 0, agree = 0;
    if (game::nativeOk(kItemSlot))
        for (size_t i = 0; i < g_catalog.size() && sample < 64; i += std::max<size_t>(1, g_catalog.size() / 64)) {
            if (!g_catalog[i].slot) continue;
            ++sample;
            agree += vh::invoke<uint32_t>(kItemSlot, uint64_t(g_catalog[i].hash)) == g_catalog[i].slot ? 1 : 0;
        }
    const bool trustMeta = sample >= 8 && agree * 10 >= sample * 9;
    util::log("mod shop: catalog %zu mod items; the meta's slot agrees with the game's on %d of %d: %s", g_catalog.size(), agree,
              sample, trustMeta ? "used as it is" : "every item asked instead");
    if (trustMeta || !game::nativeOk(kItemSlot)) {
        for (const vmods::CatalogItem& c : g_catalog)
            if (c.slot) g_bySlot[c.slot].push_back(c.hash);
        g_catalogState = 2;
    } else {
        g_catalogState = 1;
        g_classifyAt = 0;
    }
}

// ---- names --------------------------------------------------------------------------------------------------------
// The colour the game gives an item, asked once (-1: none: it isn't a colour).
std::unordered_map<uint32_t, int32_t> g_colours;
int32_t colourOf(uint32_t item) {
    const auto it = g_colours.find(item);
    if (it != g_colours.end()) return it->second;
    uint8_t r = 0, g = 0, b = 0;
    const int32_t c = vmods::itemColour(item, &r, &g, &b) ? int32_t((r << 16) | (g << 8) | b) : -1;
    g_colours[item] = c;
    return c;
}

bool named(uint32_t item) {
    load();
    return g_parts.count(item) > 0;
}

// What a part is called on a page: the game's name (a paint with its colour: "Jade #2E8B57"); a colour the game has no
// name for, or only a number ("Paint 216"), by its colour ("Dark Red #8B1E1E"); a part of the model's own with no name in the game's files by its slot and
// place ("Spoiler 3 (factory)", *unnamed counts them on the page; without it "Factory part").
std::string label(uint32_t slot, uint32_t item, int* unnamed) {
    if (!item) return i18n::tr("None");
    const int32_t c = colourOf(item);
    const std::string hex = c >= 0 ? util::fmt(" #%06X", unsigned(c)) : std::string();
    if (named(item) && (c < 0 || !carcolor::numbered(partName(item)))) return partName(item) + hex;
    if (c >= 0) return i18n::tr(carcolor::words(uint32_t(c)).name) + hex;
    if (!unnamed) return i18n::tr("Factory part");
    return util::fmt(i18n::tr("%s %d (factory)").c_str(), slotName(slot).c_str(), ++*unnamed);
}
std::string itemName(uint32_t item) { return label(0, item, nullptr); }

// What a page shows: the car you're in, its name.
std::string carName() {
    const std::string n = models::vehicleName(g_car.model);
    return n.empty() ? util::fmt("0x%016llX", (unsigned long long)g_car.model) : n;
}

// The item in the open slot page's slot, read at most every 0.3 s (each read walks the game's mod component).
uint32_t g_slot = 0;  // the slot page's slot
struct Cur { Vehicle v; uint32_t slot = 0; int64_t item = -1; double at = 0; };
Cur g_cur;
int64_t current(uint32_t slot) {
    const double now = util::now();
    const Vehicle v = game::vehicle();
    if (g_cur.v != v || g_cur.slot != slot || now >= g_cur.at) g_cur = {v, slot, game::exists(v) ? readSlot(v, slot) : -1, now + 0.3};
    return g_cur.item;
}

// ---- Full Upgrade, Back to Stock, Random Look --------------------------------------------------------------------------
// Performance slots Full Upgrade fills: not nitrous (a button to fire), weight, drivetrain or pro builds (whole looks).
bool upgradeSlot(uint32_t slot) {
    static const uint32_t skip[] = {util::joaat("boost"), util::joaat("weight"), util::joaat("drive"), util::joaat("probuild_presets")};
    for (uint32_t s : skip) if (s == slot) return false;
    return groupOf(slot) == 0;
}
// The best of a slot's parts: the highest "Stage N" / "Level N" / "N" in its name, else the last the game lists.
uint32_t best(const std::vector<uint32_t>& parts) {
    uint32_t pick = parts.empty() ? 0 : parts.back();
    int top = -1;
    for (uint32_t p : parts) {
        const std::string n = util::lower(partName(p));
        int rank = -1;
        for (const char* w : {"stage ", "level ", "tier "}) {
            const size_t at = n.find(w);
            if (at != std::string::npos) rank = atoi(n.c_str() + at + strlen(w));
        }
        if (rank > top) top = rank, pick = p;
    }
    return pick;
}

Vehicle needCar() {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) { util::notify("Get in a vehicle first"); return Vehicle{}; }
    if (!natives()) { util::notify("This game build doesn't have the mod item natives"); return Vehicle{}; }
    return v;
}

// A held key or quick presses: the next Random Look or Full Upgrade waits until the last one's parts are checked.
bool stillFitting(const Vehicle& v) {
    if (!busyWith(v)) return false;
    util::notify("Still putting the last parts on: a moment");
    return true;
}

void fullUpgrade() {
    const Vehicle v = needCar();
    if (!v.valid() || stillFitting(v)) return;
    const Car& c = car(true);
    if (!c.readable) return util::notify("The parts list can't be read on this game build (1.0.2.1 only)");
    beginBatch(i18n::tr("Full Upgrade"));
    int n = 0, already = 0;
    for (uint32_t s : c.slots) {
        if (!upgradeSlot(s) || listed(s).empty()) continue;
        const uint32_t item = best(listed(s));
        util::log("mod shop: Full Upgrade: %s (%08X): %s (%08X) of %zu", slotName(s).c_str(), s, partName(item).c_str(), item, listed(s).size());
        if (readSlot(v, s) == int64_t(item)) { ++already; continue; }
        fit(v, s, item, false);
        ++n;
    }
    endBatch();
    if (!n) util::notify(already ? i18n::tr("Already fully upgraded (%d slots)").c_str() : i18n::tr("The game lists no upgrade parts for this vehicle").c_str(), already);
}

void backToStock() {
    const Vehicle v = needCar();
    if (!v.valid() || stillFitting(v)) return;
    if (g_look.on || g_look.settle > 0. || g_look.check > 0.)  // not put back first: that would be two finishes in one frame
        g_look.shown = g_look.dropped = Row{}, g_look.check = 0., g_look.settle = util::now() + 0.6;
    Stock* s = stockOf(v, false);
    if (!s || (s->items.empty() && s->parts.empty())) return util::notify("Kerosene hasn't changed this vehicle's parts");
    forgetPending(v);
    // 0.14.2 (#363): the car's whole part list back as it was before Kerosene's first change, in the slots Kerosene
    // changed: what was added since off (the parts no slot read shows too), the factory parts on.
    std::vector<uint32_t> now;
    if (s->snapped && !s->parts.empty() && apiParts() && allParts(v, &now)) {
        vshop_stock::Plan p = vshop_stock::plan(now, s->parts, partSlot, s->touched);
        finishesFirst(p.on);
        int changed = 0;
        for (uint32_t id : p.off) {
            // A finish isn't taken off when its own goes on in its place: the game takes the colour and sheen off with it.
            const uint32_t s = partSlot(id);
            const int i = paintIndex(s);
            if (i >= 0 && s == kColorParts[i].finish && std::any_of(p.on.begin(), p.on.end(), [s](uint32_t o) { return partSlot(o) == s; })) continue;
            changed += api().remove(v, id) ? 1 : 0;
        }
        for (uint32_t id : p.on) changed += api().add(v, id) ? 1 : 0;
        util::log("mod shop: Back to Stock: %zu parts off, %zu back on (%zu slots changed, %zu parts saved)", p.off.size(),
                  p.on.size(), s->touched.size(), s->parts.size());
        for (uint32_t id : p.off) util::log("mod shop: Back to Stock: off %s (%08X)", partName(id).c_str(), id);
        for (uint32_t id : p.on) util::log("mod shop: Back to Stock: on %s (%08X)", partName(id).c_str(), id);
        for (uint32_t id : p.dropped)  // 0.15.0 (#363)
            util::log("mod shop: Back to Stock: the game had taken off %s (%08X), slot %08X", partName(id).c_str(), id, partSlot(id));
        forgetNowParts();
        if (g_cur.v == v) g_cur.at = 0;
        if (!changed && p.off.empty() && p.on.empty()) return util::notify("Already on its own parts");
        ++g_rides;
        g_stockChecks.push_back({v, util::now() + 0.5, p});
        return;
    }
    // Without ViceHook's part calls (or no list read): slot by slot, the way before 0.14.2.
    const std::map<uint32_t, uint32_t> items = s->items;
    beginBatch(i18n::tr("Back to Stock"));
    int n = 0;
    for (const auto& kv : items)
        if (readSlot(v, kv.first) != int64_t(kv.second)) { fit(v, kv.first, kv.second, true); ++n; }
    endBatch();
    if (!n) util::notify("Already on its own parts");
}

// The rim styles that suit the car (vehicleModFits), the car's own listed rims too.
std::vector<uint32_t> rimChoices(const Vehicle& v) {
    std::vector<uint32_t> out;
    std::set<uint32_t> seen;
    for (uint32_t id : listed(kRimsSlot))
        if (seen.insert(id).second && fitsModel(v, id)) out.push_back(id);
    for (uint32_t id : kRimStyles)
        if (seen.insert(id).second && fitsModel(v, id)) out.push_back(id);
    return out;
}

// A random part in every slot of the looks (body, rims, tires, livery, lights): the performance and the sizes stay.
// 0.14.2 (#363): not the wheels slot (975AC445: the wheel's position part; a random one there took the wheels off),
// the rims from the rim styles; only parts that suit the model, no bash or bull bars for a bumper; and it waits while
// the last look is still being checked.
void randomLook() {
    const Vehicle v = needCar();
    if (!v.valid() || stillFitting(v)) return;
    const Car& c = car(true);
    if (!c.readable) return util::notify("The parts list can't be read on this game build (1.0.2.1 only)");
    static const uint32_t looks[] = {util::joaat("tyre_presets"), util::joaat("livery"), util::joaat("livery_layer_2"),
                                     util::joaat("tyres_sidewall_sticker")};
    static bool s_seeded = false;
    if (!s_seeded) { s_seeded = true; srand(unsigned(GetTickCount())); }
    const bool viaHook = apiParts();
    beginBatch(i18n::tr("Random Look"));
    if (!viaHook) openBatchNoForce();
    for (uint32_t s : c.slots) {
        if (s == kWheelsSlot || s == kRimsSlot) continue;
        const int g = groupOf(s);
        bool pick = g == 1 || g == 4;
        for (uint32_t l : looks) pick = pick || l == s;
        if (!pick) continue;
        std::vector<uint32_t> choices;
        for (uint32_t item : listed(s)) {
            if (!item || !fitsModel(v, item)) continue;
            const std::string n = util::lower(partName(item));
            if (n.find("bash bar") != std::string::npos || n.find("bull bar") != std::string::npos) continue;
            choices.push_back(item);
        }
        if (choices.size() < 2) continue;
        fit(v, s, choices[size_t(rand()) % choices.size()], false);
    }
    // Rims: only through ViceHook's add, which replaces the rim (the game's add would put a second set on).
    if (viaHook) {
        const std::vector<uint32_t> rims = rimChoices(v);
        if (!rims.empty()) fit(v, kRimsSlot, rims[size_t(rand()) % rims.size()], true);
    }
    endBatch();
}

// ---- Armour ------------------------------------------------------------------------------------------------------------
// The game's own bulletproof parts (#240), from vehicle_metadata.rpf of build 1.0.2.1. Two of their slots have no name of
// their own in _common/modtypes, so they were numbers under Advanced: body_armour (76694229) and tyre_armour (C496B855);
// the glass is a part in the Windows slot (its feature is joaat("feature_bulletproof_glass")). A part's protection is in
// its features: damage zones (veh_body_metal, veh_chassis, veh_engine for the body armour; veh_wheel_tyre for the tyres)
// and damage factors. Of body_armour's five parts, part 4 (06F8B9A9: factors 0 to 0.2) is the strongest; 1 to 3 range
// from 0.8 down to 0.1, and part 5 (46564C08, on no vehicle) leaves out the engine and body zones. The body armour also
// covers the engine. Vehicles that come with them: the Emancipator Stallion (glass, tyres, body 2), Bourbon Windsor,
// Black Moth Patriot, Beast Chino, Devil's Rope Gauntlet (glass only), Tsunami Zorrusso (tyres only) and more. Fitted
// like any part through the game's own add routine (anyPart), so they go on any car; Back to Stock takes them off.
constexpr uint32_t kSlotBodyArmour = 0x76694229, kSlotTyreArmour = 0xC496B855, kSlotWindows = 0xBF7DCC43;
constexpr uint32_t kBodyArmour[5] = {0xCDFB47AB, 0xDB37E224, 0xF9951EE2, 0x06F8B9A9, 0x46564C08};
constexpr uint32_t kBulletproofTyres = 0x814A5969, kBulletproofGlass = 0xB8F23806;

// The fuel tank is no damage zone of any part (the zones the parts list: body materials, chassis, engine, interior,
// rotor, rubber, wheel hub, tyres); the game keeps it apart, as its petrol tank health. Two natives switch its damage
// and its fires off on one vehicle, for as long as that vehicle exists (not kept in the save like a part).
constexpr uint64_t kTankDamage = 0x5DFFE3EBA86A0418ull, kTankFires = 0xE64FB50048F67954ull;
bool protectTank(const Vehicle& v, bool on) {
    if (!game::nativeOk(kTankDamage) || !game::nativeOk(kTankFires)) return false;
    VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_DAMAGE(v, on ? TRUE : FALSE);
    VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_FIRES(v, on ? TRUE : FALSE);
    if (on) VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v, 1000.f);
    util::log("mod shop: fuel tank protection %s", on ? "on" : "off");
    return true;
}

void fitArmour(const char* what, std::initializer_list<std::pair<uint32_t, uint32_t>> parts) {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    beginBatch(i18n::tr(what));
    for (const auto& [slot, item] : parts) {
        util::log("mod shop: %s: slot %08X item %08X", what, slot, item);
        fit(v, slot, item, true);
    }
    endBatch();
}

// ---- pages -----------------------------------------------------------------------------------------------------------
int g_root = -1, g_groupPage = -1, g_slotPage = -1, g_moreParts = -1, g_everyPart = -1, g_standoutPage = -1, g_wheels = -1, g_armour = -1;
int g_colorsPage = -1, g_colorGroupPage = -1, g_colorFindPage = -1, g_customPage = -1, g_finishPage = -1;
int g_group = 0;
bool g_everything = false;  // Show Every Slot: slots this car doesn't list too, and Every Part in the Game
bool g_bulletproof = false;

// ---- Vehicle Stats -----------------------------------------------------------------------------------------------------
int g_statsPage = -1;
struct StatsRead { Vehicle v; carstats::Stats s; double at = 0; };
StatsRead g_statsRead;
// What the game says of the vehicle now, read at most five times a second.
const carstats::Stats& statsOf(const Vehicle& v) {
    const double t = util::now();
    if (g_statsRead.v == v && t < g_statsRead.at) return g_statsRead.s;
    g_statsRead = {v, {}, t + 0.2};
    carstats::Stats& s = g_statsRead.s;
    if (!game::exists(v)) return s;
    s.set(carstats::Speed, VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED(v));
    if (!vhx::ready(vhx::Feature::Handling)) return s;
    const auto read = [&](int stat, uint32_t field, float add = 0.f) {
        float f = 0.f;
        if (vhx::calls().vehicleHandlingGet(v, field, &f)) s.set(stat, f + add);
    };
    read(carstats::Brakes, VH_HANDLING_BRAKE_FORCE);
    read(carstats::Grip, VH_HANDLING_GRIP);
    read(carstats::Steering, VH_HANDLING_STEERING_LOCK);
    read(carstats::Weight, VH_HANDLING_MASS);
    read(carstats::Gears, VH_HANDLING_GEAR_COUNT, -1.f);  // reverse counts
    return s;
}
void buildStats(ui::Menu& m) {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) { m.info("Get in a vehicle", "The stats are those of the vehicle you're in."); return; }
    m.info(models::vehicleName(game::modelOf(v)), "Read from the game, with the parts on it now.");
    for (int i = 0; i < carstats::kCount; ++i)
        m.info(carstats::kInfo[i].name, carstats::kInfo[i].about, [i] {
            const Vehicle now = game::vehicle();
            const carstats::Stats& s = statsOf(now);
            return s.has[i] ? statText(i, s.v[i], s.v[i]) : std::string("-");
        });
}

std::string countText(size_t n) { return n ? util::fmt("%zu", n) : std::string(); }

int pageOf(const ui::Menu& m) {
    for (int id : {g_groupPage, g_slotPage, g_moreParts, g_everyPart, g_standoutPage, g_wheels, g_colorsPage, g_colorGroupPage, g_colorFindPage,
                   g_customPage, g_finishPage})
        if (id >= 0 && &ui::get(id) == &m) return id;
    return -1;
}
void noRows(const ui::Menu& m) { g_rowsOf[pageOf(m)].clear(); }
void noteRow(const ui::Menu& m, const Row& r) { g_rowsOf[pageOf(m)][int(m.items.size()) - 1] = r; }  // the last row

int g_unnamedOnPage = 0;  // the unnamed parts numbered on the page being built
void partRow(ui::Menu& m, uint32_t slot, uint32_t item, bool anyPart, const char* desc, const std::string& name = "") {
    m.action(name.empty() ? label(slot, item, &g_unnamedOnPage) : name, partAbout(slot, desc), [slot, item, anyPart] {
         const Vehicle v = needCar();
         if (v.valid()) fit(v, slot, item, anyPart);
         if (v.valid() && g_look.on) util::notify(i18n::tr("Fitting %s").c_str(), itemName(item).c_str());
     })
        .val([slot, item] {
            if (g_look.on && g_look.shown.part && g_look.shown.slot == slot)
                return g_look.shown.item == item ? i18n::tr("Shown: Enter keeps it") : keptIn(slot) == item ? i18n::tr("Fitted") : std::string();
            return current(slot) == int64_t(item) ? i18n::tr("Fitted") : std::string();
        });
    // Every Part in the Game holds parts of other models: those go on only when chosen.
    noteRow(m, {slot, item, true, anyPart, pageOf(m) != g_everyPart});
}

// The liveries of the Standout Vehicles: this model's (each under its own name), or the ones of other models that show here
// too (one that several wear once). Which show was seen in game (2026-12-28).
std::vector<const Standout*> standoutLiveries(bool own) {
    load();
    const models::Model* m = models::find(models::VEHICLES, g_car.model);
    const std::string model = m ? util::lower(m->name) : std::string();
    std::vector<const Standout*> out;
    std::set<uint32_t> seen;
    for (const Standout& s : g_standouts)
        if (s.model == model) {
            seen.insert(s.item);
            if (own) out.push_back(&s);
        }
    if (!own)
        for (const Standout& s : g_standouts)
            if (s.anywhere && seen.insert(s.item).second) out.push_back(&s);
    return out;
}

void buildSlot(ui::Menu& m) {
    load();
    noRows(m);
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "The parts listed are the ones the vehicle you're in accepts."); return; }
    const std::vector<uint32_t>& parts = listed(g_slot);
    // 0.15.0 (#395 nuubcake11): no Remove on Rims and Wheels (nor a Stock row that is one): a car whose wheels were taken
    // off there stayed without them, and the same wheel put back in its slot didn't bring them back.
    const bool wheelSlot = g_slot == kWheelsSlot || g_slot == kRimsSlot;
    if (Stock* s = stockOf(c.v, false))
        if (s->items.count(g_slot)) {
            const uint32_t own = s->items[g_slot];
            if (own || !wheelSlot) m.action(util::fmt(i18n::tr("Stock: %s").c_str(), itemName(own).c_str()), "What this vehicle had in this slot before "
                     "Kerosene changed it.", [own] {
                const Vehicle v = needCar();
                if (v.valid()) fit(v, g_slot, own, true);
            });
            if (own || !wheelSlot) noteRow(m, {g_slot, own, own != 0, true, own != 0});
        }
    if (!wheelSlot) m.action("Remove", "Takes the part in this slot off. Some slots (body, rims) need a part, so the game may put "
             "one back.", [] {
         const Vehicle v = needCar();
         if (v.valid()) fit(v, g_slot, 0, false);
     })
        .val([] { return current(g_slot) == 0 ? i18n::tr("Empty") : std::string(); });
    if (!wheelSlot) noteRow(m, {g_slot});
    // Named parts first (in the game's order), then colours, then the model's own parts with no name in the game's files.
    std::vector<uint32_t> order = parts;
    std::stable_sort(order.begin(), order.end(), [](uint32_t a, uint32_t b) {
        auto rank = [](uint32_t i) { return named(i) ? 0 : colourOf(i) >= 0 ? 1 : 2; };
        return rank(a) < rank(b);
    });
    if (g_slot == kSuspensionSlot)  // from the lowest to the highest
        std::stable_sort(order.begin(), order.end(), [](uint32_t a, uint32_t b) { return rideHeight(a) < rideHeight(b); });
    if (g_slot == kRimsSlot) {  // 0.14.2 (#146): the game's rim styles that suit this vehicle, by name
        std::vector<std::pair<std::string, uint32_t>> rows;
        for (uint32_t item : rimChoices(c.v)) rows.emplace_back(itemName(item), item);
        std::sort(rows.begin(), rows.end());
        if (rows.empty()) m.info("No rims listed", "The game names no rim style for this vehicle.");
        for (const auto& row : rows) partRow(m, g_slot, row.second, true, "One of the game's rim styles.");
        return;
    }
    if (g_slot == kLiverySlot && !g_standouts.empty())
        m.link("Standout Liveries", g_standoutPage, "The liveries of the game's one-of-a-kind vehicles: this vehicle's own ones, and those that show on other vehicles too.")
            .val([] { return countText(standoutLiveries(true).size() + standoutLiveries(false).size()); })
            .markNew("0.15.0");
    for (uint32_t item : order) partRow(m, g_slot, item, false, "Made for this vehicle.");
    size_t more = 0;
    for (uint32_t item : modelParts(g_slot)) more += std::find(parts.begin(), parts.end(), item) == parts.end() ? 1 : 0;
    if (parts.empty()) {
        // Nothing the shop sells here: this model's other versions' parts right on the page, else the game's whole list for
        // the slot, so the page is never empty (both go on with the game's add routine).
        for (uint32_t item : modelParts(g_slot))
            partRow(m, g_slot, item, true, "A part of one of this model's other versions. Put on with the game's own add routine.");
        if (!more) {
            readCatalog();
            const auto it = g_bySlot.find(g_slot);
            if (g_catalogState == 2 && it != g_bySlot.end() && !it->second.empty()) {
                std::vector<std::pair<std::string, uint32_t>> rows;
                for (uint32_t item : it->second) rows.emplace_back(itemName(item), item);
                std::sort(rows.begin(), rows.end());
                for (size_t i = 0; i < rows.size() && i < 300; ++i)
                    partRow(m, g_slot, rows[i].second, true, "A part from the game's catalog. Put on with the game's own add routine.");
                if (rows.size() > 300) m.info("More", "Every Part in the Game below has them all, with a search.",
                                              [n = rows.size() - 300] { return util::fmt("+%zu", n); });
            } else {
                m.info("No parts listed", c.readable ? "The game lists no part for this slot on this vehicle." :
                       "The parts list is read from the game: build 1.0.2.1 only.");
            }
        }
        more = 0;  // shown above already
    }
    if (more)
        m.link("Parts for This Vehicle", g_moreParts, "Parts made for this model that its shop doesn't sell: from "
               "its police, taxi and special versions (light bars, bumpers, liveries...).")
            .val([more] { return countText(more); })
            .exp();
    m.link("Every Part in the Game", g_everyPart, "Every part the game has for this slot, from every vehicle. Parts "
           "made for other models may not show or may sit wrong. Search to narrow it.",
           [] { ui::get(g_everyPart).filter.clear(); })
        .exp();
}

void buildStandoutLiveries(ui::Menu& m) {
    noRows(m);
    if (!game::exists(car(false).v)) { m.info("Get in a vehicle", "Get in a vehicle to put a livery on it."); return; }
    for (const bool own : {true, false}) {
        const std::vector<const Standout*> rows = standoutLiveries(own);
        if (rows.empty()) continue;
        if (own) m.info("---- For This Vehicle ----", "Made for this model: they fit as on the standout vehicle itself.");
        else m.info("---- From Other Vehicles ----", "These show on other models too. In the 3D Vehicle Workshop you see each before you put it on.");
        for (const Standout* s : rows)
            partRow(m, kLiverySlot, s->item, true, own ? "The livery of this standout vehicle." : "Made for another vehicle: the picture can be cut off or sit elsewhere.",
                    i18n::name("vehicle_variant", util::fmt("%s|0x%08X", s->model.c_str(), s->preset), s->name));
    }
}

void buildMoreParts(ui::Menu& m) {
    noRows(m);
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", ""); return; }
    const std::vector<uint32_t>& parts = listed(g_slot);
    for (uint32_t item : modelParts(g_slot))
        if (std::find(parts.begin(), parts.end(), item) == parts.end())
            partRow(m, g_slot, item, true, "A part of one of this model's other versions. Put on with the game's own add routine.");
}

void buildEveryPart(ui::Menu& m) {
    noRows(m);
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    m.action("Search...", "Type part of a name (\"carbon\", \"stage\", \"drift\").", [] {
         ui::textInput(i18n::tr("Search parts:"), ui::get(g_everyPart).filter, [](const std::string& s) {
             ui::get(g_everyPart).filter = util::trim(s);
             ui::refresh();
         });
     })
        .val([] { return ui::get(g_everyPart).filter.empty() ? i18n::tr("(type)") : "\"" + ui::get(g_everyPart).filter + "\""; });
    if (!game::exists(c.v)) { m.info("Get in a vehicle", ""); return; }
    readCatalog();
    if (g_catalogState < 0) { m.info("Catalog", "The game's mod item catalog is read from memory: build 1.0.2.1 only.", [] { return i18n::tr("unavailable"); }); return; }
    if (g_catalogState == 1) {
        m.info("Reading the game's catalog...", "Once, a moment the first time.",
               [] { return util::fmt("%zu%%", g_catalog.empty() ? size_t(0) : g_classifyAt * 100 / g_catalog.size()); });
        return;
    }
    const auto it = g_bySlot.find(g_slot);
    if (it == g_bySlot.end() || it->second.empty()) { m.info("No parts", "The game's catalog has no part for this slot."); return; }
    const std::string f = util::lower(m.filter);
    std::vector<std::pair<std::string, uint32_t>> rows;
    for (uint32_t item : it->second) {
        const std::string n = itemName(item);
        if (!f.empty() && util::lower(n).find(f) == std::string::npos) continue;
        rows.emplace_back(n, item);
    }
    std::sort(rows.begin(), rows.end());
    constexpr size_t kMax = 800;
    m.info("Parts", "In this slot, in the whole game (named ones first by name).", [n = rows.size()] { return util::fmt("%zu", n); });
    for (size_t i = 0; i < rows.size() && i < kMax; ++i)
        partRow(m, g_slot, rows[i].second, true, "A part from the game's catalog. Put on with the game's own add routine.");
    if (rows.size() > kMax) m.info("More", "Search to narrow the list.", [n = rows.size() - kMax] { return util::fmt("+%zu", n); });
}

// A group's slots: the car's own, or every slot of the group with Show Every Slot.
std::vector<uint32_t> groupSlots(int g) {
    std::vector<uint32_t> out;
    load();
    for (const SlotInfo& s : g_slots)
        if (groupOf(s.hash) == g && (hasSlot(s.hash) || g_everything)) out.push_back(s.hash);
    for (uint32_t s : g_car.slots)  // a slot the game lists that vehicle_parts.txt doesn't know: Advanced
        if (!g_slotIndex.count(s) && g == kAdvanced) out.push_back(s);
    // 0.14.2 (#146): Rims on every vehicle (the styles are the game's, not the car's list), at the top.
    if (g == kWheels) {
        out.erase(std::remove(out.begin(), out.end(), kRimsSlot), out.end());
        out.insert(out.begin(), kRimsSlot);
    }
    return out;
}

void slotLinks(ui::Menu& m, std::vector<uint32_t> slots) {
    // Slots with parts the game lists first (in the Mod Shop's order), the rest after them.
    auto first = [](uint32_t s) { return s == kRimsSlot || !listed(s).empty(); };
    std::stable_sort(slots.begin(), slots.end(), [first](uint32_t a, uint32_t b) { return first(a) && !first(b); });
    for (uint32_t s : slots) {
        const int64_t cur = readSlot(g_car.v, s);
        const size_t n = listed(s).size();
        std::string desc = s == kRimsSlot ? i18n::tr("The game's rim styles that suit this vehicle.")
                           : hasSlot(s) ? util::fmt(partAbout(s, "%zu to choose from.").c_str(), n)
                                        : partAbout(s, "Not made for this vehicle: a part may go on without showing.");
        m.link(slotName(s), g_slotPage, desc, [s] { g_slot = s; })
            .val([cur] { return cur > 0 ? itemName(uint32_t(cur)) : cur == 0 ? i18n::tr("None") : std::string(); });
        if (!hasSlot(s) && s != kRimsSlot) m.exp();
        noteRow(m, {s});
    }
}

void buildGroup(ui::Menu& m) {
    noRows(m);
    const Car& c = car(true);
    m.title = kGroups[g_group];
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "The Mod Shop shows the vehicle you're in."); return; }
    const std::vector<uint32_t> slots = groupSlots(g_group);
    if (slots.empty()) m.info("Nothing here", "This vehicle has no slot of this kind (Show Every Slot lists the ones it doesn't have).");
    if (g_group == 0) m.link("Vehicle Stats", g_statsPage, "Top speed, brakes, grip, weight and gears, as the game has them now. In the 3D Vehicle Workshop they show beside the parts.");
    slotLinks(m, slots);
}

void buildWheels(ui::Menu& m) {
    noRows(m);
    const Car& c = car(true);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "Rims, tires, sizes, camber and stance of the vehicle you're in."); return; }
    m.info(carName(), c.readable ? "The vehicle you're in." : "The parts list is read from the game: build 1.0.2.1 only.");
    slotLinks(m, groupSlots(kWheels));
    m.toggle("Bulletproof Tires", &g_bulletproof, "Your vehicle's tires can't burst (any vehicle you get into while "
             "this is on).", [] {
         const Vehicle v = game::vehicle();
         if (!g_bulletproof && game::exists(v)) VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, TRUE);
     })
        .action("Fix Tires", "Repairs every tire.", [] {
            const Vehicle v = game::vehicle();
            if (!game::exists(v)) return util::notify("Get in a vehicle first");
            for (int t = 0; t < 8; ++t) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
            util::notify("Tires fixed");
        })
        .toggle("Show Every Slot", &g_everything, "Also the wheel and tire slots this vehicle doesn't list, and "
                "Every Part in the Game. These skip the shop's check, so some may not show.", [] { ui::refresh(); })
        .exp();
}

void buildArmour(ui::Menu& m) {
    if (!game::exists(game::vehicle())) {
        m.info("Get in a vehicle", "Armour goes on the vehicle you're in.");
        return;
    }
    m.action("Full Armour", "Bulletproof glass, tyre armour, the strongest body armour (it also covers the engine) and "
             "a protected fuel tank, on this vehicle.", [] {
        fitArmour("Full Armour", {{kSlotWindows, kBulletproofGlass}, {kSlotTyreArmour, kBulletproofTyres},
                                  {kSlotBodyArmour, kBodyArmour[3]}});
        const Vehicle v = game::vehicle();
        if (game::exists(v)) protectTank(v, true);
    }).exp();
    m.action("Bulletproof Glass", "The windows part with the game's bulletproof glass.",
             [] { fitArmour("Bulletproof Glass", {{kSlotWindows, kBulletproofGlass}}); }).exp();
    // 0.14.5 (#262): Tyre Armour, not Bulletproof Tires, which is Wheels & Tires' switch (0.11.1): that one keeps the
    // tyres of whatever you drive from bursting while it's on; this is a part that stays on this car (D-E-N-U's answer).
    m.action("Tyre Armour", "The game's tyre armour part, kept on this vehicle (Back to Stock takes it off). For tyres that "
             "can't burst on every vehicle you drive: Wheels & Tires > Bulletproof Tires.",
             [] { fitArmour("Tyre Armour", {{kSlotTyreArmour, kBulletproofTyres}}); }).exp();
    m.action("Body Armour", "The game's strongest body armour (part 4 of 5, damage factors 0 to 0.2). It also covers the chassis and the engine.",
             [] { fitArmour("Body Armour", {{kSlotBodyArmour, kBodyArmour[3]}}); }).exp();
    m.action("Protected Fuel Tank", "The fuel tank takes no damage and catches no fire (the game's own switches). "
             "Holds while this vehicle exists: set it again after a load or for a new car.", [] {
        const Vehicle v = needCar();
        if (!v.valid()) return;
        util::notify(protectTank(v, true) ? i18n::tr("Fuel tank protected").c_str() : i18n::tr("This game build doesn't have the fuel tank natives").c_str());
    }).exp();
    m.action("Remove Armour", "Takes the body armour and tyre armour off and the fuel tank protection away. Back to Stock (Mod "
             "Shop) also puts the windows back.", [] {
        fitArmour("Remove Armour", {{kSlotBodyArmour, 0}, {kSlotTyreArmour, 0}});
        const Vehicle v = game::vehicle();
        if (!game::exists(v)) return;
        protectTank(v, false);
        // 0.14.5 (#262, CodeRabbit's review): without ViceHook's part calls (a ViceHook older than 0.14.2's), an armour
        // part the game added may read 00000000 in its slot, and fit() then takes "off" as done. Each armour part comes
        // off by its item too: the remove native is a no-op for a part that isn't on the car.
        if (!apiParts()) {
            for (uint32_t part : kBodyArmour) nativeRemove(v, part);
            nativeRemove(v, kBulletproofTyres);
        }
    }).exp();
}

// ---- Colors ------------------------------------------------------------------------------------------------------------
// One page for the vehicle's colours: groups from red to black, a search by name or code, a colour of your own (the closest
// the game has: it has no way to set any other) and the finish. A colour is a part of the game's; the same colour is there
// several times, and shows here once (vehcolors.h).
struct Palette {
    uint64_t model = 0;
    std::vector<uint32_t> todo;
    std::set<uint32_t> listed;
    size_t at = 0;
    bool started = false, ready = false;
    std::vector<carcolor::Color> raw, colors;
};
std::map<uint32_t, Palette> g_palettes;  // slot -> its colours
uint32_t g_reading = 0;                  // the slot being read
int g_colorPart = 0;                     // index into g_colorParts
std::vector<int> g_colorParts;           // the ones this car has, indices into kColorParts
int g_colorGroup = 0;
std::string g_colorQuery;
int g_rgb[3] = {200, 20, 20};
std::vector<int> g_customRows;           // the custom page's rows that show the colour
double g_customDue = 0.;                 // the numbers changed: the car gets the colour then

const ColorPart& colorPart() {
    const int i = g_colorPart >= 0 && g_colorPart < int(g_colorParts.size()) ? g_colorParts[size_t(g_colorPart)] : 0;
    return kColorParts[i];
}
void findColorParts() {
    const ColorPart was = colorPart();
    g_colorParts.clear();
    for (int i = 0; i < int(std::size(kColorParts)); ++i)
        if (!g_car.readable || hasSlot(kColorParts[i].slot)) g_colorParts.push_back(i);
    g_colorPart = 0;
    for (size_t i = 0; i < g_colorParts.size(); ++i)
        if (kColorParts[g_colorParts[i]].slot == was.slot) g_colorPart = int(i);
}
// The colours of the chosen part; not ready while they're read (paletteTick), a few hundred a frame.
Palette& palette() {
    const uint32_t slot = colorPart().slot;
    Palette& p = g_palettes[slot];
    if (!p.started || p.model != g_car.model) {
        p = Palette{};
        p.model = g_car.model;
        p.started = true;
        p.todo = listed(slot);
        p.listed.insert(p.todo.begin(), p.todo.end());
    }
    if (!p.ready) g_reading = slot;
    return p;
}
bool colorPageShown() {
    const int m = ui::currentMenu();
    return ui::isOpen() && (m == g_colorsPage || m == g_colorGroupPage || m == g_colorFindPage || m == g_customPage);
}
void paletteTick() {
    if (!g_reading) return;
    if (!g_catalogState) readCatalog();
    if (g_catalogState == 1) return;  // the catalog itself is still being read
    Palette& p = g_palettes[g_reading];
    if (p.at == 0 && p.raw.empty())
        if (const auto it = g_bySlot.find(g_reading); it != g_bySlot.end())
            for (uint32_t item : it->second)
                if (!p.listed.count(item)) p.todo.push_back(item);
    for (int k = 0; k < 250 && p.at < p.todo.size(); ++k, ++p.at) {
        const uint32_t item = p.todo[p.at];
        const int32_t rgb = colourOf(item);
        if (rgb < 0) continue;
        carcolor::Color c;
        c.item = item, c.rgb = uint32_t(rgb), c.listed = p.listed.count(item) > 0;
        if (named(item) && !carcolor::numbered(partName(item))) c.own = partName(item);
        p.raw.push_back(std::move(c));
    }
    if (p.at < p.todo.size()) return;
    p.colors = carcolor::tidy(p.raw);
    util::log("colors: %s: %zu parts, %zu with a color, %zu different ones", slotName(g_reading).c_str(), p.todo.size(), p.raw.size(), p.colors.size());
    p.raw.clear(), p.raw.shrink_to_fit(), p.todo.clear(), p.todo.shrink_to_fit();
    p.ready = true;
    g_reading = 0;
    if (colorPageShown()) ui::refresh();
}

uint32_t chip(uint32_t rgb) { return (rgb << 8) | 0xFF; }
std::string colorName(const carcolor::Color& c) { return i18n::tr(c.name) + " " + carcolor::code(c.rgb); }
// What the vehicle has in a slot for real, not what's only shown.
int64_t ownNow(uint32_t slot) { return g_look.on && g_look.shown.part && g_look.shown.slot == slot ? int64_t(keptIn(slot)) : current(slot); }

void paint(const Vehicle& v, uint32_t slot, uint32_t item, bool anyPart, bool original = false);
void keepColor(uint32_t slot, uint32_t item, bool original = false) {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    paint(v, slot, item, !palette().listed.count(item), original);
    if (g_look.on) util::notify(i18n::tr("Fitting %s").c_str(), itemName(item).c_str());
}
void colorRow(ui::Menu& m, uint32_t slot, const carcolor::Color& c) {
    std::string desc = i18n::tr("Enter puts it on the vehicle. In the 3D Vehicle Workshop you see it before that.");
    for (size_t i = 0; i < c.also.size(); ++i) desc += (i ? ", " : " " + i18n::tr("Also called") + " ") + c.also[i];
    m.action(colorName(c), desc, [slot, item = c.item] { keepColor(slot, item); })
        .saveAs(slotEnglish(slot) + ": " + c.name + " " + carcolor::code(c.rgb))  // a favorite never paints another part
        .val([slot, item = c.item, rgb = c.rgb] {
            if (g_look.on && g_look.shown.part && g_look.shown.slot == slot && g_look.shown.item == item) return i18n::tr("Shown: Enter keeps it");
            const int64_t own = ownNow(slot);
            return own == int64_t(item) || (own > 0 && colourOf(uint32_t(own)) == int32_t(rgb)) ? i18n::tr("Fitted") : std::string();
        })
        .swatch([rgb = c.rgb] { return chip(rgb); });
    noteRow(m, {slot, c.item, true, !c.listed, true, 1});
}

// True: there's nothing to show yet, and the page says why.
bool colorsWait(ui::Menu& m) {
    if (!game::exists(car(false).v)) { m.info("Get in a vehicle", "The colors are the ones of the vehicle you're in."); return true; }
    findColorParts();
    if (g_colorParts.empty()) {
        m.info("No colors to change", "This vehicle has no color slots of its own. Paint & Wraps and Advanced have what the game lists for it.");
        return true;
    }
    if (!palette().ready) {
        m.info("Reading the game's colors...", "Once, a moment the first time.", [] {
            const Palette& p = palette();
            return util::fmt("%zu%%", p.todo.empty() ? size_t(0) : p.at * 100 / p.todo.size());
        });
        return true;
    }
    if (palette().colors.empty()) {
        m.info("No colors found", "The game's colors are read from memory: build 1.0.2.1 only.");
        return true;
    }
    return false;
}

void askColor(bool open) {
    ui::textInput(i18n::tr("Color name or code (dark red, #8B1E1E):"), g_colorQuery, [open](const std::string& s) {
        g_colorQuery = util::trim(s);
        if (open && !g_colorQuery.empty()) ui::push(g_colorFindPage);
        else ui::refresh();
    });
}

uint32_t wanted() { return uint32_t(g_rgb[0] & 0xFF) << 16 | uint32_t(g_rgb[1] & 0xFF) << 8 | uint32_t(g_rgb[2] & 0xFF); }
// The game's closest colour to yours; its own part when the vehicle has that colour already.
const carcolor::Color* closest(float* off = nullptr) { return carcolor::nearest(palette().colors, wanted(), off); }
uint32_t closestItem() {
    const carcolor::Color* c = closest();
    if (!c) return 0;
    const int64_t own = ownNow(colorPart().slot);
    return own > 0 && colourOf(uint32_t(own)) == int32_t(c->rgb) ? uint32_t(own) : c->item;
}
void noteCustom() {
    g_customDue = 0.;
    const uint32_t item = closestItem();
    if (!item) return;
    for (int i : g_customRows) g_rowsOf[g_customPage][i] = {colorPart().slot, item, true, !palette().listed.count(item), true, 1};
}
void customChanged() { g_customDue = util::now() + 0.15; }
void keepCustom() {
    noteCustom();
    if (const uint32_t item = closestItem()) keepColor(colorPart().slot, item);
}

void buildCustom(ui::Menu& m) {
    noRows(m);
    g_customRows.clear();
    g_customDue = 0.;
    if (colorsWait(m)) return;
    const auto mine = [&m] { g_customRows.push_back(int(m.items.size()) - 1); };
    m.action("Color Code...", "Type a color code, like #8B1E1E.", [] {
         ui::textInput(i18n::tr("Color code (#8B1E1E):"), carcolor::code(wanted()), [](const std::string& s) {
             uint32_t rgb = 0;
             if (!carcolor::parseCode(s, &rgb)) return util::notify("That's no color code: six characters, 0-9 and A-F, like #8B1E1E");
             g_rgb[0] = int(rgb >> 16 & 0xFF), g_rgb[1] = int(rgb >> 8 & 0xFF), g_rgb[2] = int(rgb & 0xFF);
             noteCustom();
         });
     })
        .val([] { return carcolor::code(wanted()); })
        .swatch([] { return chip(wanted()); });
    mine();
    static const char* const kNames[3] = {"Red", "Green", "Blue"};
    for (int i = 0; i < 3; ++i) {
        m.integer(kNames[i], &g_rgb[i], 0, 255, 5, "%d", "How much of it is in your color. Enter puts the closest color the game has on the vehicle.", customChanged).noSave().onEnter(keepCustom);
        mine();
    }
    m.action("Use This Color", "The game's closest color to yours, on the vehicle. It can't show a color it doesn't have.", keepCustom)
        .val([] { const carcolor::Color* c = closest(); return c ? colorName(*c) : std::string(); })
        .swatch([] { const carcolor::Color* c = closest(); return c ? chip(c->rgb) : 0u; });
    mine();
    m.info("How Close It Is", "Your color against the closest one the game has.", [] {
        float off = 0.f;
        if (!closest(&off)) return std::string();
        return i18n::tr(off <= 0.f ? "The same" : off < 3.f ? "Almost the same" : off < 10.f ? "Close" : "Different: the game has none closer");
    });
    noteCustom();
}

void buildColorGroup(ui::Menu& m) {
    noRows(m);
    m.title = carcolor::groupInfo(g_colorGroup).name;
    if (colorsWait(m)) return;
    for (const carcolor::Color& c : palette().colors)
        if (c.group == g_colorGroup) colorRow(m, colorPart().slot, c);
}

std::string small(const std::string& s) {  // every alphabet's letters, not only A to Z
    std::wstring w = util::toWide(s);
    if (!w.empty()) CharLowerBuffW(w.data(), DWORD(w.size()));
    return util::toUtf8(w);
}
// The colour as the menu calls it in another language: its name, then its group's.
std::string toldName(const carcolor::Color& c) { return small(i18n::tr(c.name) + "\n " + i18n::tr(carcolor::groupInfo(c.group).name)); }

void buildColorFind(ui::Menu& m) {
    noRows(m);
    m.action("Search...", "By name (dark red) or by code (#8B1E1E). A code finds the closest colors too.", [] { askColor(false); })
        .val([] { return g_colorQuery.empty() ? i18n::tr("(type)") : "\"" + g_colorQuery + "\""; });
    if (colorsWait(m)) return;
    uint32_t rgb = 0;
    const std::vector<const carcolor::Color*> found = i18n::language() == "en-US" ? carcolor::search(palette().colors, g_colorQuery)
                                                                                        : carcolor::search(palette().colors, small(g_colorQuery), 40, toldName);
    if (carcolor::parseCode(g_colorQuery, &rgb) && !found.empty()) {
        const bool same = found[0]->rgb == rgb;
        m.info(carcolor::code(rgb), same ? "The game has exactly this color: it's the first one." : "The game doesn't have this one: the closest first.",
               [same] { return i18n::tr(same ? "Found" : "The closest"); })
            .swatch([rgb] { return chip(rgb); });
    } else if (found.empty() && !g_colorQuery.empty()) {
        m.info("Nothing found", "Try a color (blue, dark green, silver) or a code (#1850D0).");
    }
    constexpr size_t kMost = 300;
    for (size_t i = 0; i < found.size() && i < kMost; ++i) colorRow(m, colorPart().slot, *found[i]);
    if (found.size() > kMost) m.info("More", "Search to narrow the list.", [n = found.size() - kMost] { return util::fmt("+%zu", n); });
}

// The finishes the game lists for the vehicle: ours in their order, then other named ones, then the rest.
void buildFinish(ui::Menu& m) {
    noRows(m);
    if (!game::exists(car(false).v)) { m.info("Get in a vehicle", ""); return; }
    findColorParts();
    const uint32_t slot = colorPart().finish;
    m.title = slotName(slot);
    std::vector<std::pair<std::string, uint32_t>> names, rest;
    for (uint32_t item : listed(slot)) (named(item) && !carcolor::numbered(partName(item)) ? names : rest).emplace_back(partName(item), item);
    if (names.empty() && rest.empty()) { m.info("No finishes", "The game lists no finish for this color on this vehicle."); return; }
    const auto place = [](uint32_t item) { const auto it = g_finishOrder.find(item); return it == g_finishOrder.end() ? 1000 : it->second; };
    std::sort(names.begin(), names.end(), [&](const auto& a, const auto& b) {
        const int p = place(a.second), q = place(b.second);
        return p != q ? p < q : a < b;
    });
    static std::set<std::pair<uint64_t, uint32_t>> s_logged;  // what they are, for naming them: once a model
    if (s_logged.insert({g_car.model, slot}).second) {
        util::log("colors: %s: %zu named, %zu not", slotName(slot).c_str(), names.size(), rest.size());
        std::string line;
        int n = 0;
        for (uint32_t item : listed(slot)) {  // a line of the log holds 1024 characters
            line += util::fmt(" %08X=%s", item, named(item) ? partName(item).c_str() : "?");
            if (++n % 15 == 0 || n == int(listed(slot).size())) util::log("colors: finishes:%s", line.c_str()), line.clear();
        }
    }
    std::map<std::string, int> seen;
    for (auto& n : names)
        if (const int k = ++seen[n.first]; k > 1) n.first += util::fmt(" %d", k);
    int number = 0;
    for (auto& r : rest) r.first = rest.size() == 1 ? i18n::tr("Special Finish") : util::fmt(i18n::tr("Special Finish %d").c_str(), ++number);
    // Only for a vehicle that came without one: the game takes the colour off with the finish.
    const Stock* before = stockOf(g_car.v, false);
    const auto had = before ? before->items.find(slot) : std::map<uint32_t, uint32_t>::const_iterator{};
    if (before && had != before->items.end() ? had->second == 0 : ownNow(slot) == 0) {
        m.action("No Finish", "As the vehicle came. The game takes the color off with it.", [slot] {
             const Vehicle v = needCar();
             if (v.valid()) paint(v, slot, 0, false);
         })
            .val([slot] { return ownNow(slot) == 0 ? i18n::tr("Fitted") : std::string(); });
        noteRow(m, {slot});
    }
    std::string original;
    const uint32_t own = before && had != before->items.end() ? had->second : uint32_t(std::max<int64_t>(ownNow(slot), 0));  // always there: see Original Color
    if (own) original = itemName(own);
    for (const auto& list : {names, rest})
        for (const auto& n : list)
            if (own == n.second) original = n.first;
    if (own) {
        m.action("Original Finish", "What the vehicle had before Kerosene changed it.", [slot, own] {
             const Vehicle v = needCar();
             if (v.valid()) paint(v, slot, own, true);
         })
            .val([original] { return original; });
        noteRow(m, {slot, own, true, true, true, 1});
    }
    names.insert(names.end(), rest.begin(), rest.end());
    for (const auto& n : names) {
        const uint32_t item = n.second;
        m.action(n.first, "How the paint shines. A Flip changes its color with the angle you look from.", [slot, item] {
             const Vehicle v = needCar();
             if (v.valid()) paint(v, slot, item, false);
         })
            .val([slot, item] {
                if (g_look.on && g_look.shown.part && g_look.shown.slot == slot && g_look.shown.item == item) return i18n::tr("Shown: Enter keeps it");
                return ownNow(slot) == int64_t(item) ? i18n::tr("Fitted") : std::string();
            })
            .saveAs(slotEnglish(slot) + ": " + n.first);
        noteRow(m, {slot, item, true, false, true, 1});
    }
}

void buildColors(ui::Menu& m) {
    noRows(m);
    if (!game::exists(car(false).v)) { colorsWait(m); return; }
    findColorParts();
    if (!g_colorParts.empty()) {
        std::vector<std::string> names;
        for (int i : g_colorParts) names.emplace_back(kColorParts[i].name);
        const int which = g_colorParts[size_t(g_colorPart)];
        m.list("Color to Change", &g_colorPart, names, kColorCovers[which], [] { ui::refresh(); }).noSave();
        noteRow(m, {colorPart().slot});
        if (which) m.info("Shows Only on Some Vehicles", kColorCovers[which]);
    }
    if (colorsWait(m)) return;
    const uint32_t slot = colorPart().slot;
    m.info("Color Now", "What the vehicle has.", [slot] {
         const int64_t own = ownNow(slot);
         return own > 0 ? itemName(uint32_t(own)) : own == 0 ? i18n::tr("None") : std::string();
     })
        .swatch([slot] {
            const int64_t own = ownNow(slot);
            const int32_t c = own > 0 ? colourOf(uint32_t(own)) : -1;
            return c < 0 ? 0u : chip(uint32_t(c));
        });
    {   // always there, so the rows under it never move while you look
        const Stock* s = stockOf(g_car.v, false);
        const auto it = s ? s->items.find(slot) : std::map<uint32_t, uint32_t>::const_iterator{};
        const int64_t came = s && it != s->items.end() ? int64_t(it->second) : ownNow(slot);
        if (came >= 0) {
            const uint32_t own = uint32_t(came);
            m.action("Original Color", "What the vehicle had before Kerosene changed it.", [slot, own] { keepColor(slot, own, true); })
                .val([own] { return itemName(own); });
            noteRow(m, {slot, own, own != 0, true, own != 0, 2});
        }
    }
    m.action("Search...", "By name (dark red) or by code (#8B1E1E). A code finds the closest colors too.", [] { askColor(true); });
    m.link("Custom Color", g_customPage, "Mix a color or type its code. The vehicle gets the closest one the game has.", [slot] {
        const int64_t own = ownNow(slot);
        const int32_t c = own > 0 ? colourOf(uint32_t(own)) : -1;
        if (c >= 0) g_rgb[0] = c >> 16 & 0xFF, g_rgb[1] = c >> 8 & 0xFF, g_rgb[2] = c & 0xFF;
    });
    m.link("Finish", g_finishPage, "How the paint shines (metallic, matte...), apart from the color. Gold Leaf and carbon cover the color.");
    size_t count[carcolor::kGroups] = {};
    for (const carcolor::Color& c : palette().colors) ++count[c.group];
    for (int g = 0; g < carcolor::kGroups; ++g)
        if (count[g])
            m.link(carcolor::groupInfo(g).name, g_colorGroupPage, "From light to dark.", [g] { g_colorGroup = g; })
                .val([n = count[g]] { return countText(n); })
                .swatch([g] { return chip(carcolor::groupInfo(g).chip); });
}

void buildRoot(ui::Menu& m) {
    load();
    const Car& c = car(true);
    if (!game::exists(c.v)) {
        m.info("Get in a vehicle", "The Mod Shop changes the vehicle you're in: get in one to see its slots and "
               "parts.");
        return;
    }
    if (g_missing)
        m.info("vehicle_parts.txt is missing", "Copy Kerosene's whole data folder into mods\\Kerosene (not only "
               "Kerosene.asi). Without it the Mod Shop can't name or group parts.");
    m.info(carName(), c.readable ? util::fmt(i18n::tr("%zu slots read from the game.").c_str(), c.slots.size())
                                 : i18n::tr("The parts list is read from the game: build 1.0.2.1 only."));
    m.action("Full Upgrade", "The best engine, brakes, gearbox, suspension and intake the game lists for this "
             "vehicle. Its looks stay the same.", [] { fullUpgrade(); })
        .action("Back to Stock", "Puts back every part Kerosene changed on this vehicle (the last six vehicles you changed).",
                [] { backToStock(); })
        .action("Random Look", "A random part in every body, rim, tire, livery and light slot. Press again for "
                "another; Back to Stock undoes it.", [] { randomLook(); })
        .link("Vehicle Armour", g_armour, "The game's own bulletproof parts: glass, tyres and body armour (it also covers the "
              "engine), on any vehicle.")
        .markNew("0.14.5");  // D-E-N-U's #262 (#240): beside Random Look and Back to Stock, which also act on the whole car
    groupRows(m);
}
}  // namespace

void groupRows(ui::Menu& m) {
    const Car& c = car(false);
    m.link("Colors", g_colorsPage, "Every color in one place: by group, by name or code, or one of your own. And how the paint shines.");
    for (int g = 0; g < kGroupCount; ++g) {
        size_t n = 0;
        for (uint32_t s : c.slots) n += groupOf(s) == g ? 1 : 0;
        if (!n && !g_everything) continue;
        if (g == kWheels) {
            m.link(kGroups[g], g_wheels, "Rims, tires, wheel size, width, camber, ride height, tire grip, brakes and "
                   "more; Bulletproof Tires.")
                .val([n] { return countText(n); });
            continue;
        }
        m.link(kGroups[g], g_groupPage, kGroupAbout[g], [g] { g_group = g; })
            .val([n] { return countText(n); });
    }
    m.toggle("Show Every Slot", &g_everything, "Also the slots this vehicle doesn't list, so any part can go on any "
             "car. These skip the shop's check, so some may not show.", [] { ui::refresh(); })
        .exp();
}

// ---- shared ---------------------------------------------------------------------------------------------------------
std::string slotName(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    return it == g_slotIndex.end() ? util::fmt(i18n::tr("Other (%04X)").c_str(), slot >> 16) : i18n::tr(g_slots[it->second].name);
}

std::string partName(uint32_t item) {
    load();
    const auto it = g_parts.find(item);
    return it == g_parts.end() ? util::fmt(i18n::tr("Part %08X").c_str(), item) : units::part(it->second);
}

// Spawn by Hash (0.12.0): a part by its item hash. The slot is the game's own answer (kItemSlot), so any part works,
// named or not; 0 when the game says it's no mod part (or the native is missing off build 1.0.2.1).
uint32_t slotOf(uint32_t item) {
    if (!item || !game::nativeOk(kItemSlot)) return 0;
    return vh::invoke<uint32_t>(kItemSlot, uint64_t(item));
}
bool named(uint32_t item) {
    load();
    return g_parts.count(item) > 0;
}
int fitByHash(uint32_t item) {
    const uint32_t slot = slotOf(item);
    if (!slot) return 0;
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return -1;
    fit(v, slot, item, true);  // the game's own add first: a part this car's kit doesn't list goes on too
    return 1;
}
std::vector<std::pair<uint32_t, std::string>> findParts(const std::string& text, size_t most) {
    load();
    std::vector<std::pair<uint32_t, std::string>> out;
    std::vector<std::string> words;
    for (const std::string& w : util::split(util::lower(util::trim(text)), ' ')) if (!w.empty()) words.push_back(w);
    if (words.empty()) return out;
    for (const auto& [item, name] : g_parts) {
        const std::string l = util::lower(name);
        bool all = true;
        for (const std::string& w : words) if (l.find(w) == std::string::npos) { all = false; break; }
        if (all) out.emplace_back(item, name);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    if (out.size() > most) out.resize(most);
    return out;
}

const std::vector<Kit> kNoKits;
const std::vector<Kit>& kitsOf(const std::string& model) {
    load();
    const auto it = g_kits.find(util::lower(model));
    return it == g_kits.end() ? kNoKits : it->second;
}

std::vector<uint32_t> knownSlots() {
    load();
    std::vector<uint32_t> out;
    for (const SlotInfo& s : g_slots) out.push_back(s.hash);
    return out;
}

// 0.14.2 (#363): an empty or unknown read is checked against the car's whole part list (ViceHook's getVehicleParts):
// a part the fit native refuses reads 00000000 in its slot and is still on the car.
int64_t readSlot(const Vehicle& v, uint32_t slot) {
    uint32_t item = 0;
    int64_t got = -1;
    if (const vmods::Info* in = infoOf(v))
        if (vmods::slot(*in, slot, &item)) got = item;
    if (got < 0 && game::nativeOk(kGetSlot)) {
        const uint32_t r = vh::invoke<uint32_t>(kGetSlot, v, uint64_t(slot));
        got = r == slot ? -1 : int64_t(r);
    }
    if (got <= 0 && apiParts())
        if (const uint32_t listedPart = listedOnCar(v, slot)) return listedPart;
    return got;
}

void forgetCar() {
    ++g_rides;
    g_info = InfoCache{};
    forgetNowParts();
    if (g_look.on || g_look.settle > 0. || g_look.check > 0.) g_look.shown = g_look.dropped = Row{}, g_look.check = 0., g_look.settle = util::now() + 0.6;  // that's how it is now
}

void beginBatch(const std::string& what) { g_batches.push_back({g_openBatch = g_nextBatch++, what, 0, 0, 0}); }
void endBatch() {
    for (size_t i = 0; i < g_batches.size(); ++i)
        if (g_batches[i].id == g_openBatch && g_batches[i].total == 0) g_batches.erase(g_batches.begin() + long(i));
    g_openBatch = 0;
}

void fit(const Vehicle& v, uint32_t slot, uint32_t item, bool anyPart) {
    if (!game::exists(v)) return;
    if (const int i = paintIndex(slot); !g_paintFit && !g_openBatch && item && i >= 0 && slot == kColorParts[i].finish) return paint(v, slot, item, anyPart);  // from any page; a saved vehicle sets each slot itself
    if ((g_look.on || g_look.settle > 0. || g_look.check > 0.) && !g_look.fitting && v == g_look.v) {  // one you chose: what the workshop shows of another slot goes first
        if (g_look.shown.part && g_look.shown.slot != slot) lookDrop();
        g_look.shown = Row{};
        if (g_look.dropped.slot == slot || (paintIndex(slot) >= 0 && paintIndex(slot) == paintIndex(g_look.dropped.slot))) g_look.dropped = Row{};
        g_look.check = 0.;
        g_look.settle = util::now() + 0.6;
    }
    const int64_t cur = readSlot(v, slot);
    for (StockCheck& c : g_stockChecks)  // Back to Stock's tries never go over a newer choice, also when that's how the slot is now
        if (c.v == v) c.want.on.erase(std::remove_if(c.want.on.begin(), c.want.on.end(), [slot](uint32_t id) { return partSlot(id) == slot; }), c.want.on.end());
    if (cur == int64_t(item)) return;
    noteRide(slot);
    rememberStock(v, slot, cur);
    bool added = false;
    const char* how = "removed";
    if (apiParts()) {
        // 0.14.2 (#363): ViceHook's add replaces the part in its slot and takes the ones the fit native refuses, so
        // nothing is taken off first (a part that didn't go on left the slot empty) and nothing piles up.
        if (item) {
            added = api().add(v, item) != FALSE;
            how = added ? "ViceHook's add" : "fit native";
            if (!added) nativeFit(v, item);
        } else if (cur > 0 && !api().remove(v, uint32_t(cur))) {
            nativeRemove(v, uint32_t(cur));
        }
        forgetNowParts();
    } else {
        if (cur > 0) nativeRemove(v, uint32_t(cur));
        if (item) {
            if (anyPart) added = gameAdd(v, item);
            if (!added) nativeFit(v, item);
            how = added ? "the game's add" : "fit native";
        }
    }
    util::log("mod shop: %s %s: %08llX -> %08X (%s)", slotName(slot).c_str(), item ? partName(item).c_str() : "off",
              (unsigned long long)(cur < 0 ? 0 : cur), item, how);
    // A newer part for the same slot replaces the one still waiting for its check (quick presses on a slot page).
    for (size_t i = 0; i < g_pending.size();) {
        if (g_pending[i].v == v && g_pending[i].slot == slot && !g_pending[i].batch) g_pending.erase(g_pending.begin() + long(i));
        else ++i;
    }
    g_pending.push_back({v, slot, item, util::now() + 0.4, added || !item, g_openBatch, g_paintFit ? 2 : 0, g_quietFit});
    for (Batch& b : g_batches) if (b.id == g_openBatch) ++b.total;
    if (g_cur.v == v && g_cur.slot == slot) g_cur.at = 0;  // the page reads it again
}

// ---- the Colors pages: a colour, its sheen and its finish together ----------------------------------------
namespace {
// The paint each of the last six cars had, for when a finish that takes it off goes again.
struct Worn { Vehicle v; uint32_t color[3] = {}, sheen[3] = {}, finish[3] = {}; };
std::vector<Worn> g_worn;
Worn& wornBy(const Vehicle& v) {
    for (Worn& w : g_worn)
        if (w.v == v) return w;
    if (g_worn.size() >= 6) g_worn.erase(g_worn.begin());
    g_worn.push_back(Worn{});
    g_worn.back().v = v;
    return g_worn.back();
}
uint32_t inSlot(const Vehicle& v, uint32_t slot) { return uint32_t(std::max<int64_t>(readSlot(v, slot), 0)); }
// What's in a slot for real, not what's only shown.
uint32_t realIn(const Vehicle& v, uint32_t slot) {
    return v == g_look.v && ((g_look.on && g_look.shown.part) || g_look.check > 0.) ? keptIn(slot) : inSlot(v, slot);
}
bool takesSlot(const Vehicle& v, uint32_t slot) {
    return g_car.v != v || !g_car.readable || hasSlot(slot) || inSlot(v, slot);
}
// The sheen of a colour part; of one that isn't on the list, the closest colour's. 0: its colour can't be read.
uint32_t sheenOf(int i, uint32_t color) {
    for (const ColorSheen& c : kColorSheens)
        if (c.color[i] == color) return c.sheen[i];
    const int32_t rgb = colourOf(color);
    if (rgb < 0) return 0;
    const auto off = [rgb](const ColorSheen& c) {
        int d = 0;
        for (int s : {0, 8, 16}) { const int x = int(c.rgb >> s & 0xFF) - (rgb >> s & 0xFF); d += x * x; }
        return d;
    };
    return std::min_element(std::begin(kColorSheens), std::end(kColorSheens),
                            [&](const ColorSheen& a, const ColorSheen& b) { return off(a) < off(b); })->sheen[i];
}
// A colour or a finish of the Colors pages. A colour brings its sheen, and a finish that takes a colour when there's none; a
// finish brings back the colour and sheen that Gold Leaf or carbon took off. original: with the sheen the car came with.
void paint(const Vehicle& v, uint32_t slot, uint32_t item, bool anyPart, bool original) {
    const int i = paintIndex(slot);
    if (i < 0) return fit(v, slot, item, anyPart);
    if (!game::exists(v)) return;
    const ColorPart& p = kColorParts[i];
    if (!g_look.fitting && g_look.shown.part && paintIndex(g_look.shown.slot) != i && v == g_look.v) lookDrop();
    Worn& w = wornBy(v);
    uint32_t color = realIn(v, p.slot), sheen = realIn(v, p.sheen);
    const uint32_t finish = realIn(v, p.finish);
    snapStock(v);
    if (const Stock* s = stockOf(v, true); !color && !w.color[i] && !s->items.count(p.slot))  // gold from another page took them off
        for (uint32_t id : s->parts) {
            if (id && id != p.slot && partSlot(id) == p.slot) color = id;
            if (id && id != p.sheen && partSlot(id) == p.sheen && !sheen) sheen = id;
        }
    if (color) w.color[i] = color, w.sheen[i] = sheen;
    if (finish && !coverFinish(finish)) w.finish[i] = finish;
    // All three as they were before the first change: a finish can take the other two off.
    for (const auto& [s, part] : {std::pair{p.slot, color}, std::pair{p.sheen, sheen}, std::pair{p.finish, finish}}) {
        rememberStock(v, s, part || readSlot(v, s) >= 0 ? int64_t(part) : -1);  // -1: it can't be read
        forgetPending(v, s);
    }
    // Chosen: what's shown of this paint isn't put back first, it's made into the one chosen.
    if (!g_look.fitting && v == g_look.v)
        for (Row* r : {&g_look.shown, &g_look.dropped})
            if (r->part && paintIndex(r->slot) == i) *r = Row{};
    g_paintFit = true;
    const auto along = [&](uint32_t s, uint32_t part) {
        g_quietFit = true;
        fit(v, s, part, true);
        g_quietFit = false;
    };
    // Each slot once: two finishes put in one slot in the same frame both stay on, and after Gold Leaf or carbon the car then
    // takes no colour any more, not even with those off again (seen in the game, 2026-12-25).
    if (slot == p.finish) {
        fit(v, slot, item, anyPart);
        if (item && !coverFinish(item)) {
            const uint32_t c = w.color[i], s = !c ? 0 : w.sheen[i] ? w.sheen[i] : sheenOf(i, c);
            if (inSlot(v, p.slot) != c) along(p.slot, c);
            if ((s || !c) && takesSlot(v, p.sheen)) along(p.sheen, s);
        }
    } else {
        const uint32_t f = !item || (finish && !coverFinish(finish)) ? finish : w.finish[i] ? w.finish[i] : kGloss[i];
        if ((f || !item) && takesSlot(v, p.finish)) along(p.finish, f);
        fit(v, slot, item, anyPart);
        const auto& came = stockOf(v, true)->items;
        const auto own = came.find(p.sheen);
        const bool asItCame = original && own != came.end();
        const uint32_t s = !item ? 0 : asItCame ? own->second : sheenOf(i, item);
        if ((s || asItCame || !item) && takesSlot(v, p.sheen)) along(p.sheen, s);
    }
    g_paintFit = false;
}
}  // namespace

bool rowAt(int menu, int index, Row* out) {
    const auto p = g_rowsOf.find(menu);
    if (menu < 0 || p == g_rowsOf.end()) return false;
    const auto r = p->second.find(index);
    if (r == p->second.end()) return false;
    *out = r->second;
    return true;
}
bool finishSlot(uint32_t slot) { const int i = paintIndex(slot); return i >= 0 && kColorParts[i].finish == slot; }
std::string statText(int stat, float own, float now) {
    const bool imp = units::imperial();
    if (stat == carstats::Speed) return units::change(own, now, imp ? 2.2369363 : 3.6, imp ? "mph" : "km/h");
    if (stat == carstats::Weight) return units::change(own, now, imp ? 2.2046226 : 1., imp ? "lb" : "kg");
    if (own != now) return statText(stat, own, own) + " > " + statText(stat, now, now);
    const float v = now;
    switch (stat) {
        case carstats::Steering: return util::fmt("%.0f\xC2\xB0", v * 57.2957795f);
        case carstats::Gears: return util::fmt("%.0f", v);
        default: return util::fmt("%.2f", v);
    }
}
bool statsPage(int menu) {
    if (menu < 0) return false;
    if (menu == g_groupPage) return g_group == 0;
    if (menu == g_wheels || menu == g_statsPage) return true;
    return (menu == g_slotPage || menu == g_moreParts || menu == g_everyPart) && (groupOf(g_slot) == 0 || groupOf(g_slot) == kWheels);
}
const carstats::Stats& stats(const Vehicle& v) { return statsOf(v); }
bool lookShown() { return g_look.on && g_look.shown.part; }
bool wheelSlot(uint32_t slot) { return groupOf(slot) == kWheels; }
int rideChanges() { return g_rides; }
std::string slotEnglish(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    return it == g_slotIndex.end() ? std::string() : g_slots[it->second].name;
}
bool lookSupported() { return apiParts(); }
void lookBegin(const Vehicle& v) {
    if (g_look.on) lookEnd();
    if (g_look.settle > 0. && g_look.v == v && game::exists(v)) {  // left a moment ago: what you chose is still being read
        g_look.on = true;
        return;
    }
    if (g_look.check > 0. && g_look.v == v && game::exists(v)) {  // or what was put back is still to be looked at: its list, not the car's
        g_look.on = true;
        return;
    }
    const Vehicle was = g_look.firstCar;
    std::vector<uint32_t> first = std::move(g_look.first);
    g_look = Look{};
    if (!apiParts() || !allParts(v, &g_look.kept) || g_look.kept.empty()) return;
    g_look.on = true;
    g_look.v = g_look.firstCar = v;
    g_look.first = was == v && !first.empty() ? std::move(first) : g_look.kept;
    util::log("workshop: %zu parts on the vehicle", g_look.kept.size());
}
bool g_lookRepaired = false;  // lookTick put parts back in this frame: nothing new is shown in it
void lookShow(const Row& r) {
    if (g_lookRepaired) return;
    if (!g_look.on || g_look.settle > 0. || !game::exists(g_look.v)) return;
    if (g_look.shown.part && g_look.shown.slot == r.slot && g_look.shown.item == r.item && g_look.shown.paint == r.paint) return;
    if (!g_look.shown.part && g_look.check <= 0.) {  // nothing is shown: what it has is its own, whoever put it there
        std::vector<uint32_t> n;
        if (allParts(g_look.v, &n) && !n.empty()) g_look.kept = n;
    }
    const uint32_t own = keptIn(r.slot);
    // Not the wheels' position part, and no rims on a car that has none of its own listed: those couldn't be taken off again.
    if (!r.part || !r.live || r.item == own || r.slot == kWheelsSlot || (r.slot == kRimsSlot && !own)) return lookDrop();
    const int i = paintIndex(r.slot);
    const bool asPaint = i >= 0 && (r.paint || r.slot == kColorParts[i].finish);
    if (g_look.shown.part && g_look.shown.slot != r.slot && !(asPaint && paintIndex(g_look.shown.slot) == i)) lookDrop();
    g_look.fitting = true;
    if (asPaint) paint(g_look.v, r.slot, r.item, r.any, r.paint == 2);
    else fit(g_look.v, r.slot, r.item, r.any);
    g_look.fitting = false;
    g_look.shown = r;
}
void lookDrop() {
    if (!g_look.shown.part) return;
    const Row was = g_look.shown;
    g_look.shown = Row{};
    g_look.dropped = was, g_look.again = 0;
    if (!game::exists(g_look.v)) return;
    if (const int i = paintIndex(was.slot); i >= 0)
        for (uint32_t s : {kColorParts[i].slot, kColorParts[i].sheen, kColorParts[i].finish}) forgetPending(g_look.v, s);
    forgetPending(g_look.v, was.slot);
    noteRide(was.slot);
    // Its own part first, whatever the list says: the list can be a moment behind.
    if (const uint32_t own = keptIn(was.slot)) api().add(g_look.v, own);
    else api().remove(g_look.v, was.item);
    putBack(g_look.kept);
    g_cur.at = 0;
    g_look.check = util::now() + 0.5;
    g_look.tries = 0;
}
void lookOriginal() {
    if (!g_look.on || !game::exists(g_look.v)) return;
    g_look.shown = g_look.dropped = Row{};
    forgetPending(g_look.v);
    g_stockChecks.erase(std::remove_if(g_stockChecks.begin(), g_stockChecks.end(), [](const StockCheck& c) { return c.v == g_look.v; }), g_stockChecks.end());
    g_look.kept = g_look.first;
    g_look.settle = 0.;
    const int n = putBack(g_look.kept);
    if (n) ++g_rides;
    g_cur.at = 0;
    g_look.check = util::now() + 0.5;
    g_look.tries = 0;
    util::log("workshop: the parts it came with: %d changes", n);
    util::notify(n ? "The vehicle has the parts it came with" : "Nothing to put back");
}
void lookHold(const Vehicle& v) {
    forgetPending(v);  // an older choice still tried again would go over the new parts
    g_stockChecks.erase(std::remove_if(g_stockChecks.begin(), g_stockChecks.end(), [&v](const StockCheck& c) { return c.v == v; }), g_stockChecks.end());
    if (v != g_look.v) return;
    if (!g_look.on && g_look.settle <= 0. && g_look.check <= 0.) return;  // check: what was put back would be again, over the new parts
    lookDrop();
    g_look.dropped = Row{};
    g_look.check = 0.;
    g_look.settle = util::now() + 3.0;
}
void lookEnd() {
    if (!g_look.on) return;
    lookDrop();
    g_look.on = false;  // the check of what was put back still runs
}
void lookTick(double now) {
    g_lookRepaired = false;
    if (!g_look.on && g_look.check <= 0. && g_look.settle <= 0.) return;
    if (!game::exists(g_look.v)) {
        g_look.on = false;
        g_look.shown = Row{};
        g_look.check = g_look.settle = 0.;
        return;
    }
    if (g_look.settle > 0. && now >= g_look.settle && !busyWith(g_look.v)) {
        std::vector<uint32_t> n;
        forgetNowParts();
        const bool read = allParts(g_look.v, &n) && !n.empty();
        // A part only shown just before you chose another: off again before the list counts as the car's own.
        const Row d = g_look.dropped;
        if (read && d.part && keptIn(d.slot) != d.item && std::find(n.begin(), n.end(), d.item) != n.end()) {
            if (++g_look.again <= 3) {
                if (const uint32_t own = keptIn(d.slot)) api().add(g_look.v, own);
                else api().remove(g_look.v, d.item);
                forgetNowParts();
                g_cur.at = 0;
                g_look.settle = now + 0.4;
                return;
            }
            util::notify("The game kept a part it was only shown: Mod Shop > Back to Stock puts the vehicle back");
        }
        if (const int i = paintIndex(d.slot); read && d.part && i >= 0 && coverFinish(d.item)) {  // the colour gold took off, not back yet
            int missing = 0;
            for (uint32_t s : {kColorParts[i].slot, kColorParts[i].sheen})
                if (const uint32_t own = keptIn(s); own && std::none_of(n.begin(), n.end(), [s](uint32_t id) { return partSlot(id) == s; })) api().add(g_look.v, own), ++missing;
            if (missing && ++g_look.again <= 3) {
                forgetNowParts();
                g_cur.at = 0;
                g_look.settle = now + 0.4;
                return;
            }
        }
        g_look.dropped = Row{};
        if (read) g_look.kept = n;
        g_look.settle = 0.;
    }
    if (g_look.check <= 0. || now < g_look.check || g_look.shown.part || g_look.settle > 0.) return;
    g_look.check = 0.;
    std::vector<uint32_t> n;
    if (!allParts(g_look.v, &n)) return;
    const vshop_stock::Back b = vshop_stock::back(n, g_look.kept);
    if (b.on.empty() && b.off.empty()) {
        g_look.dropped = Row{};
        return;
    }
    for (uint32_t id : b.on) util::log("workshop: %s (%08X) isn't back on", partName(id).c_str(), id);
    for (uint32_t id : b.off) util::log("workshop: %s (%08X) is still on", partName(id).c_str(), id);
    if (++g_look.tries >= 3) return util::notify("The game kept a part it was only shown: Mod Shop > Back to Stock puts the vehicle back");
    putBack(g_look.kept);
    g_lookRepaired = true;
    g_cur.at = 0;
    g_look.check = now + 0.5;
}

int buildMenu() {
    if (g_root >= 0) return g_root;
    g_root = ui::create("Mod Shop", "vehicle_shop");
    g_groupPage = ui::create("Mod Shop", "vehicle_shop");
    g_slotPage = ui::create("Slot", "vehicle_shop");
    g_moreParts = ui::create("Parts for This Vehicle", "vehicle_shop");
    g_everyPart = ui::create("Every Part in the Game", "vehicle_shop");
    g_standoutPage = ui::create("Standout Liveries", "vehicle_shop");
    g_wheels = ui::create("Wheels & Tires", "vehicle_wheels");
    g_statsPage = ui::create("Vehicle Stats", "vehicle_shop");
    ui::get(g_statsPage).remember = false;
    ui::get(g_statsPage).rebuild = buildStats;
    // 0.14.5 (#262): "Vehicle Armour", not "Armour", which other languages translate as the body armour a player wears
    g_armour = ui::create("Vehicle Armour", "vehicle_shop");
    ui::get(g_armour).rebuild = buildArmour;
    for (int id : {g_root, g_groupPage, g_slotPage, g_moreParts, g_everyPart, g_standoutPage}) ui::get(id).remember = false;
    ui::get(g_wheels).rememberAs = "vehicle_shop";
    ui::get(g_root).rebuild = buildRoot;
    ui::get(g_groupPage).rebuild = buildGroup;
    ui::get(g_slotPage).rebuild = buildSlot;
    ui::get(g_moreParts).rebuild = buildMoreParts;
    ui::get(g_everyPart).rebuild = buildEveryPart;
    ui::get(g_standoutPage).rebuild = buildStandoutLiveries;
    ui::get(g_wheels).rebuild = buildWheels;
    g_colorsPage = ui::create("Colors", "vehicle_shop");
    g_colorGroupPage = ui::create("Colors", "vehicle_shop");
    g_colorFindPage = ui::create("Search Colors", "vehicle_shop");
    g_customPage = ui::create("Custom Color", "vehicle_shop");
    g_finishPage = ui::create("Finish", "vehicle_shop");
    for (int id : {g_colorsPage, g_colorGroupPage, g_colorFindPage, g_customPage, g_finishPage}) ui::get(id).remember = false, ui::get(id).noSearch = true;
    ui::get(g_colorsPage).rebuild = buildColors;
    ui::get(g_colorGroupPage).rebuild = buildColorGroup;
    ui::get(g_colorFindPage).rebuild = buildColorFind;
    ui::get(g_customPage).rebuild = buildCustom;
    ui::get(g_finishPage).rebuild = buildFinish;
    return g_root;
}

int wheelsMenu() {
    buildMenu();
    return g_wheels;
}

void tick(double now) {
    settleRide(now);
    if (g_catalogState == 1) {  // the catalog by the game's slot native, a thousand a frame
        for (int k = 0; k < 1000 && g_classifyAt < g_catalog.size(); ++k, ++g_classifyAt) {
            const uint32_t h = g_catalog[g_classifyAt].hash;
            const uint32_t s = vh::invoke<uint32_t>(kItemSlot, uint64_t(h));
            if (s && s != h) g_bySlot[s].push_back(h);
        }
        if (g_classifyAt >= g_catalog.size()) {
            g_catalogState = 2;
            util::log("mod shop: catalog read by the slot native: %zu slots", g_bySlot.size());
            if (ui::isOpen() && ui::currentMenu() == g_everyPart) ui::refresh();
        }
    }
    paletteTick();
    if (g_customDue > 0. && now >= g_customDue && ui::currentMenu() == g_customPage) noteCustom();
    bool reread = false;  // the car's part list read again once a frame for the checks due (it changed since)
    for (size_t i = 0; i < g_pending.size();) {
        Pending& p = g_pending[i];
        if (now < p.at) { ++i; continue; }
        if (!reread) { reread = true; forgetNowParts(); }
        if (!game::exists(p.v)) {
            finish(p.batch, false);
            g_pending.erase(g_pending.begin() + long(i));
            continue;
        }
        const int64_t got = readSlot(p.v, p.slot);
        const bool took = p.item ? got == int64_t(p.item) || onCar(p.v, p.item) : got <= 0;
        // The native refused it: the game's add, once. Not with ViceHook's part calls (their add already ran), nor in
        // Random Look (that add puts the part on beside the one there: quick presses piled tires and lift kits up).
        if (!took && p.item && !p.added && !apiParts() && !batchNoForce(p.batch) && gameAdd(p.v, p.item)) {
            util::log("mod shop: %s: %08X wasn't taken by the fit native (the slot holds %08llX): the game's add instead",
                      slotName(p.slot).c_str(), p.item, (unsigned long long)got);
            p.added = true;
            p.at = now + 0.4;
            ++i;
            continue;
        }
        if (!took && p.item && p.again > 0 && apiParts()) {  // the paint: put on in the frame its finish changed in, so once more
            --p.again;
            api().add(p.v, p.item);
            forgetNowParts();
            p.at = now + 0.4;
            ++i;
            continue;
        }
        if (!took) {
            util::log("mod shop: %s: %s (%08X) didn't show in its slot (it holds %08llX)", slotName(p.slot).c_str(),
                      partName(p.item).c_str(), p.item, (unsigned long long)got);
            if (!p.batch && !p.quiet && !g_saidRefused) {
                g_saidRefused = true;  // once a session: the log has every one
                util::notify("The game didn't take %s on this vehicle (some parts and vehicles can't be changed)", partName(p.item).c_str());
            }
        }
        finish(p.batch, took);
        g_pending.erase(g_pending.begin() + long(i));
        if (ui::isOpen()) g_cur.at = 0;
    }
    for (size_t i = 0; i < g_stockChecks.size();) {
        const StockCheck c = g_stockChecks[i];
        if (now < c.at) { ++i; continue; }
        g_stockChecks.erase(g_stockChecks.begin() + long(i));
        forgetNowParts();
        const NowParts& n = nowParts(c.v);
        if (!n.ok) continue;
        auto has = [&n](uint32_t id) { return std::find(n.ids.begin(), n.ids.end(), id) != n.ids.end(); };
        int stillOn = 0, stillOff = 0;
        if (c.again > 0 && apiParts() && std::any_of(c.want.on.begin(), c.want.on.end(), [&](uint32_t id) { return !has(id); })) {
            for (uint32_t id : c.want.on)  // the finishes are first on it: a colour may need its finish on for a frame
                if (!has(id)) api().add(c.v, id);
            forgetNowParts();
            g_stockChecks.push_back({c.v, now + 0.4, c.want, c.again - 1});
            continue;
        }
        for (uint32_t id : c.want.off)
            if (has(id)) { ++stillOn; util::log("mod shop: Back to Stock: %s (%08X) is still on", partName(id).c_str(), id); }
        for (uint32_t id : c.want.on)
            if (!has(id)) { ++stillOff; util::log("mod shop: Back to Stock: %s (%08X) didn't go back on", partName(id).c_str(), id); }
        const int total = int(c.want.off.size() + c.want.on.size());
        util::log("mod shop: Back to Stock: %d of %d changes in place", total - stillOn - stillOff, total);
        util::notify(i18n::tr("Back to Stock: %d of %d parts back as they were").c_str(), total - stillOn - stillOff, total);
        if (ui::isOpen()) g_cur.at = 0;
    }
    // Bulletproof Tires, on whatever you drive (twice a second).
    static double s_next = 0;
    if (g_bulletproof && now >= s_next) {
        s_next = now + 0.5;
        const Vehicle v = game::vehicle();
        if (game::exists(v)) VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, FALSE);
    }
}

}  // namespace vshop
