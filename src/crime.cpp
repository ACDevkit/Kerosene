// Kerosene - Crime (Player > Crime, 0.15.1): what the people around you make of a crime, and how soon the police hear.
//
// The three options are Menyoo's (menyoo-dx12 4.3.1, MIT, Copyright (c) 2026 joeplenty, src/hook.rs: see
// release/THIRD-PARTY.txt), which calls the game's functions; here a native does it where there is one. What each rests
// on was read in the 1.0.2.1 executable:
//
//   No Civilian Panic   SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME, every frame: all the game's shocking events (a gun in sight,
//                       shots, crashes, bodies) ask one test whom they concern, and it says nobody while the native's
//                       switch is set. Being aimed at or hurt isn't one of them. The game clears the switch where the
//                       update of its scripts starts; frames between two updates leave it as it is. Everyone Ignores
//                       You (player.cpp) makes the same call and blocks reactions altogether; as there, Peds Flee From
//                       You goes first.
//   No Witnesses        ped flag 113 (CantWitnessCrimes) on the people near you: EVENT_CRIME_WITNESSED passes over
//                       whoever has it.
//   Police Delay        no native for it: the shortest and the longest time a witness takes to report a crime, in the
//                       game's crime report settings, and the age at which a crime isn't reported any more, which has to
//                       stay above them. Written only while the two instructions that read them are 1.0.2.1's.
#include "kerosene.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace crime {
namespace {
bool g_noPanic = false, g_noWitnesses = false;
int g_delay = 0;  // Police Delay: an index into kDelays
double g_next = 0;

// ---- No Witnesses ------------------------------------------------------------------------------------------------------
constexpr int kCantWitness = 113;  // the number is this build's
std::vector<Ped> g_blind;          // the people who have the flag from Kerosene; one who had it already isn't touched

bool witnessesSupported() {
    return getGameVersion() == KEROSENE_GAME_BUILD && game::nativeOk(0x376D4AEC811ACEE7ull) && game::nativeOk(0x40BE3B9CE6EC01B3ull);
}
void blind() {
    g_blind.erase(std::remove_if(g_blind.begin(), g_blind.end(), [](const Ped& p) { return !game::exists(p); }), g_blind.end());
    for (const Ped& p : game::nearbyPeds(100.f, 256)) {  // a crowd too, not only the nearest few
        if (std::find(g_blind.begin(), g_blind.end(), p) != g_blind.end() || PED::GET_PED_CONFIG_FLAG(p, kCantWitness)) continue;
        PED::SET_PED_CONFIG_FLAG(p, kCantWitness, TRUE);
        g_blind.push_back(p);
    }
}
void unblind() {
    for (const Ped& p : g_blind)
        if (game::exists(p)) PED::SET_PED_CONFIG_FLAG(p, kCantWitness, FALSE);
    g_blind.clear();
}

// ---- Police Delay: the crime report settings, in milliseconds ----------------------------------------------------------
constexpr const char* kDelayNames[] = {"Game's Own", "10 s", "30 s", "1 min", "2 min", "5 min"};
constexpr int kDelays[] = {0, 10000, 30000, 60000, 120000, 300000};
constexpr uint32_t kTooOld = 0x7F03280, kShortest = 0x7F0328C, kLongest = 0x7F03290;  // three int32 in the game's image
struct Code { uint32_t at; uint8_t bytes[8]; };
constexpr Code kReaders[] = {{0x5BDC37B, {0xC5, 0xFA, 0x7E, 0x05, 0x09, 0x6F, 0x32, 0x02}},   // vmovq xmm0, [kShortest] (both)
                             {0x193FF9B, {0x3B, 0x05, 0xDF, 0x32, 0x5C, 0x06, 0x0F, 0x86}}};  // cmp eax, [kTooOld]; jbe
struct Times { int32_t tooOld = 0, shortest = 0, longest = 0; };
bool same(const Times& a, const Times& b) { return a.tooOld == b.tooOld && a.shortest == b.shortest && a.longest == b.longest; }

// Guarded in the game (no C++ objects in these: SEH rules); in the simulator the image is a test's.
#if defined(_WIN32) && defined(_MSC_VER)
uintptr_t image() { return reinterpret_cast<uintptr_t>(getGameBase()); }
bool peek(uint32_t rva, void* to, size_t n) {
    bool ok = false;
    __try {
        memcpy(to, reinterpret_cast<const void*>(image() + rva), n);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return ok;
}
bool poke(uint32_t rva, int32_t v) {
    bool ok = false;
    __try {
        *reinterpret_cast<volatile int32_t*>(image() + rva) = v;
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return ok;
}
#else
uint8_t* g_testImage = nullptr;
uintptr_t image() { return reinterpret_cast<uintptr_t>(g_testImage); }
bool peek(uint32_t rva, void* to, size_t n) { return g_testImage && memcpy(to, g_testImage + rva, n); }
bool poke(uint32_t rva, int32_t v) { return g_testImage && memcpy(g_testImage + rva, &v, sizeof v); }
#endif

bool delaySupported() {
    if (getGameVersion() != KEROSENE_GAME_BUILD || !image()) return false;
    uint8_t now[8];
    for (const Code& c : kReaders)
        if (!peek(c.at, now, sizeof now) || memcmp(now, c.bytes, sizeof now)) return false;
    return true;
}
bool readTimes(Times* t) { return peek(kTooOld, &t->tooOld, 4) && peek(kShortest, &t->shortest, 4) && peek(kLongest, &t->longest, 4); }
// In an order that never has the shortest above the longest, or a crime too old before anybody could report it.
void writeTimes(const Times& t, bool longer) {
    const bool ok = longer ? poke(kTooOld, t.tooOld) && poke(kLongest, t.longest) && poke(kShortest, t.shortest)
                           : poke(kShortest, t.shortest) && poke(kLongest, t.longest) && poke(kTooOld, t.tooOld);
    util::log("crime: a witness reports after %d to %d ms, not at all after %d ms%s", t.shortest, t.longest, t.tooOld, ok ? "" : " (not written)");
}

bool g_held = false;    // Kerosene's times are in the settings...
Times g_own, g_set;     // ...these were the game's own, and these are Kerosene's
void giveBackDelay() {
    Times now;
    if (g_held && readTimes(&now) && same(now, g_set)) writeTimes(g_own, g_own.longest > now.longest);
    g_held = false;
}
void holdDelay() {
    const int ms = kDelays[g_delay];
    if (!ms) return giveBackDelay();
    Times now;
    if (!delaySupported() || !readTimes(&now)) return;
    const Times own = g_held && same(now, g_set) ? g_own : now;  // others than Kerosene's: the game (re)read its settings
    if (own.tooOld <= 0 || own.shortest < 0 || own.longest < own.shortest || own.longest > 3600000) return;  // not read yet
    Times want;  // Menyoo's rule: up to a fifth more, 10 s at most, and 5 s left before the crime is too old
    want.shortest = ms;
    want.longest = ms + std::min(ms / 5, 10000);
    want.tooOld = std::max(own.tooOld, want.longest + 5000);
    if (!same(now, want)) writeTimes(want, want.longest > now.longest);
    g_own = own;
    g_set = want;
    g_held = true;
}

void giveBack() {  // also before a plugin reload (util::onPluginUnload): natives allowed, nothing waits
    unblind();
    giveBackDelay();
}
}  // namespace

void reset() {
    g_noPanic = g_noWitnesses = false;
    g_delay = 0;
    giveBack();
}

void tick(double now) {
    if (g_noPanic && !world::pedsFlee()) EVENT::SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME();
    if (now < g_next) return;
    g_next = now + 0.5;
    if (g_noWitnesses) blind();
    else if (!g_blind.empty()) unblind();
    if (g_delay || g_held) holdDelay();
}

int buildMenu() {
    const int id = ui::create("Crime");
    ui::get(id).toggle("No Civilian Panic", &g_noPanic, "People around you stay calm at what they see and hear: a gun in your "
                       "hand, shots, crashes, bodies. Whoever you aim at or hurt still reacts.").markNew("0.15.1");
    if (game::nativeOk(0xB1B1B1967B66B052ull)) ui::get(id).exp(); else ui::get(id).na();
    ui::get(id).toggle("No Witnesses", &g_noWitnesses, "People within 100 m can't witness a crime, so nobody calls the "
                       "police. They still run from you or fight back.").markNew("0.15.1");
    if (witnessesSupported()) ui::get(id).exp(); else ui::get(id).na();
    ui::get(id).list("Police Delay", &g_delay, {std::begin(kDelayNames), std::end(kDelayNames)}, "How long somebody who "
                     "saw a crime takes to report it. Police who see it themselves don't wait.").markNew("0.15.1");
    if (delaySupported()) ui::get(id).exp(); else ui::get(id).na();
    util::onPluginUnload(&giveBack);
    return id;
}

#if !(defined(_WIN32) && defined(_MSC_VER))
void setTestImage(void* p) { g_testImage = static_cast<uint8_t*>(p); }  // simulator only
#endif
}  // namespace crime
