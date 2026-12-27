// Kerosene - what the picture looks like (0.15.1), on Creator & Freecam: Cinematic Bars, No Camera Shake, Clear Screen Effects
// and the three picture switches (No Color Tint, No Film Grain, No Lens Effects).
//
// Cinematic Bars: two black rectangles, drawn before anything else of Kerosene's, so the HUD widgets, the menu and the
// notifications lie over them. They belong to the shot, not to the menu: Clean Recording Mode leaves them on. As with all
// that's drawn on ViceHook's overlay, display capture records them, OBS Game Capture doesn't (visuals.cpp) and Take
// Screenshot leaves them out (shots.cpp).
//
// Night Vision and Heat Vision follow these rows; they are in visions.cpp.
//
// No Camera Shake: STOP_GAMEPLAY_CAM_SHAKING(TRUE) every frame. It ends the shakes on the gameplay camera's own list:
// SHAKE_GAMEPLAY_CAM's (the Sandbox's Earthquake) and those with a place in the world (an explosion's, as far as the game's
// code shows). What another camera shakes by itself isn't on it. With an empty list it does nothing, so
// IS_GAMEPLAY_CAM_SHAKING isn't asked first: in the lab it read 0 all through a shake (research/sandbox/NOTES.md).
//
// Clear Screen Effects: ANIMPOSTFX_STOP_ALL and CLEAR_TIMECYCLE_MODIFIER, neither with an argument. Rain and Snow show
// through that same timecycle modifier: weather.cpp sees it gone within 2 s and puts its own back. An addon's picture
// preset is back within a second (undo.cpp, presetAgain).
//
// The picture switches: each holds some of the game's own picture effects at their neutral value, with ViceHook's picture
// values (0.18.0 and newer: timecycleVarSet holds a value over the weather and the modifiers until timecycleVarClear). The
// idea is keiranross's nofilter (github.com/keiranross/nofilter, a script for another loader); none of its code is here.
// A value is set once, through undo.cpp like every value an addon can set too: one that an addon sets later lies over ours,
// and an addon's from before comes back when the switch goes off. After that each frame only reads the values back, and one
// where the game shows its own again is held again, at most once a second: that is for a hold that was lost, as when another
// plugin clears them all (timecycleVarClear(0)).
// The game's vignette and screen gradient have no switch here. Held the same way, with ViceHook 0.33.0, the game's own
// values showed through on single frames (2 to 9 of about 250 in ten seconds, more while driving), and with those that is
// a flicker one sees. Setting a value again in such a frame doesn't put that frame right.
#include "kerosene.h"
#include "undo.h"
#include "vhx.h"

#include <cmath>
#include <iterator>

namespace cinema {
namespace {
bool g_bars = false, g_noShake = false;
int g_barSize = 10;  // each bar, % of the screen's height

constexpr double kHoldAgain = 1.0;  // seconds before one value is held again
constexpr double kTryAgain = 2.0;   // seconds before a switch that holds nothing tries again
constexpr float kNear = 0.005f;     // this near its neutral value, a value counts as held

struct Hold {
    uint32_t var;      // the joaat of the name beside it: each stands exactly once in game build 1.0.2.1
    float neutral;
    double again = 0;  // not held again before then
};
Hold g_tint[] = {{0x9130F059u, 0.f},    // color_temperature_target
                 {0x9C27E2F7u, 0.f}};   // color_temperature_tint
Hold g_grain[] = {{0xAA4D2860u, 0.f}};  // postfx_noise
Hold g_lens[] = {{0xB0709481u, 0.f},    // chrom_aberration_coeff
                 {0xBC790EB8u, 0.f},    // chrom_aberration_coeff2
                 {0xAFA35938u, 0.f},    // lens_dist_coeff
                 {0x0BEC08D5u, 0.f}};   // lens_dist_cube_coeff
struct Switch {
    const char* name;  // its row, for the log
    Hold* holds;
    int count;
    bool on = false;
    int held = 0;        // how many of its values are held now
    bool tried = false;  // since it went on: then the log has its line
    bool said = false;   // the game's own value showed: one log line a session
    double next = 0;     // nothing is held: tried again then
};
Switch g_switches[] = {{"No Color Tint", g_tint, int(std::size(g_tint))},
                       {"No Film Grain", g_grain, int(std::size(g_grain))},
                       {"No Lens Effects", g_lens, int(std::size(g_lens))}};

void clearEffects() {
    const bool fx = game::nativeOk(0xB39B02DE99A9F5F2ull), tc = game::nativeOk(0x29CB6E04F1C0B50Dull);
    if (!fx && !tc) return util::notify("Clear Screen Effects: this game build doesn't have the natives it needs");
    if (fx) GRAPHICS::ANIMPOSTFX_STOP_ALL();
    if (tc) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    util::notify("Screen effects cleared");
}

bool hold(const Hold& h) {
    undo::Value v;
    v.f[0] = h.neutral;
    return undo::set(undo::kKerosene, undo::pictureValue(h.var), v);
}

// An addon set this value after us: theirs shows now, and undo.cpp puts ours back when theirs goes.
bool covered(const Hold& h) {
    const undo::Key k = undo::pictureValue(h.var);
    float theirs = 0;
    return undo::top(k, &theirs) && !undo::onTop(undo::kKerosene, k);
}

void holdAll(Switch& s) {
    int n = 0;
    for (int i = 0; i < s.count; ++i) n += hold(s.holds[i]);
    if (n != s.held || !s.tried) util::log("cinema: %s on, %d of %d values held", s.name, n, s.count);
    s.held = n, s.tried = true;
}

// The game's own back, or an addon's that ours lay over.
void letGo(Switch& s) {
    for (int i = 0; i < s.count; ++i) undo::unset(undo::kKerosene, undo::pictureValue(s.holds[i].var)), s.holds[i].again = 0;
    if (s.tried) util::log("cinema: %s off, the game's own values are back", s.name);
    s.held = 0, s.tried = false, s.next = 0;
}

void pictureTick(double now) {
    if (!vhx::ready(vhx::Feature::PictureValues)) return;
    for (Switch& s : g_switches) {
        if (!s.on) {
            if (s.tried) letGo(s);  // switched off without its row's change code
            continue;
        }
        if (!s.held) {  // switched on without its row's change code, or ViceHook took none of them yet
            if (now >= s.next) s.next = now + kTryAgain, holdAll(s);
            continue;
        }
        for (int i = 0; i < s.count; ++i) {
            Hold& h = s.holds[i];
            float is = h.neutral;
            if (!vhx::calls().timecycleVarGet(h.var, &is) || std::fabs(is - h.neutral) <= kNear) continue;
            if (now < h.again || covered(h)) continue;
            h.again = now + kHoldAgain;
            if (!hold(h) || s.said) continue;
            s.said = true;
            util::log("cinema: %s: the game showed its own value (%08X = %.3f), held again", s.name, h.var, is);
        }
    }
}

void changed(Switch& s) { s.on ? holdAll(s) : letGo(s); }
}  // namespace

void addItems(int creatorMenu) {
    ui::get(creatorMenu)
        .toggle("Cinematic Bars", &g_bars, "Black bars at the top and bottom of the screen. They stay in Clean Recording Mode. "
                "Display capture records them, OBS Game Capture usually doesn't, and Take Screenshot leaves them out.")
        .markNew("0.15.1")
        .integer("Bar Size", &g_barSize, 4, 20, 1, "%d%%", "How high each of the Cinematic Bars is. 12% on a 16:9 screen leaves "
                 "about the 2.35:1 of a cinema film.")
        .markNew("0.15.1")
        .toggle("No Camera Shake", &g_noShake, "Ends the camera's shaking as soon as it starts, in an earthquake or after "
                "an explosion. Some shakes, such as a weapon's, may stay. Off: the game shakes it again.",
                [] {
                    if (!g_noShake || game::nativeOk(0x6F049A061F21BC2Dull)) return;  // STOP_GAMEPLAY_CAM_SHAKING
                    g_noShake = false;
                    util::notify("No Camera Shake: this game build doesn't have the native it needs");
                })
        .exp()
        .markNew("0.15.1")
        .action("Clear Screen Effects", "Takes flashes, blurs and colour filters off the screen, for when one stays behind. "
                "Kerosene's own rain and snow and an addon's filter come back by themselves.", [] { clearEffects(); })
        .exp()
        .markNew("0.15.1");
    // The picture switches. With a ViceHook before 0.18.0 they are off, and each says why.
    const std::string why = vhx::why(vhx::Feature::PictureValues);
    ui::get(creatorMenu)
        .toggle("No Color Tint", &g_switches[0].on, "Holds the picture's warm or cold tint at neutral (the game's color "
                "temperature and its tint). Off: the game's own.", [] { changed(g_switches[0]); })
        .markNew("0.15.1")
        .offIf(why)
        .toggle("No Film Grain", &g_switches[1].on, "Takes the fine noise off the picture. Off: the game's own.",
                [] { changed(g_switches[1]); })
        .markNew("0.15.1")
        .offIf(why)
        .toggle("No Lens Effects", &g_switches[2].on, "No color fringes and no lens bend at the edges of the picture (the game's "
                "chromatic aberration and lens distortion). Off: the game's own.", [] { changed(g_switches[2]); })
        .markNew("0.15.1")
        .offIf(why);
    visions::rows(ui::get(creatorMenu));  // Night Vision, Heat Vision
}

void tick(double now) {
    if (g_noShake) CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE);
    pictureTick(now);
    visions::tick(now);
}

void draw() {
    if (!g_bars) return;
    const float h = float(g_barSize) / 100.f;
    ui::rect(0.f, 0.f, 1.f, h, 0x000000FFu);
    ui::rect(0.f, 1.f - h, 1.f, h, 0x000000FFu);
}

void off() {
    g_bars = g_noShake = false;
    for (Switch& s : g_switches) s.on = false, letGo(s);
    visions::off();
}
}  // namespace cinema
