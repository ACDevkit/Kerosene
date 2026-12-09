// Kerosene - Criminal Profile: Jason's and Lucia's criminal profile, set from the menu.
//
// GTA VI rates how each character commits crimes: Professional, Hardened, Violent, Psycho, and Irredeemable (stay Psycho
// too long and it's permanent). The game keeps it per character (joaat("jason") / joaat("lucia")) and moves it one
// profile at a time, through a transition with an action: toward Professional, or toward Psycho. Natives and actions from
// oakboat/gta6master (MIT, src/player_progress.cpp); the profile names were matched in game (research/criminal/NOTES.md):
//   0x6FD083FFCF8D1155 (character) -> profile   2 Psycho, 4 Violent, 5 Hardened, 7 Professional
//   0x8E7E5529D775CC9F (character) -> condition, set with 0xB99BA0E3611EFFBB (character, condition): 3 is Irredeemable,
//       shown over the profile above; 0 takes it away (oakboat resets a 3 to 0 before a step; worldsmith by worldsmithh,
//       GPL-3.0, core/src/character.rs, names condition 3 Irredeemable)
//   0x708516B9C4A33070 (character, action, 16-byte zero vector)   one profile step
//       0xA03E7082 toward Professional; 0x5BF31C91 toward Psycho (0x6D9937B9 from Violent, as oakboat does)
// Checked in game on 1.0.2.1 (larp): Jason Psycho -> Violent -> Hardened -> Violent -> Hardened -> Professional, each
// step within 3 s, the check-in screen's icon followed.
//
// Checked in game (2026-12-10, a throwaway save): condition 3 turned Jason's icon to Irredeemable, 0 put Professional back,
// both at once, and a save / reload kept the profile.
//
// Picking one of the four profiles starts a job: one step every 1.5 s until the game reports the profile you picked (at
// most 8 steps, 20 s); an Irredeemable character's condition is cleared first. Picking Irredeemable sets the condition at
// once. A character whose profile reads as none of the four is left alone. UI fiber (player::tick).
#include "kerosene.h"

namespace criminal {
namespace {
constexpr uint64_t kProfile = 0x6FD083FFCF8D1155ull;
constexpr uint64_t kState = 0x8E7E5529D775CC9Full;  // the condition
constexpr uint64_t kReset = 0xB99BA0E3611EFFBBull;  // sets the condition
constexpr uint64_t kStep = 0x708516B9C4A33070ull;
constexpr uint32_t kTowardProfessional = 0xA03E7082u;
constexpr uint32_t kTowardPsycho = 0x5BF31C91u;
constexpr uint32_t kTowardPsychoFromViolent = 0x6D9937B9u;

constexpr uint32_t kCharacters[2] = {0x257E5BACu, 0x2FE5AF54u};  // joaat("jason"), joaat("lucia")
const char* const kWho[2] = {"Jason", "Lucia"};
// The menu's order, best first, and the game's value for each; Irredeemable (last) is a condition, not a value.
const char* const kNames[5] = {"Professional", "Hardened", "Violent", "Psycho", "Irredeemable"};
constexpr int kValues[4] = {7, 5, 4, 2};
constexpr int kIrredeemable = 4;          // its place in kNames
constexpr int kIrredeemableCondition = 3;
constexpr int kMaxSteps = 8;
constexpr double kStepEvery = 1.5, kGiveUp = 20.0;

struct Job {
    bool on = false;
    int target = 0;        // game value
    int steps = 0;
    double next = 0, started = 0;
};
Job g_jobs[2];
int g_pick[2] = {0, 0};          // the menu's list positions (scrolling moves them; Enter applies)
int g_applied[2] = {-1, -1};     // the profile last applied (what Lock keeps), -1 none yet
bool g_lock[2] = {false, false}; // Lock: keep the applied profile whatever you do in game
double g_nextLockCheck = 0;

// Menu text goes through the translations (i18n::tr): a format is translated first, then filled in, so each text is one key.
std::string nameOf(int index) { return i18n::tr(kNames[index]); }
std::string tf(const char* format, const char* who) { return util::fmt(i18n::tr(format).c_str(), who, who); }  // each %s: the name

int indexOf(int value) {
    for (int i = 0; i < 4; ++i) if (kValues[i] == value) return i;
    return -1;
}

int profile(int who) { return vh::invoke<int>(kProfile, kCharacters[who]); }
int condition(int who) { return vh::invoke<int>(kState, kCharacters[who]); }
void setCondition(int who, int c) { vh::invoke<void>(kReset, kCharacters[who], c); }
// The profile as the menu lists it (0-4), -1 if it's none of them.
int pickOf(int who) { return condition(who) == kIrredeemableCondition ? kIrredeemable : indexOf(profile(who)); }

void start(int who, int index) {
    if (!supported()) return util::notify("Criminal Profile needs natives this game build doesn't have");
    if (index == kIrredeemable) {
        g_jobs[who].on = false;
        g_applied[who] = index;
        if (condition(who) == kIrredeemableCondition) return util::notify("%s is already %s", kWho[who], nameOf(index).c_str());
        setCondition(who, kIrredeemableCondition);
        util::log("criminal: %s -> Irredeemable (condition %d)", kWho[who], condition(who));
        return util::notify("%s is now %s", kWho[who], nameOf(index).c_str());
    }
    if (condition(who) == kIrredeemableCondition) {  // the profile underneath shows again; then step from it
        setCondition(who, 0);
        util::log("criminal: %s is no longer Irredeemable (condition %d)", kWho[who], condition(who));
    }
    const int cur = profile(who);
    if (indexOf(cur) < 0)
        return util::notify("%s's profile can't be changed from here (the game reports %d)", kWho[who], cur);
    if (cur == kValues[index]) {
        g_jobs[who].on = false;
        g_applied[who] = index;
        return util::notify("%s is already %s", kWho[who], nameOf(index).c_str());
    }
    const double now = util::now();
    g_applied[who] = index;
    g_jobs[who] = {true, kValues[index], 0, now, now};
    util::log("criminal: %s %s -> %s", kWho[who], kNames[indexOf(cur)], kNames[index]);
}
}  // namespace

bool supported() {
    return game::nativeOk(kProfile) && game::nativeOk(kState) && game::nativeOk(kReset) && game::nativeOk(kStep);
}

std::string current(int who) {
    if (who < 0 || who > 1 || !supported()) return std::string();
    if (condition(who) == kIrredeemableCondition) return nameOf(kIrredeemable);
    const int v = profile(who);
    const int i = indexOf(v);
    return i >= 0 ? nameOf(i) : util::fmt("? (%d)", v);
}

void tick(double now) {
    // Lock: the game moves the profile as you play (violence toward Psycho, clean jobs toward Professional); a locked one is
    // stepped back to the picked profile as soon as it moves.
    if (now >= g_nextLockCheck) {
        g_nextLockCheck = now + kStepEvery;
        for (int who = 0; who < 2; ++who) {
            if (!g_lock[who] || g_applied[who] < 0 || g_jobs[who].on || !supported()) continue;
            const int want = g_applied[who];
            const bool irredeemable = condition(who) == kIrredeemableCondition;
            if (want == kIrredeemable) {
                if (!irredeemable) {
                    util::log("criminal: %s lost Irredeemable while locked: set back", kWho[who]);
                    setCondition(who, kIrredeemableCondition);
                }
                continue;
            }
            if (irredeemable) {
                util::log("criminal: %s became Irredeemable while locked: cleared", kWho[who]);
                setCondition(who, 0);
            }
            const int cur = profile(who);
            if (indexOf(cur) >= 0 && cur != kValues[want]) {
                util::log("criminal: %s moved to %s while locked: back to %s", kWho[who], kNames[indexOf(cur)], kNames[want]);
                g_jobs[who] = {true, kValues[want], 0, now, now};
            }
        }
    }
    for (int who = 0; who < 2; ++who) {
        Job& j = g_jobs[who];
        if (!j.on || now < j.next) continue;
        j.next = now + kStepEvery;
        const int cur = profile(who);
        const int ci = indexOf(cur), ti = indexOf(j.target);
        if (cur == j.target) {
            j.on = false;
            util::log("criminal: %s is %s after %d step(s)", kWho[who], kNames[ti], j.steps);
            if (!g_lock[who] || j.steps > 1) util::notify("%s is now %s", kWho[who], nameOf(ti).c_str());  // a locked one's quiet one-step fix isn't announced
            continue;
        }
        if (ci < 0 || j.steps >= kMaxSteps || now - j.started > kGiveUp) {
            j.on = false;
            util::log("criminal: %s stopped at %d after %d step(s) (wanted %d)", kWho[who], cur, j.steps, j.target);
            util::notify("%s's profile stopped at %s (the game didn't go further)", kWho[who], current(who).c_str());
            continue;
        }
        if (condition(who) == kIrredeemableCondition) setCondition(who, 0);  // as oakboat does before a step
        const uint32_t action = cur < j.target ? kTowardProfessional : (cur == 4 ? kTowardPsychoFromViolent : kTowardPsycho);
        vh::invoke<void>(kStep, kCharacters[who], action, Entity());
        ++j.steps;
    }
}

int buildMenu() {
    const int id = ui::create("Criminal Profile", "criminal_profile");
    ui::get(id).rebuild = [](ui::Menu& m) {
        const std::vector<std::string> names(std::begin(kNames), std::end(kNames));
        for (int who = 0; who < 2; ++who) {
            // The list starts on the profile the game has now; a locked one shows the profile it keeps.
            if (g_lock[who] && g_applied[who] >= 0) g_pick[who] = g_applied[who];
            else if (!g_jobs[who].on && supported()) {
                const int i = pickOf(who);
                if (i >= 0) g_pick[who] = i;
            }
            m.list(kWho[who], &g_pick[who], names,
                   tf("%s's criminal profile, from Professional to Irredeemable. Pick one and press Enter (A): %s moves to it "
                             "a step at a time (about 1.5 s a step), the way the game moves it. Irredeemable is set at once, and "
                             "picking another profile takes it away.", kWho[who]))
                .noWrap()
                .onEnter([who] { start(who, g_pick[who]); })
                .info(tf("%s Now", kWho[who]), "The profile the game has for this character right now.",
                      [who] { return g_jobs[who].on ? current(who) + " " + i18n::tr("(changing...)") : current(who); })
                .toggle(tf("Lock %s's Profile", kWho[who]), &g_lock[who],
                        tf("Keeps %s on the profile last applied (or the one %s has now) whatever you do: kill civilians "
                                  "and cops as a locked Professional and the game's change is undone within a couple of seconds. "
                                  "Off: the game moves it again as you play.", kWho[who]),
                        [who] {
                            if (!g_lock[who] || !supported()) return;
                            if (g_applied[who] < 0) g_applied[who] = pickOf(who);
                            if (g_applied[who] >= 0) util::notify("%s's profile locked on %s", kWho[who], nameOf(g_applied[who]).c_str());
                        });
        }
    };
    return id;
}

}  // namespace criminal
