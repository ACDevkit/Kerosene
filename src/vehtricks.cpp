// Kerosene - Lights & Tricks (0.15.1, Vehicle > Lights & Tricks), for the vehicle you're in. It gets its own back when you
// switch a row off, get out or change vehicles, and before a plugin reload.
//
// Hazard Lights, Interior Light, Silent Siren, Burnout: one native each, given again four times a second in case the game sets
// its own. Nothing reads them, so what goes back is off, the game's default. Burnout only while you drive a road vehicle.
//
// Rainbow Paint: the idea is Menyoo's (MIT, ToggleVehRainbow): the colour goes round the colour wheel. Paint is a part in this
// game, so every half second the nearest of its paints goes on, as Custom Paint does it (vehcustom.cpp). Only when the
// vehicle's own paint can be read. That one goes back on through the Mod Shop, which also has a way for the paints a preset
// brought (the fit native refuses those); the first colour too, so its Back to Stock knows the vehicle's own paint.
//
// Dirt: the native takes 0 (clean) to 1 (filthy) in this game and does nothing above that (GTA V: 0 to 15). The row only sets
// it: the game's reader uses the vehicle's dirt record without checking it's there (vehicles.cpp, hasDirt).
// UI fiber.
#include "kerosene.h"

#include <algorithm>
#include <cmath>

namespace vehicles { bool drivetrainSupported(uint64_t model); }  // a road vehicle: no boat, aircraft or trailer

namespace vtricks {
namespace {
enum { kHazards, kInterior, kSiren, kBurnout, kSwitches };
constexpr uint64_t kNative[kSwitches] = {
    0x1561A233A564614Aull,  // SET_VEHICLE_INDICATOR_LIGHTS (vehicle, side, BOOL)
    0x0A0EB658A09199B2ull,  // SET_VEHICLE_INTERIORLIGHT (vehicle, BOOL)
    0xA8F21F3C1960BF50ull,  // SET_VEHICLE_HAS_MUTED_SIRENS (vehicle, BOOL)
    0x59D3075D3CDA5945ull,  // SET_VEHICLE_BURNOUT (vehicle, BOOL)
};
constexpr uint64_t kRemoveWindow = 0xEA0D220E8BA0EA5Dull;  // REMOVE_VEHICLE_WINDOW (vehicle, window)
constexpr uint64_t kFitPart = 0xF8D9720AB9633C40ull;       // (vehicle, item, 0)
constexpr uint64_t kRemovePart = 0xBAF45734DD937C4Eull;    // (vehicle, item)
constexpr uint32_t kPaintSlot = 0xFDB508CBu;               // PAINT1, the primary paint
constexpr int kWindows = 12;  // the game's list of windows; one the vehicle doesn't have is skipped, a number past it isn't

Vehicle g_car;  // the vehicle that has something from here
bool g_on[kSwitches] = {}, g_held[kSwitches] = {};  // the rows, and what g_car has
bool g_rainbow = false;
uint32_t g_ownPaint = 0, g_paint = 0;  // g_car's own paint (0: it has it), the last colour put on
int g_missed = 0;
float g_hue = 0.f;
double g_next = 0, g_nextPaint = 0;
int g_dirt = 0;

void set(int what, bool on) {
    g_held[what] = on;
    if (what != kHazards) return vh::invoke<void>(kNative[what], g_car, BOOL(on));
    for (int side : {0, 1}) vh::invoke<void>(kNative[what], g_car, side, BOOL(on));
}

void paintBack() {
    if (g_ownPaint && game::exists(g_car)) vshop::fit(g_car, kPaintSlot, g_ownPaint, false);
    g_ownPaint = 0;
}

// Also the unload handler: natives only, nothing waits.
void giveBack() {
    for (int i = 0; i < kSwitches; ++i)
        if (g_held[i] && game::exists(g_car)) set(i, false);
    std::fill(std::begin(g_held), std::end(g_held), false);
    paintBack();
    g_car = Vehicle();
}

// Red, green or blue of the hue (0, 120 and 240 degrees are theirs): full within 60 degrees, none from 120 on.
int channel(float own) {
    const float away = std::fabs(std::fmod(g_hue - own + 540.f, 360.f) - 180.f);
    return int(255.f * std::max(0.f, std::min(1.f, 2.f - away / 60.f)));
}

void rainbowStop(const char* why) {
    g_rainbow = false;
    paintBack();
    util::notify(why);
}

void rainbow(double now) {
    if (now < g_nextPaint) return;
    g_nextPaint = now + 0.5;
    const int64_t cur = vshop::readSlot(g_car, kPaintSlot);
    g_missed = g_ownPaint && cur != int64_t(g_paint) ? g_missed + 1 : 0;
    if (g_ownPaint ? g_missed > 2 : cur <= 0) return rainbowStop("Rainbow Paint: the paint of this vehicle can't be changed");
    g_hue = std::fmod(g_hue + 20.f, 360.f);
    const vmods::PaintItem* p = vmods::nearestPaint(kPaintSlot, channel(0.f), channel(120.f), channel(240.f));
    if (!p) return rainbowStop("The game's paint catalog can't be read on this build (see the log)");
    if (!g_ownPaint) {
        g_ownPaint = uint32_t(cur);
        vshop::fit(g_car, kPaintSlot, p->item, false);
    } else if (p->item != g_paint) {
        if (cur > 0) vh::invoke<void>(kRemovePart, g_car, uint64_t(cur));
        vh::invoke<void>(kFitPart, g_car, uint64_t(p->item), uint64_t(0));
    }
    g_paint = p->item;
}

bool available(uint64_t native, const char* row) {
    if (game::nativeOk(native)) return true;
    util::notify("%s: not available in this game build", i18n::tr(row).c_str());
    return false;
}
void check(int what, const char* row) { g_on[what] = g_on[what] && available(kNative[what], row); }

bool inVehicle(Vehicle* v) {
    *v = game::vehicle();
    if (game::exists(*v)) return true;
    util::notify("Get in a vehicle first");
    return false;
}

void smashWindows() {
    Vehicle v;
    if (!inVehicle(&v) || !available(kRemoveWindow, "Smash Windows")) return;
    for (int i = 0; i < kWindows; ++i) vh::invoke<void>(kRemoveWindow, v, i);
}

void dirt() {
    Vehicle v;
    if (inVehicle(&v)) VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, float(g_dirt) / 100.f);
}
}  // namespace

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);
    (void)s_unloadHandler;
    const int id = ui::create("Lights & Tricks", "vehicle_tricks");
    ui::get(id)
        .toggle("Hazard Lights", &g_on[kHazards], "Both indicators of the vehicle you're in flash. Off, or once you get out, "
                "they stop.", [] { check(kHazards, "Hazard Lights"); })
        .noSave()
        .exp()
        .markNew("0.15.1")
        .toggle("Interior Light", &g_on[kInterior], "The light inside the vehicle you're in stays on. Off, or once you get "
                "out, it's the game's again.", [] { check(kInterior, "Interior Light"); })
        .exp()
        .markNew("0.15.1")
        .toggle("Silent Siren", &g_on[kSiren], "The siren of the vehicle you're in makes no sound; its lights still flash. "
                "Off, or once you get out, it's heard again.", [] { check(kSiren, "Silent Siren"); })
        .exp()
        .markNew("0.15.1")
        .toggle("Burnout", &g_on[kBurnout], "The car or bike you drive stands still and spins its wheels, until you switch "
                "this off or get out.", [] { check(kBurnout, "Burnout"); })
        .noSave()
        .exp()
        .markNew("0.15.1")
        .toggle("Rainbow Paint", &g_rainbow, "The main color of the vehicle you're in changes every half second, round the color "
                "wheel. Off, or once you get out, it has its own paint again.", [] {
            g_rainbow = g_rainbow && available(kFitPart, "Rainbow Paint") && available(kRemovePart, "Rainbow Paint");
            g_nextPaint = 0;
        })
        .noSave()
        .exp()
        .markNew("0.15.1")
        .integer("Dirt", &g_dirt, 0, 100, 10, "%d%%", "How dirty the vehicle you're in is: 0% clean, 100% filthy. Nothing "
                 "changes until you move this. Always Clean and Auto Repair wash it off again.", [] { dirt(); })
        .noSave()
        .exp()
        .markNew("0.15.1")
        .action("Smash Windows", "Takes the glass out of every window of the vehicle you're in.", [] { smashWindows(); })
        .exp()
        .markNew("0.15.1");
    return id;
}

void tick(double now) {
    if (now < g_next) return;
    g_next = now + 0.25;
    const bool any = g_rainbow || std::find(std::begin(g_on), std::end(g_on), true) != std::end(g_on);
    const Vehicle v = any ? game::vehicle() : Vehicle();
    if (g_car.valid() && v != g_car) giveBack();  // all off, or you got out or into another one
    if (!game::exists(v)) return;
    g_car = v;
    const bool drives = game::driverSeat() && vehicles::drivetrainSupported(game::modelOf(v));
    for (int i = 0; i < kSwitches; ++i) {
        const bool want = g_on[i] && (i != kBurnout || drives);
        if (want || g_held[i]) set(i, want);
    }
    if (g_rainbow) rainbow(now);
    else paintBack();
}

void reset() {
    std::fill(std::begin(g_on), std::end(g_on), false);
    g_rainbow = false;
    giveBack();
}
}  // namespace vtricks
