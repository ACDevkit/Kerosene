// Kerosene - Fitness: Jason's and Lucia's muscle and weight, the game's own fitness stats, read and set from the
// menu, with a Lock. The method is from worldsmith by worldsmithh and the worldsmith contributors (GPL-3.0-or-later, see
// its NOTICE.md; used as research, no code taken): which stats hold muscle and weight, and the game's body type table.
//
// The game keeps 37 int stats per story character (an array at +0xA8 of the same per-character object the Criminal Profile
// lives in, keyed by joaat("jason") / joaat("lucia")). Two are the fitness levels the game moves as
// you play and turns into a body type when the character next sleeps (worldsmith's finding):
//   stat 29  muscle, 0..100          stat 14  weight, 0..100
//   0x5BEA2E0B99571F5A (character, stat) -> int        reads one (worldsmith)
//   0xC9441974E6FA0BD7 (character, stat, value)        writes one and tells the ped its stats changed (found for Kerosene
//                                                       in 1.0.2.1: its handler writes the same array the reader reads)
// Body types: 0x27BFC989DE9F7B5B (joaat("player_jason" / "player_lucia"), type, BOOL* found) -> the type's entry in the
// game's table, whose muscle and weight are at +8 and +0xC (worldsmith); picking a type here sets those two stats.
// worldsmith wrote the body type straight into the ped's body state and made the game redress the character at once;
// Kerosene sets the stats the game's own scripts read, like Criminal Profile and Relationship: the value is the game's
// own, it stays in the save, and the game goes on moving it as you play unless Lock is on.
// UI fiber (fitness::tick from the main loop, menu callbacks).
#include "kerosene.h"

#include <cmath>
#include <cstring>

namespace fitness {
namespace {
constexpr uint64_t kGetStat = 0x5BEA2E0B99571F5Aull;
constexpr uint64_t kSetStat = 0xC9441974E6FA0BD7ull;
constexpr uint64_t kBodyType = 0x27BFC989DE9F7B5Bull;

constexpr uint32_t kKey[2] = {0x257E5BACu, 0x2FE5AF54u};   // joaat("jason"), joaat("lucia")
constexpr uint32_t kChar[2] = {0x072B3FF4u, 0xD058819Fu};  // joaat("player_jason"), joaat("player_lucia")
const char* const kWho[2] = {"Jason", "Lucia"};
constexpr int kMuscleStat = 29, kWeightStat = 14;
constexpr int kMaxTypes = 32;
constexpr double kLockEvery = 1.0;

struct Type { int muscle = 0, weight = 0; };
struct Character {
    int muscle = 0, weight = 0;   // the rows
    int type = 0;                 // the Body Type list's position
    bool lock = false;
    int lockMuscle = 0, lockWeight = 0;
    std::vector<Type> types;      // read from the game once
    bool typesRead = false;
};
Character g[2];
double g_nextLock = 0;

int clampStat(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }
int stat(int who, int index) { return vh::invoke<int>(kGetStat, kKey[who], index); }
void setStat(int who, int index, int v) { vh::invoke<void>(kSetStat, kKey[who], index, clampStat(v)); }
int muscle(int who) { return stat(who, kMuscleStat); }
int weight(int who) { return stat(who, kWeightStat); }
std::string whoName(int who) { return i18n::tr(kWho[who]); }

#if defined(_WIN32) && defined(_MSC_VER)
bool peek(uintptr_t a, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#else  // the simulator: no guarded reads, so no body types
bool peek(uintptr_t, void*, size_t) { return false; }
#endif

// The game's body types for this character, with the muscle and weight each one stands for.
const std::vector<Type>& types(int who) {
    Character& c = g[who];
    if (c.typesRead || !game::nativeOk(kBodyType)) return c.types;
    c.typesRead = true;
    for (int t = 0; t < kMaxTypes; ++t) {
        uint64_t found = 0;
        const uint64_t e = vh::invoke<uint64_t>(kBodyType, kChar[who], t, &found);
        int v[2] = {-1, -1};
        if (!(found & 0xFF) || e < 0x10000 || !peek(uintptr_t(e) + 8, v, sizeof v)) break;
        if (v[0] < 0 || v[0] > 100 || v[1] < 0 || v[1] > 100) break;
        c.types.push_back({v[0], v[1]});
    }
    util::log("fitness: %s has %d body types", kWho[who], int(c.types.size()));
    return c.types;
}

// The body type the stats stand for exactly, -1 when none does.
int typeOf(int who, int m, int w) {
    const auto& ts = types(who);
    for (size_t i = 0; i < ts.size(); ++i)
        if (ts[i].muscle == m && ts[i].weight == w) return int(i);
    return -1;
}

void relock(int who) {
    if (!g[who].lock) return;
    g[who].lockMuscle = muscle(who);
    g[who].lockWeight = weight(who);
}

void applyStat(int who, int index, int v) {
    if (!supported()) return util::notify("Fitness needs natives this game build doesn't have");
    setStat(who, index, v);
    relock(who);
    const int now = stat(who, index);
    util::log("fitness: %s stat %d -> %d: reads %d", kWho[who], index, clampStat(v), now);
    if (now != clampStat(v)) util::notify("%s's fitness didn't change (the game reports %d)", whoName(who).c_str(), now);
}

void applyType(int who, int index) {
    if (!supported()) return util::notify("Fitness needs natives this game build doesn't have");
    const auto& ts = types(who);
    if (index < 0 || index >= int(ts.size())) return util::notify("The game's body types didn't answer");
    setStat(who, kMuscleStat, ts[index].muscle);
    setStat(who, kWeightStat, ts[index].weight);
    relock(who);
    g[who].muscle = muscle(who);
    g[who].weight = weight(who);
    util::log("fitness: %s body type %d (muscle %d, weight %d): reads %d, %d", kWho[who], index, ts[index].muscle,
              ts[index].weight, g[who].muscle, g[who].weight);
    if (g[who].muscle == ts[index].muscle && g[who].weight == ts[index].weight)
        util::notify("%s: muscle %d, weight %d", whoName(who).c_str(), g[who].muscle, g[who].weight);
    else util::notify("%s's fitness didn't change (the game reports %d)", whoName(who).c_str(), g[who].muscle);
}

std::string nowText(int who) {
    static double next[2] = {0, 0};
    static std::string text[2];
    const double t = util::now();
    if (t < next[who]) return text[who];
    next[who] = t + 0.5;
    if (!supported()) return text[who] = "";
    const int m = muscle(who), w = weight(who);
    const int ty = typeOf(who, m, w);
    if (ty < 0) return text[who] = util::fmt(i18n::tr("muscle %d, weight %d").c_str(), m, w);
    return text[who] = util::fmt(i18n::tr("muscle %d, weight %d (type %d)").c_str(), m, w, ty);
}
}  // namespace

bool supported() {
    static const bool ok = game::nativeOk(kGetStat) && game::nativeOk(kSetStat);
    return ok;
}

std::string current(int who) { return who == 0 || who == 1 ? nowText(who) : std::string(); }

void tick(double now) {
    if (now < g_nextLock || (!g[0].lock && !g[1].lock)) return;
    g_nextLock = now + kLockEvery;
    if (!supported()) return;
    // Lock: the game moves both as you play; a locked character is put back within a second.
    for (int who = 0; who < 2; ++who) {
        if (!g[who].lock) continue;
        const int m = muscle(who), w = weight(who);
        if (m != g[who].lockMuscle) {
            util::log("fitness: %s's muscle went %d while locked: back to %d", kWho[who], m, g[who].lockMuscle);
            setStat(who, kMuscleStat, g[who].lockMuscle);
        }
        if (w != g[who].lockWeight) {
            util::log("fitness: %s's weight went %d while locked: back to %d", kWho[who], w, g[who].lockWeight);
            setStat(who, kWeightStat, g[who].lockWeight);
        }
    }
}

int buildMenu() {
    const int id = ui::create("Fitness", "fitness");
    ui::get(id).rebuild = [](ui::Menu& m) {
        const bool ok = supported();
        for (int who = 0; who < 2; ++who) {
            std::vector<std::string> typeNames;
            if (ok) {  // the rows start on what the game has now
                g[who].muscle = clampStat(muscle(who));
                g[who].weight = clampStat(weight(who));
                const auto& ts = types(who);
                for (size_t i = 0; i < ts.size(); ++i)
                    typeNames.push_back(util::fmt(i18n::tr("Type %d: muscle %d, weight %d").c_str(), int(i), ts[i].muscle, ts[i].weight));
                const int ty = typeOf(who, g[who].muscle, g[who].weight);
                if (ty >= 0) g[who].type = ty;
                if (g[who].type >= int(ts.size())) g[who].type = 0;
            }
            const std::string wn = whoName(who);
            const char* w = wn.c_str();
            m.info(util::fmt(i18n::tr("%s Now").c_str(), w), i18n::tr("This character's fitness as the game has it right now: muscle "
                   "and weight from 0 to 100, and the game's body type when they match one exactly."), [who] { return nowText(who); });
            if (!ok) m.na();
            m.integer(util::fmt(i18n::tr("%s's Muscle").c_str(), w), &g[who].muscle, 0, 100, 5, "%d",
                      i18n::tr("The game's own muscle level, from 0 to 100, set as you change it. The game moves it as you play; "
                               "the body follows when the character next sleeps."),
                      [who] { applyStat(who, kMuscleStat, g[who].muscle); });
            if (!ok) m.na();
            m.integer(util::fmt(i18n::tr("%s's Weight").c_str(), w), &g[who].weight, 0, 100, 5, "%d",
                      i18n::tr("The game's own weight level, from 0 to 100, set as you change it. The game moves it as you play; "
                               "the body follows when the character next sleeps."),
                      [who] { applyStat(who, kWeightStat, g[who].weight); });
            if (!ok) m.na();
            if (!typeNames.empty()) {
                m.list(util::fmt(i18n::tr("%s's Body Type").c_str(), w), &g[who].type, typeNames,
                       i18n::tr("The game's own body types, each a muscle and weight pair from the game's table. Pick one and "
                                "press Enter (A): both levels are set to it, and the body follows when the character next sleeps."))
                    .noWrap()
                    .onEnter([who] { applyType(who, g[who].type); });
                m.exp();
            }
            m.toggle(util::fmt(i18n::tr("Lock %s's Fitness").c_str(), w), &g[who].lock,
                     util::fmt(i18n::tr("Keeps %s's muscle and weight where they are now (or where you set them here) whatever you "
                               "do in game: the game's changes are undone within a second. Off: the game moves them again as you play.").c_str(), w),
                     [who] {
                         if (!g[who].lock) return;
                         if (!supported()) { g[who].lock = false; return; }
                         g[who].lockMuscle = muscle(who);
                         g[who].lockWeight = weight(who);
                         util::notify("%s's fitness locked: muscle %d, weight %d", whoName(who).c_str(), g[who].lockMuscle,
                                      g[who].lockWeight);
                     });
            if (!ok) m.na();
        }
    };
    return id;
}

}  // namespace fitness
