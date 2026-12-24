// Kerosene - Wet & Sweat: the game's own wetness and sweat on you or the NPC Inspector's ped.
// The game dries a ped over time, so Stay wet puts the levels back twice a second and asks the game
// to keep showing wetness every frame. Dry off clears both.
#include "kerosene.h"

namespace wetness {
namespace {
int g_target = 0;      // 0 you, 1 the NPC Inspector's ped
int g_wet = 100, g_sweat = 0;
bool g_keep = true;
bool g_on = false;     // levels applied and kept
Ped g_ped;
double g_next = 0;

Ped target() {
    if (g_target == 0) return game::me();
    const Ped p = npc::selected();
    return game::exists(p) && p != game::me() ? p : Ped{};
}
void put(const Ped& p) {
    if (!game::exists(p)) return;
    const float wet = g_wet / 100.f;
    PED::SET_PED_WETNESS_HEIGHT(p, wet > 0 ? 2.0f * wet : 0.f);  // 2 m: soaked from head to toe
    PED::_SET_PED_WETNESS_AMOUNT(p, wet);
    if (wet > 0) PED::SET_PED_WETNESS_ENABLED_THIS_FRAME(p);
    PED::SET_PED_SWEAT(p, float(g_sweat));  // 0 to 100
}
void dry(const Ped& p) {
    if (!game::exists(p)) return;
    PED::CLEAR_PED_WETNESS(p);
    PED::SET_PED_SWEAT(p, 0.f);
}
void start(int wet, int sweat, const char* what) {
    const Ped p = target();
    if (!game::exists(p)) return util::notify(g_target ? "Select an NPC in NPC Inspector first" : "No character to change");
    if (!PED::IS_PED_HUMAN(p)) return util::notify("Wet & Sweat works on people only");
    const char body = wearlook::bodyOf(game::modelOf(p));
    if (body == 'k' || body == 'i') return util::notify("Not available for children");
    if (g_on && g_ped != p) dry(g_ped);
    g_wet = wet; g_sweat = sweat; g_ped = p; g_on = true; g_next = 0;
    put(p);
    util::notify(g_keep ? "%s: stays until Dry off" : "%s: the game dries it over time", what);
    ui::refresh();
}
}  // namespace

void off() {
    if (g_on) dry(g_ped);
    g_on = false; g_ped = Ped{};
}
void reset() { off(); g_target = 0; g_wet = 100; g_sweat = 0; g_keep = true; }

void tick(double now) {
    if (!g_on) return;
    if (!game::exists(g_ped) || ENTITY::IS_ENTITY_DEAD(g_ped)) { g_on = false; g_ped = Ped{}; return; }
    if (!g_keep) return;
    if (g_wet > 0) PED::SET_PED_WETNESS_ENABLED_THIS_FRAME(g_ped);  // every frame, or the game stops showing it
    if (now < g_next) return;
    g_next = now + 0.5;
    put(g_ped);
}

int build() {
    const int page = ui::create("Wet & Sweat", "wet_and_sweat");
    ui::get(page).remember = false;
    ui::get(page).rebuild = [](ui::Menu& m) {
        m.list("Who", &g_target, {"You", "NPC Inspector selection"}, "Your character, or the NPC selected in NPC Inspector.", [] { ui::refresh(); }).noSave();
        m.action("Soak", "Wet from head to toe, as after a swim.", [] { start(100, g_on ? g_sweat : 0, "Soaked"); });
        m.action("Sweaty", "A workout sheen, dry otherwise.", [] { start(0, 100, "Sweaty"); });
        m.action("Wet & sweaty", "Both at full.", [] { start(100, 100, "Wet & sweaty"); });
        // the one Who picks now, wet from a preset or from the game (swimming, rain): a running preset stops and its ped
        // dries too (CodeRabbit, #378: with no preset on, it said Dry and left them wet)
        m.action("Dry off", "Clear wetness and sweat and stop keeping them.", [] {
            const Ped p = target();
            off();
            if (!game::exists(p)) return util::notify(g_target ? "Select an NPC in NPC Inspector first" : "No character to change");
            dry(p);
            util::notify("Dry");
            ui::refresh();
        });
        m.toggle("Stay wet", &g_keep, "Keep putting the levels back so the game can't dry them. Off: they fade the game's own way.");
        m.integer("Wetness", &g_wet, 0, 100, 10, "%d%%", "How far up the body. Applies straight away while active.", [] { if (g_on) put(g_ped); });
        m.integer("Sweat", &g_sweat, 0, 100, 10, "%d%%", "How much sweat sheen. Applies straight away while active.", [] { if (g_on) put(g_ped); });
        m.info("Status", "Who is being kept wet or sweaty now.", [] {
            if (!g_on || !game::exists(g_ped)) return std::string("Off");
            const bool me = g_ped == game::me();
            return util::fmt("%s / wet %d%% / sweat %d%%", me ? "You" : "NPC", g_wet, g_sweat);
        });
    };
    return page;
}
}  // namespace wetness
