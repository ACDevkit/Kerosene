// Kerosene - Player.
//
// Every option here uses the natives and the re-apply rhythm ViceMenu ships with (tried in game on
// 2026-11-30): the game's own scripts set these states back, so toggles are re-applied every 500 ms
// (move rate every frame) and switching one off applies the "off" value once.
#include "kerosene.h"

namespace player {
namespace {
State S;
double g_nextSlow = 0;
int g_savedMaxWanted = -1;

void heal() {
    Ped p = game::me();
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
    for (int i = 0; i < 6; ++i) {  // the six per-ped vitals {current, max}
        float mx = PED::VI_GET_PED_VITAL_MAX(p, i);
        if (mx > 0) PED::VI_SET_PED_VITAL(p, mx, i);
    }
}

void setWanted(int level) {
    Ped p = game::me();
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    if (level > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, level);  // only raises, hence the clear first
}

void neverWantedChanged() {
    Ped p = game::me();
    if (S.neverWanted) {
        g_savedMaxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    } else {
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE);
        PLAYER::SET_MAX_WANTED_LEVEL(g_savedMaxWanted > 0 ? g_savedMaxWanted : 5);
    }
}
}  // namespace

// Run Speed. Why the old slider did nothing: SET_PED_MOVE_RATE_OVERRIDE drops any value above 1.15 (its handler
// at game+0x4BE35C0 returns early when rate > 1.15f), and Kerosene sent 1.1-3.0. In GTA VI the player's on-foot
// speed comes from the animation (root motion): SET_ENTITY_VELOCITY is overwritten the next frame and warping the
// ped every frame stops it dead. What does move a sprinting player is a small relative forward force of type 1
// (measured in game 2026-12-02: sprint peak 7.0 m/s -> 7.5 m/s at 0.6, 7.8 m/s at 1.0; a type-0 push of 3.0 flung
// the player 230 m, so pushes are kept small and stop in the air or above the target speed).
// So: the move rate goes to min(mult, 1.15) and a proportional push holds about mult x the normal speed, up to
// what the engine allows (roughly +15-20%).
void runBoost(const Ped& p, float mult) {
    PED::SET_PED_MOVE_RATE_OVERRIDE(p, std::min(mult, 1.15f));
    if (mult <= 1.001f) return;
    if (!PED::IS_PED_ON_FOOT(p) || ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_SWIMMING(p) ||
        PED::IS_PED_CLIMBING(p) || PED::IS_PED_FALLING(p))
        return;
    const float base = TASK::IS_PED_SPRINTING(p) ? 7.0f : TASK::IS_PED_RUNNING(p) ? 4.5f : TASK::IS_PED_WALKING(p) ? 1.6f : 0.f;
    if (base <= 0.f) return;
    const float hs = ENTITY::GET_ENTITY_SPEED(p);
    const float target = base * mult;
    if (hs < 0.8f || hs > target + 0.5f || hs > 12.f) return;
    const float f = std::max(0.f, std::min(1.5f, 0.6f * (target - hs) + 0.3f));
    ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, game::vec(0.f, f, 0.f), game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
}

State& state() { return S; }

void applyOffs(const State& b) {
    Ped p = game::me();
    if (!p.valid()) return;
    if (b.god && !S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, TRUE); }
    if (b.invisible && !S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    if (b.freeze && !S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    if (b.policeIgnore && !S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, FALSE);
    if (b.everyoneIgnore && !S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, FALSE);
    if (b.noRagdoll && !S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, TRUE);
    if (b.neverWanted != S.neverWanted) neverWantedChanged();
    if (std::fabs(b.runSpeed - 1.f) > 0.001f && std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.0f);
    g_nextSlow = 0;  // apply the "on" side at once
}

void reset() {
    State before = S;
    S = State{};
    applyOffs(before);
}

int buildMenu() {
    int id = ui::create("Player", "player");
    // Each toggle remembers the state before the change so applyOffs() can undo exactly that.
    auto changed = [](bool State::*flag) {
        return [flag] { State b = S; b.*flag = !(S.*flag); applyOffs(b); };
    };
    ui::get(id)
        .toggle("God Mode", &S.god, "Invincible and immune to damage. Re-applied every half second, because the game's scripts reset it.",
                changed(&State::god))
        .toggle("Invisible", &S.invisible, "Hides your character.", changed(&State::invisible))
        .toggle("Freeze Player", &S.freeze, "Locks your character in place.", changed(&State::freeze))
        .toggle("Police Ignore You", &S.policeIgnore, "Police won't react to you.", changed(&State::policeIgnore))
        .toggle("Everyone Ignores You", &S.everyoneIgnore, "No ped reacts to you.", changed(&State::everyoneIgnore))
        .toggle("Never Wanted", &S.neverWanted, "Keeps your wanted level at zero and the cap at 0 stars.", changed(&State::neverWanted))
        .action("Clear Wanted Level", "Clears your current wanted level.", [] {
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
            util::notify("Wanted level cleared");
        })
        .integer("Wanted Level", &S.wanted, 0, 5, 1, "%d stars", "Pick a level, then use Set Wanted Level.")
        .action("Set Wanted Level", "Clears, then raises your wanted level to the value above.", [] {
            setWanted(S.wanted);
            util::notify("Wanted level %d", PLAYER::GET_PLAYER_WANTED_LEVEL(game::me()));
        })
        .action("Heal & Restore Vitals", "Full health and all six vitals.", [] { heal(); util::notify("Healed"); })
        .real("Run Speed", &S.runSpeed, 1.0f, 1.5f, 0.05f, "%.2fx", "Faster walking, running and sprinting on foot. GTA VI drives on-foot speed from animation and ignores move rates above 1.15, so the gain tops out around +15-20%.",
              [] { if (std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(game::me(), 1.0f); })
        .toggle("No Ragdoll", &S.noRagdoll, "You don't fall over when hit.", changed(&State::noRagdoll))
        .toggle("Unlimited Stamina", &S.stamina, "Sprint forever.")
        .action("Bring Other Protagonist", "Moves the other story character in front of you.", [] {
            Ped o = PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (!game::exists(o)) return util::notify("The other character is not available");
            game::teleport(o, game::offset(game::me(), 0, 2.5f, 0));
            util::notify("Brought the other character");
        });
    return id;
}

void tick(double now) {
    Ped p = game::me();
    if (!p.valid()) return;
    S.runSpeed = std::max(1.0f, std::min(1.5f, S.runSpeed));  // older settings allowed up to 3.0
    if (std::fabs(S.runSpeed - 1.f) > 0.001f) runBoost(p, S.runSpeed);
    if (S.neverWanted) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    }
    if (now < g_nextSlow) return;
    g_nextSlow = now + 0.5;
    if (S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, FALSE); }
    if (S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    if (S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    if (S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, TRUE);
    if (S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, TRUE);
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    if (S.stamina) PED::_RESTORE_PED_STAMINA(p, 100.f);
}

}  // namespace player
