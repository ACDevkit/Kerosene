// Kerosene - Your partner (0.15.1, Player > Jason & Lucia): Go to Partner and Partner Can't Die.
//
// The partner is whichever of Jason and Lucia you aren't (as a model or an NPC: weren't), found the way the character swap
// finds them: the body the game has for that character now (game::otherLead). Partner Can't Die holds on it what God Mode
// holds on yours, set again each second in case the game's scripts reset it. That body is let go when the row goes off, when
// the game gives the character another one, when you become them, with Turn Everything Off and before a reload. UI fiber.
#include "kerosene.h"

namespace partner {
namespace {
bool g_safe = false;  // Partner Can't Die
Ped g_held;           // the body it's on
double g_next = 0;

// Also ViceHook's unload handler (util::onPluginUnload): the row stays as it is, the reloaded Kerosene sets it again.
void letGo() {
    const bool godModes = g_held == game::me() && player::state().god;  // you're them now, and God Mode has you
    if (game::exists(g_held) && !godModes) engine::entity::setInvincible(toHandle(g_held), false);
    g_held = Ped{};
    g_next = 0;
}

// A step behind them on the floor they stand on, not from above: they may be indoors. In a vehicle you land on the road by them.
void goThere() {
    const Ped p = game::otherLead();
    if (!game::exists(p) || !ENTITY::IS_ENTITY_VISIBLE(p))  // hidden: the game has put them away
        return util::notify("The other character is not available");
    const bool seated = PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE);
    teleport::Request r;
    r.to = game::offset(p, 0.f, seated ? -4.f : -1.5f, -0.7f);  // a ped's root is 1 m above its feet: a small drop
    r.mode = teleport::Mode::Exact;
    r.onSurface = true;
    r.heading = true;
    r.headingRad = game::heading(p);
    r.label = i18n::tr("the other character");
    teleport::go(r);
}
}  // namespace

void rows(ui::Menu& m) {
    static const bool s_unloadHandler = util::onPluginUnload(&letGo);
    (void)s_unloadHandler;
    m.action("Go to Partner", "Takes you to the other character (Lucia when you're Jason, Jason when you're Lucia), wherever "
             "they are. Undo Last Teleport brings you back.", goThere)
        .exp()
        .markNew("0.15.1")
        .toggle("Partner Can't Die", &g_safe, "The other character (Lucia when you're Jason, Jason when you're Lucia) can't be "
                "hurt or killed. Off: they can again.", [] {
                    if (g_safe) g_next = 0;
                    else letGo();
                })
        .exp()
        .markNew("0.15.1");
}

void tick(double now) {
    if (!g_safe || now < g_next) return;
    const Ped p = game::otherLead();
    if (g_held.valid() && g_held != p) letGo();
    g_next = now + 1.0;
    if (!game::exists(p)) return;
    engine::entity::setInvincible(toHandle(p), true);
    g_held = p;
}

void reset() {
    g_safe = false;
    letGo();
}
}  // namespace partner
