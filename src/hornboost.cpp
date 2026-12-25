// Kerosene - Horn Boost (0.15.1, Vehicle > Performance > Horn Boost): the horn speeds the vehicle you drive up the way it
// faces, with Speed Boost's native, for as long as you hold it or once a press. Only while the menu is closed.
//
// Hold: Boost Power m/s more each second you hold it. Tap: half of that at once, each press.
//
// The horn is read three ways: a pad's L3, E, and the game's own control (INPUT_VEH_HORN) for a horn on another button. The
// control alone isn't enough: in game it wasn't on yet when a pad's L3 went down (14 presses), and after a quick one it came
// on 0.1 to 0.2 s later, with L3 let go. So right after L3 or E it's the same press. On "R3 / Own Key" honking boosts
// nothing; the right stick click or the key you picked does.
//
// Boost Without Limit: past a vehicle's own top speed the air takes more the faster it goes, so boosts settle at some speed,
// and the game's physics stop a vehicle at 150 m/s (540 km/h; planes at 250). With it on, a boost soon after the last one
// goes on from the speed that one gave, and from 100 m/s on SET_ENTITY_MAX_SPEED moves the physics' limit away. -1 gives
// the model's own back: when you get out, when it's switched off, and before a plugin reload.
// UI fiber (tick from the main loop, menu actions).
#include "kerosene.h"

namespace hornboost {
namespace {
constexpr uint64_t kSetEntityMaxSpeed = 0x92685101D5F8B3BFull;
constexpr float kTapShare = 0.5f;    // Tap: this much of Boost Power at once
constexpr float kStop = 1000.f;      // m/s: Boost Without Limit ends here (16 m between two frames at 60 fps)
constexpr float kLiftFrom = 100.f;   // m/s: the physics' limit goes from here on
constexpr int kLiftEvery = 250;      // ms: and again while you hold, in case a script sets it back
constexpr int kChain = 1500;         // ms: a boost this soon after the last one goes on from the speed that one gave
constexpr int kSamePress = 400;      // ms: the game's control this soon after L3 or E is still that press
constexpr WORD kPadL3 = 0x0040, kPadR3 = 0x0080;  // XINPUT_GAMEPAD_* bits
struct Key { const char* name; int vk, left; };   // left: the left key's own code, which a keyboard hook may give instead
constexpr Key kKeys[] = {{"Shift", VK_SHIFT, VK_LSHIFT}, {"Ctrl", VK_CONTROL, VK_LCONTROL}, {"Alt", VK_MENU, VK_LMENU},
                         {"Caps Lock", VK_CAPITAL, 0}, {"Z", 'Z', 0}, {"X", 'X', 0}, {"B", 'B', 0}, {"N", 'N', 0}};

bool g_on = false, g_free = false;           // Horn Boost, Boost Without Limit
int g_mode = 0, g_button = 0, g_key = 0;     // 1: Tap; 1: R3 / Own Key; kKeys
float g_power = 30.f, g_top = 100.f;         // m/s; m/s
struct Boost { Vehicle v; float to = 0.f; int ms = 0; } g_last;  // the last one, and the speed it gave
int g_ms = -1, g_liftMs = 0, g_heldMs = 0;
bool g_held = false;
Vehicle g_lifted;  // the vehicle whose limit is out of the way

// Also the unload handler: natives allowed, nothing waits.
void giveBack() {
    if (!g_lifted.valid()) return;
    if (game::exists(g_lifted)) vh::invoke<void>(kSetEntityMaxSpeed, g_lifted, -1.f);
    g_lifted = Vehicle();
    util::log("horn boost: the vehicle has its own limit back");
}
}  // namespace

void tick() {
    const Vehicle v = g_on ? game::vehicle() : Vehicle();
    if (g_lifted.valid() && (!g_free || g_lifted != v)) giveBack();  // switched off by anything, or you got out
    if (!v.valid()) {
        g_ms = -1;
        g_held = false;
        return;
    }
    const int ms = MISC::GET_GAME_TIMER();
    const int step = g_ms < 0 ? 0 : ms - g_ms;
    g_ms = ms;
    if (step <= 0 || step > 250) return;  // paused (the timer stands), or the first frame after a pause / load
    if (ui::isOpen() || noclip::active() || teleport::busy() || VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != game::me()) {
        g_held = false;
        return;
    }
    static const uint32_t kHorn = util::joaat("INPUT_VEH_HORN");
    util::Pad pad{};
    const bool padOk = util::padFollow(&pad), typing = ui::textInputActive();
    auto key = [typing](int vk) { return vk && !typing && ui::keyDown(vk); };
    const Key& own = kKeys[std::clamp(g_key, 0, int(std::size(kKeys)) - 1)];
    bool held = g_button == 1 ? (padOk && (pad.buttons & kPadR3)) || key(own.vk) || key(own.left)
                              : (padOk && (pad.buttons & kPadL3)) || key('E');
    if (held) g_heldMs = ms;
    else if (g_button != 1 && std::abs(ms - g_heldMs) > kSamePress) held = PAD::IS_CONTROL_PRESSED(0, kHorn);
    const bool pressed = held && !g_held, tap = g_mode == 1;
    g_held = held;
    if ((padOk && pad.leftTrigger > 64) || key('S')) g_last = Boost();  // braking starts over
    if (!held || (tap && !pressed)) return;

    const float speed = ENTITY::GET_ENTITY_SPEED(v), top = g_free ? kStop : g_top;
    if (speed >= top) return;
    // Unless something stopped it: well under the speed the last one gave.
    const bool chained = g_free && g_last.v == v && ms - g_last.ms < kChain && speed < g_last.to && speed > g_last.to * 0.4f;
    const float add = g_power * (tap ? kTapShare : std::min(0.1f, float(step) / 1000.f));
    const float to = std::min(top, (chained ? g_last.to : speed) + add);
    if (g_free && to >= kLiftFrom && (pressed || g_lifted != v || ms - g_liftMs >= kLiftEvery)) {
        if (g_lifted != v) util::log("horn boost: %.0f m/s, the vehicle's own limit is out of the way", to);
        vh::invoke<void>(kSetEntityMaxSpeed, v, kStop);
        g_lifted = v;
        g_liftMs = ms;
    }
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, to, FALSE);
    g_last = {v, to, ms};
}

void reset() {
    g_on = false;
    giveBack();
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&giveBack);  // a reload: no vehicle left without its limit
    (void)s_unloadHandler;
    std::vector<std::string> keys;
    for (const Key& k : kKeys) keys.push_back(k.name);
    const int id = ui::create("Horn Boost");
    ui::get(id)
        .toggle("Horn Boost", &g_on, "Use the horn to speed the vehicle you drive up the way it faces: cars, bikes, boats and "
                "aircraft. The horn is L3 on a pad and E on a keyboard. Not while the menu is open.")
        .list("Horn Boost Mode", &g_mode, {"Hold", "Tap"}, "Hold: the speed keeps rising while you hold the horn. Tap: a kick "
              "of half Boost Power each time you press it.")
        .list("Horn Boost Button", &g_button, {"Horn (L3 / E)", "R3 / Own Key"}, "R3 / Own Key: the right stick click on a "
              "pad, or the key picked below, boosts instead, so honking doesn't. They still do what the game does with them.")
        .list("Horn Boost Key", &g_key, keys, "The key that boosts when Horn Boost Button is R3 / Own Key. Pick one your game "
              "doesn't use while driving.")
        .keyNames()
        .real("Boost Power", &g_power, 10.f, 200.f, 5.f, "%.0f m/s", "Hold: the speed added each second you hold the horn. "
              "Tap: half of it at once, each press. 30 m/s is 108 km/h.")
        .real("Boost Top Speed", &g_top, 50.f, 250.f, 10.f, "%.0f m/s", "Horn Boost adds nothing past this speed. 100 m/s is "
              "360 km/h. The game itself stops cars at 540 km/h and planes at 900.")
        .toggle("Boost Without Limit", &g_free, "Every boost adds speed, whatever Boost Top Speed says: quick ones add up, and "
                "the game's own limit is taken off the vehicle until you get out. Braking starts over. It ends at 3600 km/h.",
                [] {
                    if (!g_free || game::nativeOk(kSetEntityMaxSpeed)) return;
                    g_free = false;
                    util::notify("Boost Without Limit needs a native this game build doesn't have");
                });
    return id;
}
}  // namespace hornboost
