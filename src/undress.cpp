// Kerosene - NPC Inspector > Everyone's Clothes (0.15.6): Take Off Everything, Stay Undressed and Put Clothes Back, as
// NPC Inspector > Clothing has them for one ped, for every adult around you and, with Include Me, for you too.
//
// Who is never touched: allowed() decides it. It's asked when people are picked, by the Wardrobe right before each one's
// turn (they wait in a job), and before Stay Undressed takes a piece off someone kept by this page.
#include "kerosene.h"

#include <algorithm>

namespace undress {
namespace {
constexpr int kMost = 40, kPerLook = 6;  // people for one press, or kept at a time; new ones for each look around you
constexpr double kLookEvery = 1.5;
constexpr float kBehind = 50.f;          // metres past Reach: that far behind, someone isn't kept any more

bool g_keep = false, g_withMe = false;
int g_who = 0, g_reach = 30;             // Who: 0 everyone, 1 women, 2 men; metres
int g_run = 0;                           // a job from before the last press or switch stops at its next person
double g_next = 0;
// waits: to be kept undressed, once they're near and there's room. lead: Jason or Lucia (game::leadOf), else -1.
struct Bare { Ped ped; bool waits; int lead; };
std::vector<Bare> g_bare;                // everyone this undressed who's still around

bool known(const Ped& p) {
    return std::any_of(g_bare.begin(), g_bare.end(), [&p](const Bare& b) { return b.ped == p; });
}
void forget(const Ped& p) {
    g_bare.erase(std::remove_if(g_bare.begin(), g_bare.end(), [&p](const Bare& b) { return b.ped == p; }), g_bare.end());
}
// Whoever is gone or dead is dropped. You can come back as a new ped (a respawn, an interior): that's still you.
void dropGone() {
    for (size_t i = g_bare.size(); i-- > 0;) {
        Bare& b = g_bare[i];
        if (game::exists(b.ped) && (b.lead >= 0 || !PED::IS_PED_DEAD_OR_DYING(b.ped, TRUE))) continue;
        wardrobe::keepUndressed(b.ped, false);
        if (b.lead >= 0 && b.lead == game::lead() && !known(game::me())) b.ped = game::me(), b.waits = true;
        else g_bare.erase(g_bare.begin() + i);
    }
}
bool wanted(const Ped& p) {  // you: whatever Who says
    const int sex = allowed(p);
    return sex && (!g_who || sex == g_who || p == game::me());
}
void undressSome(const std::vector<Ped>& who, bool press) {
    jobs::post(i18n::tr("Taking clothes off").c_str(), [who, press, run = g_run] {
        int n = 0;
        for (const Ped& p : who) {
            if (run != g_run) return;
            // On the list before it starts: for you it takes 4 s, and Dress Everyone Again pressed meanwhile means you too.
            const bool before = known(p);
            if (!before) g_bare.push_back({p, true, game::leadOf(p)});
            if (wardrobe::undressQuiet(p)) ++n;
            else if (!before) forget(p);
            WAIT(0);
        }
        if (!press) return;
        util::notify("Undress Everyone Around: %d undressed", n);
        if (g_keep) return;  // Stay Undressed takes off what the game puts back
        WAIT(1000);
        for (const Ped& p : who) {  // else what it put back at once comes off once more
            if (run != g_run) return;
            wardrobe::undressQuiet(p);
            WAIT(0);
        }
    });
}
// Whoever is in something that comes off, nearest first, then you (the Wardrobe's own way takes 4 s, and says how it went).
// fresh: nobody this undressed before (Keep's look around). False: there's nobody.
bool undressAround(int most, bool fresh) {
    auto next = [fresh](const Ped& p) { return !(fresh && known(p)) && wanted(p) && !wardrobe::comesOff(p).empty(); };
    std::vector<Ped> who;
    for (const Ped& p : game::nearbyPeds(float(g_reach), 256))
        if (int(who.size()) < most && next(p)) who.push_back(p);
    const bool you = next(game::me());
    if (!who.empty()) undressSome(who, !fresh);
    if (you) undressSome({game::me()}, false);
    return you || !who.empty();
}
bool ready(const char* what) {
    std::string why;
    if (metaped::supported(&why)) return true;
    util::notify("%s: %s", i18n::tr(what).c_str(), i18n::tr(why).c_str());
    return false;
}
void undressNow() {
    if (!ready("Undress Everyone Around")) return;
    ++g_run;
    if (!undressAround(kMost, false)) util::notify("Undress Everyone Around: nobody to undress within %d m", g_reach);
}
void keepSwitched() {
    if (g_keep && !ready("Keep Everyone Undressed")) g_keep = false;
    if (!g_keep) return off();
    ++g_run;
    g_next = 0;
    for (Bare& b : g_bare) b.waits = true;
}
// One person and one job at a time: whatever else you ask Kerosene for gets its turn between two of them. Who doesn't get
// everything back stays on the list, for another press.
void dressNext(const std::vector<Ped>& who, size_t at, int run, int done, int whole) {
    jobs::post(i18n::tr("Putting clothes back").c_str(), [who, at, run, done, whole] {
        if (run != g_run) return;
        dropGone();
        if (at >= who.size()) return done ? util::notify("Dress Everyone Again: %d of %d are back in their own clothes", whole, done) : void();
        const Ped p = who[at];
        if (!known(p)) return dressNext(who, at + 1, run, done, whole);  // gone
        const bool all = wardrobe::dressQuiet(p), you = p == game::me();  // for you, the Wardrobe says how it went
        if (all) forget(p);
        dressNext(who, at + 1, run, done + !you, whole + (all && !you));
    });
}
void dressNow() {
    off();
    dropGone();
    if (g_bare.empty()) return util::notify("Dress Everyone Again: nobody around is undressed by this page");
    util::notify("Dress Everyone Again: %d to dress, a few seconds each", int(g_bare.size()));
    std::vector<Ped> who;
    for (const Bare& b : g_bare) who.push_back(b.ped);
    dressNext(who, 0, g_run, 0, 0);
}
}  // namespace

// Whether p's clothes may come off here: 1 a woman, 2 a man (Who's numbers), 0 never. Unknown means no (metaped::grownUp).
int allowed(const Ped& p) {
    if (!game::exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || !PED::IS_PED_HUMAN(p)) return 0;
    if (p == game::me() || p == game::basePed() ? !g_withMe : PED::IS_PED_A_PLAYER(p) != FALSE) return 0;
    if (metaped::handsOff(p)) return 0;                              // a child, or an age nothing tells
    if (wearlook::lookOn(p) || wearlook::mayBeLeftAlone(p)) return 0;  // Jason or Lucia in someone's look, or perhaps still in a child's
    const uint64_t model = game::modelOf(p);
    // Real people who play themselves in the game, whatever category a line of peds.txt puts them in.
    for (const models::Model& m : models::list(models::PEDS))
        if (m.key == model && (m.category == "Celebrities & Cameos" || util::lower(m.name).rfind("cs_tal_", 0) == 0)) return 0;
    switch (metaped::grownUp(model)) {
        case 'f': case 'F': return 1;
        case 'm': case 'M': case 'b': return 2;
        default: return 0;
    }
}

// Nobody is kept undressed by this any more. No natives: it's ViceHook's unload handler too.
void off() {
    ++g_run;
    g_keep = false;
    for (const Bare& b : g_bare) wardrobe::keepUndressed(b.ped, false);
}

void tick(double now) {
    if (now < g_next || (!g_keep && g_bare.empty())) return;
    g_next = now + kLookEvery;
    dropGone();
    if (!g_keep || jobs::busy()) return;
    const Vector3 at = game::coords(game::me());
    int kept = int(std::count_if(g_bare.begin(), g_bare.end(), [](const Bare& b) { return wardrobe::keptUndressed(b.ped); }));
    for (Bare& b : g_bare) {
        const bool here = wanted(b.ped) && game::dist(game::coords(b.ped), at) < float(g_reach) + kBehind;
        if (here && b.waits && (kept < kMost || b.ped == game::me())) wardrobe::keepUndressed(b.ped, true), b.waits = false, ++kept;
        else if (!here && wardrobe::keptUndressed(b.ped)) wardrobe::keepUndressed(b.ped, false), b.waits = true, --kept;
    }
    undressAround(std::min(kPerLook, kMost - kept), true);
}

int buildMenu() {
    static const bool s_unloadHandler = util::onPluginUnload(&off);
    (void)s_unloadHandler;
    const int id = ui::create("Everyone's Clothes");
    ui::Menu& m = ui::get(id);
    m.newIn = "0.15.6";  // NEW on its link until it's opened
    m.action("Undress Everyone Around", "Takes the clothes off every adult within Reach, nearest first, 40 at most. Children, real people who "
             "play themselves, the dead, animals and anyone the game doesn't show to be a grown-up are left alone.", [] { undressNow(); })
        .markNew("0.15.6");
    m.toggle("Keep Everyone Undressed", &g_keep, "Everyone within Reach now and whoever comes near later. What the game puts back on them "
             "comes off again. Always off at a game start.", [] { keepSwitched(); })
        .noSave().markNew("0.15.6");
    m.action("Dress Everyone Again", "Put Clothes Back for everyone this undressed who's still around, and for you if it undressed you. "
             "Keep Everyone Undressed goes off.", [] { dressNow(); })
        .markNew("0.15.6");
    m.list("Who", &g_who, {"Everyone", "Women", "Men"}, "Whose clothes come off.").markNew("0.15.6");
    m.integer("Reach", &g_reach, 5, 80, 5, "%d m", "How far around you people are undressed.").markNew("0.15.6");
    m.toggle("Include Me", &g_withMe, "You too, whatever Who says, but not while you wear someone's look. With Keep Changes in Save on, "
             "your own undressed look is written into your save.").markNew("0.15.6");
    m.info("Undressed Now", "How many people around you are undressed by this page, you included.", [] { return util::fmt("%zu", g_bare.size()); })
        .markNew("0.15.6");
    return id;
}
}  // namespace undress
