// Run the inventory/draw handoff with a menu that blocks equip until it closes.
// No game, script fiber or inventory mutation outside this process.
#include <cstdint>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
constexpr bool TRUE = true, FALSE = false;
#endif

static int failures;
#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL %d: %s\n", __LINE__, #expr); ++failures; } } while (0)
constexpr uint32_t kUnarmed = 1, original = 2, target = 3, other = 4;
struct Handle {
    uint64_t a = 0, b = 0;
    bool valid() const { return a || b; }
    bool operator==(Handle h) const { return a == h.a && b == h.b; }
    bool operator!=(Handle h) const { return !(*this == h); }
};
using Ped = Handle;
using Entity = Handle;
struct CatVariant { uint32_t base, mod, slot; const char* name; };
constexpr CatVariant variant{target, 5, 6, "test"};
const CatVariant* findVariant(uint32_t id) { return id == variant.mod ? &variant : nullptr; }
namespace cards { std::string itemName(uint32_t, std::string name) { return name; } }
namespace i18n { std::string nameHash(const char*, uint32_t, const char* name) { return name; } }
struct State {
    Ped player{1};
    bool menu = true, shooting = false, block = false, visible = true, validPart = true;
    bool rejectPost = false, preferOther = false;
    int visibilityWrites = 0;
    uint32_t selected = original;
    uint64_t copyId = 10, model = 100;
    int fits = 0, draws = 0, copies = 1;
    double time = 0;
    std::function<void()> worker, onWait, onFit, onHolster;
    std::vector<std::string> messages;
} s;
namespace game {
Ped me() { return s.player; }
bool exists(Handle h) { return h.valid(); }
uint64_t modelOf(Handle) { return s.model; }
}
namespace ENTITY {
bool IS_ENTITY_DEAD(Ped) { return false; }
bool IS_ENTITY_AN_OBJECT(Entity) { return true; }
bool IS_ENTITY_VISIBLE(Entity) { return s.visible; }
void SET_ENTITY_VISIBLE(Entity, bool value) { ++s.visibilityWrites; s.visible = value; }
}
namespace INVENTORY { int _INVENTORY_GET_INVENTORY_ID_FROM_PED(Ped) { return 1; } }
namespace PED { bool IS_PED_SHOOTING(Ped) { return s.shooting; } }
namespace ui { bool isOpen() { return s.menu; } }
namespace jobs {
bool busy() { return bool(s.worker); }
bool post(const char*, std::function<void()> f) {
    if (s.rejectPost) return false;
    s.worker = f;
    return true;
}
}
namespace util {
double now() { return s.time; }
void notify(const char* msg, ...) { s.messages.emplace_back(msg); }
void log(const char*, ...) {}
}
void equip(uint32_t gun) {
    ++s.draws;
    if (!s.menu && !s.block) {
        s.selected = gun;
        if (gun == target) s.preferOther = false;
    }
    if (gun == kUnarmed) s.onWait = s.onHolster;
}
namespace WEAPON {
Entity GET_CURRENT_PED_WEAPON_ENTITY_INDEX(Ped, int) { return {9}; }
void SET_CURRENT_PED_WEAPON(Ped, uint32_t gun, bool, int, bool, bool, int) { equip(gun); }
}
namespace vh { template<class T, class... Args> T invoke(Args...) { equip(target); return {}; } }
void WAIT(int) {
    s.time += .01;
    if (s.onWait) { auto fn = s.onWait; s.onWait = {}; fn(); }
}
enum class GiveMode { Carry, Equip, FitVariant };
enum class Keep { No, TakeOut, Yes };
bool give(Ped, uint32_t, GiveMode mode, bool* inHand, bool replace, bool* noRoom, Keep keep) {
    CHECK(mode == GiveMode::FitVariant && !inHand && replace && !noRoom && keep == Keep::Yes);
    return true;
}
uint32_t currentWeapon(Ped) { return s.selected; }
bool carried(Ped, uint32_t) { return true; }
struct PartRec {
    uint8_t b[48]{};
    uint32_t id = target;
    uint32_t item() const { return id; }
    uint32_t slot() const { return variant.slot; }
    uint32_t kids() const { return 1; }
};
bool recOf(int, const uint64_t*, PartRec* r) { r->b[0x28] = s.selected == target; return true; }
bool childOf(int, const uint64_t*, uint32_t, PartRec* r) {
    r->id = variant.mod;
    r->b[0x28] = 1;
    return s.validPart;
}
namespace wmods {
bool hasGunCopy(Ped, int inv, uint32_t gun, int count, const uint64_t guid[2], uint32_t slot) {
    CHECK(slot == 12);
    return inv == 1 && gun == target && count == s.copies && guid[0] == s.copyId && guid[1] == 11;
}
struct Gun { int inv = 1, copies = 1, copy = 0; uint64_t guid[2]{10, 11}; uint32_t slot = 12; };
bool readGun(Ped, uint32_t, Gun* g, std::string*) {
    g->copies = s.copies;
    g->guid[0] = s.preferOther ? 42 : s.copyId;
    return true;
}
std::string fit(Ped, uint32_t, uint32_t, uint32_t, std::string*, const Gun* pinned) {
    CHECK(pinned && pinned->guid[0] == s.copyId && pinned->guid[1] == 11 && pinned->copies == s.copies);
    ++s.fits;
    if (s.onFit) s.onFit();
    return {};
}
}
#include "../src/variant_draw.inc"

static void start(uint32_t held = original, bool lab = false) {
    s = {};
    s.selected = held;
    CHECK(fitAndDraw(game::me(), variant, lab) == "pending");
    CHECK(s.fits == 1 && s.visible);
    resumeVariant(s.time, game::me());
    CHECK(!s.worker);
    s.draws = 0;
}
static void closeMenu() {
    s.menu = false;
    resumeVariant(s.time, game::me());
}
static void tick() {
    if (s.worker) { auto job = s.worker; s.worker = {}; job(); }
    resumeVariant(s.time, game::me());
}
static void runJob(const char* expected) {
    tick();
    CHECK(s.visible && !s.worker && s.fits == 1);
    CHECK(expected ? s.messages.size() == 1 && s.messages.front() == expected : s.messages.empty());
}
static void reload() {
    // Drop the DLL's own state. Only the process-local receipt survives.
    s.worker = {};
    pendingDraw = {};
    checkedDrawReceipt = false;
    drawsStopped = drawing = false;
    drawGeneration = 0;
    resumeVariant(s.time, game::me());
    resumeVariant(s.time, game::me());
}
int main() {
    const char* drawn = "%s drawn.";
    const char* cancelled = "Draw cancelled: %s.";
    const char* expired = "Draw timed out: %s.";
    for (auto held : {original, kUnarmed, 0u}) {
        start(held);
        closeMenu();
        runJob(drawn);
        CHECK(s.selected == target && s.draws > 0);
    }
    for (int i = 0; i < 7; ++i) {
        start();
        if (i == 0) s.selected = other;
        if (i == 1) s.shooting = true;
        if (i == 2) s.time += 31;
        if (i == 3) s.player = {2};
        if (i == 4) s.validPart = false;
        closeMenu();
        if (i == 5) s.selected = other;
        if (i == 6) cancelDraw();
        runJob(i == 2 ? expired : cancelled);
        CHECK(s.draws == 0);
    }
    start();
    s.block = true;
    closeMenu();
    runJob("Couldn't confirm drawing %s.");
    CHECK(s.draws > 0 && s.selected == original);
    start();
    closeMenu();
    s.onWait = [] { s.selected = other; };
    runJob(cancelled);
    CHECK(s.selected == other);
    // The old weapon is a deliberate choice once the requested gun has been seen.
    start();
    s.selected = target;
    resumeVariant(s.time, game::me());
    s.selected = original;
    closeMenu();
    runJob(cancelled);
    CHECK(!s.draws);
    // Holstering while a request waits (including the frame after queueing)
    // must not be confused with starting the request empty-handed.
    for (auto held : {original, target}) {
        for (bool queued : {false, true}) {
            start();
            s.selected = held;
            resumeVariant(s.time, game::me());
            if (queued) closeMenu();
            s.selected = kUnarmed;
            if (!queued) closeMenu();
            runJob(cancelled);
            CHECK(!s.draws && s.selected == kUnarmed);
        }
    }
    for (bool replaced : {false, true}) {
        start();
        closeMenu();
        if (replaced) ++s.copyId;
        else ++s.copies;
        runJob(cancelled);
        CHECK(!s.draws && s.selected == original);
    }
    start();
    closeMenu();
    s.onWait = [] { ++s.copies; };
    runJob(cancelled);
    CHECK(s.draws == 1);
    for (bool queued : {false, true}) {
        start();
        if (queued) closeMenu();
        reload();
        reload();
        runJob(cancelled);
        CHECK(!s.draws && s.selected == original);
    }
    start(original, true);
    reload();
    runJob(nullptr);
    CHECK(!s.draws);
    start();
    closeMenu();
    runJob(drawn);
    reload();
    CHECK(s.messages.size() == 1);
    // An unavailable worker must leave the request intact.
    start();
    s.rejectPost = true;
    closeMenu();
    CHECK(!s.worker && !s.draws && s.messages.empty());
    s.rejectPost = false;
    closeMenu();
    runJob(drawn);
    // Reopening the menu before dispatch must not reset the timeout.
    start();
    closeMenu();
    s.menu = true;
    s.time += 20;
    tick();
    CHECK(!s.worker && !s.draws && s.messages.empty());
    s.time += 11;
    closeMenu();
    runJob(expired);
    CHECK(!s.draws);
    start();
    closeMenu();
    s.time += 31;
    runJob(expired);
    CHECK(!s.draws);
    start(original, true);
    closeMenu();
    runJob(nullptr);
    CHECK(s.selected == target);
    // The menu blocks drawing, not fitting the copy selected by the inventory.
    for (bool lab : {false, true}) {
        s = {};
        s.copies = 2;
        CHECK(fitAndDraw(game::me(), variant, lab) == "pending");
        CHECK(s.fits == 1 && s.visible);
        closeMenu();
        runJob(lab ? nullptr : drawn);
        CHECK(s.selected == target);
    }
    s = {};
    s.copies = 2;
    s.onFit = [] { ++s.copyId; };
    CHECK(fitAndDraw(game::me(), variant) == "undrawn" && !s.draws && !pendingDraw.weapon);
    s = {};
    s.copies = 2;
    s.onWait = [] { ++s.copyId; };
    CHECK(fitAndDraw(game::me(), variant) == "undrawn" && s.fits == 1 && !pendingDraw.weapon);

    // The menu reopens after our holster. An unsuccessful rebuild must
    // not keep permission to draw from empty hands on a later menu close.
    s = {};
    s.menu = false;
    s.onHolster = [] { s.menu = true; };
    CHECK(fitAndDraw(game::me(), variant) == "undrawn");
    CHECK(s.selected == kUnarmed && !pendingDraw.weapon && s.visible);
    s.draws = 0;
    closeMenu();
    tick();
    CHECK(!s.draws && s.selected == kUnarmed && s.fits == 1);

    // Expire during an equip retry, on the way to holster, and during holster.
    for (int phase = 0; phase < 3; ++phase) {
        start();
        closeMenu();
        s.block = phase == 0;
        auto expire = [] { s.time = pendingDraw.until; };
        if (phase == 2) s.onHolster = expire;
        else s.onWait = expire;
        runJob(expired);
        CHECK(s.draws == (phase == 2 ? 2 : 1));
    }
    s = {};
    s.menu = false;
    CHECK(fitAndDraw(game::me(), variant).empty());
    CHECK(s.selected == target && s.fits == 1 && s.visible);
    for (auto empty : {kUnarmed, 0u}) {
        s = {};
        s.onFit = [empty] { s.selected = empty; };
        CHECK(fitAndDraw(game::me(), variant) == "undrawn");
        CHECK(!pendingDraw.weapon && s.fits == 1);
        s.draws = 0;
        closeMenu();
        tick();
        CHECK(!s.draws && s.selected == empty);
    }
    for (bool replace : {false, true}) {
        start();
        closeMenu();
        s.onHolster = [replace] {
            if (replace) ++s.copyId;
            else ++s.copies;
        };
        runJob(cancelled);
        CHECK(s.draws == 2 && s.selected == kUnarmed);
    }
    start();
    s.block = true;
    closeMenu();
    s.onWait = [] { ++s.copies; };
    runJob(cancelled);
    CHECK(s.draws == 1);
    // Locker order can change without changing either inventory identity.
    for (bool lab : {false, true}) {
        s = {};
        s.copies = 2;
        s.onFit = [] { s.preferOther = true; };
        CHECK(fitAndDraw(game::me(), variant, lab) == "pending");
        closeMenu();
        runJob(lab ? nullptr : drawn);
        CHECK(s.selected == target && !s.preferOther);
    }
    // A deliberate switch to the other Duke is different from a change of
    // locker order: do not holster it, or draw over the player's selection.
    s = {};
    s.copies = 2;
    CHECK(fitAndDraw(game::me(), variant) == "pending");
    s.draws = 0;
    s.selected = target;
    s.preferOther = true;
    closeMenu();
    runJob(cancelled);
    CHECK(!s.draws && s.preferOther);
    // The host may discard a suspended worker at any WAIT. No replacement
    // script should have to make an object visible, even if its model changed.
    for (bool visible : {true, false}) {
        s = {};
        s.visible = visible;
        s.menu = false;
        s.onFit = [] { CHECK(!s.draws); };
        s.onWait = [] { ++s.model; };
        CHECK(fitAndDraw(game::me(), variant).empty());
        CHECK(s.visible == visible && !s.visibilityWrites);
    }
    for (int stage = 0; stage < 3; ++stage) {
        start();
        if (stage) closeMenu();
        if (stage == 2) s.onWait = [] {
            CHECK(s.visible);
            stopDraws();
            CHECK(s.visible);
        };
        else stopDraws();
        runJob(cancelled);
        CHECK(!pendingDraw.weapon && !drawing && s.draws == (stage == 2 ? 1 : 0));
        CHECK(fitAndDraw(game::me(), variant) == "gun" && s.fits == 1);
        reload();
        CHECK(s.messages.size() == 1);
    }
    std::printf("variant draw: %d failed\n", failures);
    return failures ? 1 : 0;
}
