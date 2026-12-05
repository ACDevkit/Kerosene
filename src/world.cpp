// Kerosene - World controls, Time & Weather, Mission.
#include "kerosene.h"

namespace world {
namespace {
// ---- world ----
bool g_freeze = false, g_riot = false, g_riotPlayer = false, g_flee = false, g_noCops = false;
int g_traffic = 4, g_peds = 4, g_gravity = 0, g_clearR = 1;
const float kDensity[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
const char* const kDensityNames[] = {"None", "x0.25", "x0.5", "x0.75", "Normal", "x1.5", "x2"};
const float kClearR[] = {25.f, 50.f, 100.f, 250.f};
const char* const kClearNames[] = {"25 m", "50 m", "100 m", "250 m"};
const char* const kGravity[] = {"Normal", "Low", "Very Low", "None"};
std::vector<Entity> g_frozen;
std::vector<Ped> g_rioters;
double g_nextFreeze = 0, g_nextRiot = 0;

// ---- time & weather ----
float g_speed = 1.0f;
int g_speedPreset = 0;
const float kSpeeds[] = {1.0f, 0.5f, 0.25f, 0.1f};
const char* const kSpeedNames[] = {"1.0x (normal)", "0.5x", "0.25x", "0.1x"};
int g_hour = 12, g_minute = 0;
bool g_clockFrozen = false, g_holdWeather = false;
int g_weather = 0, g_rain = 0;
double g_nextWeather = 0;
// The weather names ViceMenu ships with, each applied in game on 2026-11-30.
const char* const kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                                 "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const char* const kWeatherNames[] = {"Sunny", "Clear", "High Pressure", "Mixed", "Fog", "Heavy Fog", "Heavy Rain",
                                     "Thunderstorm", "Lightning", "Tropical Storm", "Hurricane"};
const float kRain[] = {0.0f, 0.25f, 0.5f, 1.0f};
const char* const kRainNames[] = {"Off", "Light", "Medium", "Heavy"};

// ---- mission ----
double g_failArmed = 0;

void applyWeather() { MISC::SET_WEATHER_TYPE(util::joaat(kWeathers[g_weather]), TRUE, FALSE, TRUE, 0.0f, FALSE, FALSE); }

void unfreezeAll() {
    for (Entity& e : g_frozen)
        if (game::exists(e)) ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    g_frozen.clear();
}

void stopRiot() {
    for (Ped& p : g_rioters)
        if (game::exists(p)) {
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, FALSE);
            TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);
        }
    g_rioters.clear();
}

template <typename T>
std::vector<std::string> names(const T& arr) { return std::vector<std::string>(std::begin(arr), std::end(arr)); }
}  // namespace

void reset() {
    unfreezeAll();
    stopRiot();
    g_freeze = g_riot = false;
    if (std::fabs(g_speed - 1.f) > 0.001f) { g_speed = 1.f; MISC::SET_TIME_SCALE(1.0f); }
}

int buildWorld() {
    int id = ui::create("World", "world");
    ui::get(id)
        .toggle("Freeze Traffic & Peds", &g_freeze,
                "Freezes every ped and vehicle around you (rescanned every second, 80 m). Switching it off unfreezes them all.",
                [] { if (!g_freeze) unfreezeAll(); })
        .toggle("Riot Mode", &g_riot,
                "Arms the peds around you and sets them on each other. Off: they calm down (tasks cleared).",
                [] { if (!g_riot) stopRiot(); })
        .toggle("Riot Includes You", &g_riotPlayer, "Rioters may target you too.")
        .list("Clear Radius", &g_clearR, names(kClearNames), "Radius for Clear Area.")
        .action("Clear Area", "Removes peds, vehicles, fires and debris around you.", [] {
            MISC::CLEAR_AREA(game::coords(game::me()), kClearR[g_clearR], 0);
            util::notify("Cleared %s", kClearNames[g_clearR]);
        })
        .list("Traffic Density", &g_traffic, names(kDensityNames), "Held every frame. None = empty streets.")
        .list("Pedestrian Density", &g_peds, names(kDensityNames), "Held every frame.")
        .toggle("Peds Flee From You", &g_flee, "Every ambient ped runs from you.")
        .toggle("No Random Police", &g_noCops, "No ambient police are created.", [] { if (!g_noCops) PED::SET_CREATE_RANDOM_COPS(TRUE); })
        .list("Gravity", &g_gravity, names(kGravity), "World gravity level.", [] { MISC::SET_GRAVITY_LEVEL(g_gravity); })
        .action("Reveal Map",
                "Not possible yet: GTA VI's fog reveal native needs a fog-map hash, and none tried clears the pause map. The game "
                "reveals the fog itself, so its scripts never show which hash it uses.", {}).na();
    return id;
}

int buildTime() {
    int id = ui::create("Time & Weather", "time_weather");
    ui::get(id)
        .list("Slow Motion Preset", &g_speedPreset, names(kSpeedNames), "Game speed presets.", [] { g_speed = kSpeeds[g_speedPreset]; })
        .real("Game Speed", &g_speed, 0.1f, 1.0f, 0.05f, "%.2fx", "Fine control of game speed (MISC::SET_TIME_SCALE, held every frame).")
        .integer("Time of Day", &g_hour, 0, 23, 1, "%02d:00", "Scrub the clock: the game follows as you scroll.",
                 [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .integer("Minute", &g_minute, 0, 55, 5, ":%02d", "Fine-tune the minute.", [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .action("Morning 07:00", "", [] { g_hour = 7; g_minute = 0; CLOCK::SET_CLOCK_TIME(7, 0, 0, FALSE); })
        .action("Noon 12:00", "", [] { g_hour = 12; g_minute = 0; CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE); })
        .action("Sunset 19:00", "", [] { g_hour = 19; g_minute = 0; CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE); })
        .action("Midnight 00:00", "", [] { g_hour = 0; g_minute = 0; CLOCK::SET_CLOCK_TIME(0, 0, 0, FALSE); })
        .toggle("Freeze Clock", &g_clockFrozen, "Stops time from passing.", [] { CLOCK::PAUSE_CLOCK(g_clockFrozen ? TRUE : FALSE, FALSE); })
        .list("Weather", &g_weather, names(kWeatherNames), "Changes the weather as you scroll.", [] { applyWeather(); })
        .toggle("Keep This Weather", &g_holdWeather, "Re-applies the weather every 5 s so the game can't change it.")
        .action("Back to Normal Weather", "Hands the weather back to the game.", [] {
            g_holdWeather = false;
            MISC::CLEAR_WEATHER_TYPE_PERSIST();
        })
        .list("Rain", &g_rain, names(kRainNames), "Rain intensity override.", [] { MISC::SET_RAIN(kRain[g_rain]); });
    return id;
}

int buildMission() {
    int id = ui::create("Mission", "mission");
    ui::get(id)
        .action("Force Mission Fail (Wasted)",
                "GTA VI has no mission-abort native, so this fails the active mission the way the game does: you get "
                "wasted (God Mode is switched off first) and the game's fail screen offers its retry / skip options. "
                "Press twice to confirm.",
                [] {
                    double t = util::now();
                    if (t > g_failArmed) {
                        g_failArmed = t + 3.0;
                        return util::notify("Press Force Mission Fail again within 3 s to confirm");
                    }
                    g_failArmed = 0;
                    player::State before = player::state();
                    player::state().god = false;
                    player::applyOffs(before);
                    ENTITY::SET_ENTITY_HEALTH(game::me(), 0, Entity{}, FALSE, FALSE);
                }).exp()
        .action("Abort Mission Directly",
                "Not possible yet: no mission, checkpoint or script-flow native has been identified in GTA VI 1.0.2.1. "
                "Force Mission Fail is the working route.", {}).na()
        .action("Skip to Next Checkpoint", "Not possible yet: no checkpoint native in this build.", {}).na();
    return id;
}

void tick(double now) {
    Ped me = game::me();
    if (!me.valid()) return;
    // Every frame. SET_TIME_SCALE is held while slowed (as ViceMenu does) and set back to 1.0 once.
    static bool s_slowed = false;
    if (std::fabs(g_speed - 1.f) > 0.001f) { MISC::SET_TIME_SCALE(g_speed); s_slowed = true; }
    else if (s_slowed) { MISC::SET_TIME_SCALE(1.0f); s_slowed = false; }

    if (g_traffic != 4) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
    }
    if (g_peds != 4) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
    }
    if (g_flee) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(me);
    if (g_noCops) PED::SET_CREATE_RANDOM_COPS(FALSE);

    if (g_holdWeather && now >= g_nextWeather) { g_nextWeather = now + 5.0; applyWeather(); }

    // Freeze traffic & peds: once a second, freeze whatever is new around you.
    if (g_freeze && now >= g_nextFreeze) {
        g_nextFreeze = now + 1.0;
        auto add = [](const Entity& e) {
            for (const Entity& f : g_frozen) if (f == e) return;
            ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
            g_frozen.push_back(e);
        };
        for (const Ped& p : game::nearbyPeds(80.f, 48)) if (!PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) add(p);
        for (const Vehicle& v : game::nearbyVehicles(80.f, 48)) add(v);
        g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !game::exists(e); }), g_frozen.end());
    }
    // Riot: every 2 s, arm new peds and point each idle one at a random neighbour.
    if (g_riot && now >= g_nextRiot) {
        g_nextRiot = now + 2.0;
        std::vector<Ped> crowd = game::nearbyPeds(60.f, 24);
        for (size_t i = 0; i < crowd.size(); ++i) {
            Ped p = crowd[i];
            if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
            bool known = false;
            for (const Ped& r : g_rioters) known = known || r == p;
            if (!known) {
                game::giveWeaponSet(p, int(i % 3));
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
                g_rioters.push_back(p);
            }
            Ped target;
            if (g_riotPlayer && rand() % 4 == 0) target = me;
            else if (crowd.size() > 1) target = crowd[(i + 1 + size_t(rand()) % (crowd.size() - 1)) % crowd.size()];
            if (target.valid() && target != p && !PED::IS_PED_IN_COMBAT(p, target)) TASK::TASK_COMBAT_PED(p, target, 0, 0, 0, 0);
        }
        g_rioters.erase(std::remove_if(g_rioters.begin(), g_rioters.end(), [](const Ped& e) { return !game::exists(e); }), g_rioters.end());
    }
}

}  // namespace world
