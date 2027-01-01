// Kerosene - Reveal Places (World): marks the game's known points of interest as discovered so gang hideouts,
// robbery locations and shops appear on the map without visiting them. Ported from the "Show all places" /
// "Undo shown places" feature of the VISE map-reveal mod (map-reveal.luau; place ids and the paced job method).
//
// MISC::_IS_DISCOVERED_CONTENT_LOCATION / MISC::_SET_DISCOVERED_CONTENT_LOCATION (0xABB2FEE2751F2952 /
// 0x480014E54CD33903) read and write the per-content-location discovered flag. The game applies sets with a delay:
// map-reveal.luau measured that setting 51 places in one tick left only 11 discovered at once, and 48 a minute later,
// so a job sets one place every 0.1 s, waits a second after the last one, checks them all and retries the ones that
// did not take, up to three rounds. The ids changed are kept in Kerosene\revealed_places.txt before anything is
// written, so Undo Revealed Places only touches places this feature changed, also after a crash or a new session.
#include "kerosene.h"
#include "place_reveal.h"

namespace reveal_places {
namespace {
constexpr uint64_t kIsDiscovered = 0xABB2FEE2751F2952ull;
constexpr uint64_t kSetDiscovered = 0x480014E54CD33903ull;
constexpr int kEveryMs = 100;
constexpr int kSettleMs = 1000;
constexpr int kRounds = 3;
bool g_busy = false;
std::vector<uint32_t> g_stored;
bool g_loaded = false;

std::wstring storePath() { return util::dataDir() + L"revealed_places.txt"; }

void loadStored() {
    if (g_loaded) return;
    g_loaded = true;
    g_stored = place_reveal_data::parseStored(util::readLines(storePath()));
}

bool saveStored() {
    if (util::writeFile(storePath(), place_reveal_data::formatStored(g_stored))) return true;
    util::log("reveal_places: could not write revealed_places.txt");
    return false;
}

bool available() {
    return game::nativeOk(kIsDiscovered) && game::nativeOk(kSetDiscovered);
}

bool discovered(uint32_t id) {
    return vh::invoke<BOOL>(kIsDiscovered, static_cast<int>(id)) != FALSE;
}

void setDiscovered(uint32_t id, bool on) {
    vh::invoke<void>(kSetDiscovered, static_cast<int>(id), on ? TRUE : FALSE);
}

void runJob(std::vector<uint32_t> todo, bool on) {
    const std::vector<uint32_t> original = todo;
    std::vector<uint32_t> left;
    for (int round = 1; round <= kRounds; ++round) {
        for (const uint32_t id : todo) {
            setDiscovered(id, on);
            WAIT(kEveryMs);
        }
        WAIT(kSettleMs);
        left.clear();
        for (const uint32_t id : todo)
            if (discovered(id) != on) left.push_back(id);
        util::log("reveal_places: round %d (%s): %d of %d left", round, on ? "show" : "undo", int(left.size()), int(original.size()));
        if (left.empty()) break;
        if (round < kRounds) todo = left;
    }
    if (!left.empty()) {
        std::string ids;
        for (size_t i = 0; i < left.size() && i < 20; ++i) {
            if (!ids.empty()) ids += ' ';
            ids += util::fmt("%08x", static_cast<unsigned>(left[i]));
        }
        util::log("reveal_places: %d places without effect: %s%s", int(left.size()), ids.c_str(), left.size() > 20 ? " ..." : "");
    }
    loadStored();
    g_stored = place_reveal_data::pruneStored(g_stored, left, on);
    saveStored();
    const int changed = int(original.size() - left.size());
    util::notify(on ? "%d of %d missing places shown" : "Undone: %d of %d places", changed, int(original.size()));
    g_busy = false;
}
}  // namespace

void show() {
    if (!available()) return util::notify("Reveal Places: this game build doesn't have the natives it needs");
    if (g_busy) return util::notify("Already updating places: give it a few seconds");
    loadStored();
    g_busy = true;
    if (!jobs::post("Showing places", [] {
            std::vector<uint32_t> todo;
            for (const uint32_t id : place_reveal_data::kPlaceIds)
                if (!discovered(id)) todo.push_back(id);
            if (todo.empty()) {
                util::notify("All known places are already on the map");
                g_busy = false;
                return;
            }
            const std::vector<uint32_t> before = g_stored;
            place_reveal_data::addStored(g_stored, todo);
            if (!saveStored()) {
                g_stored = before;
                util::notify("Reveal Places: could not save the undo list, stopped");
                g_busy = false;
                return;
            }
            util::notify("Showing %d places...", int(todo.size()));
            runJob(todo, true);
        }))
        g_busy = false;
}

void undo() {
    if (!available()) return util::notify("Reveal Places: this game build doesn't have the natives it needs");
    if (g_busy) return util::notify("Already updating places: give it a few seconds");
    loadStored();
    if (g_stored.empty()) return util::notify("Nothing to undo");
    const std::vector<uint32_t> stored = g_stored;
    g_busy = true;
    if (!jobs::post("Resetting places", [stored] {
            util::notify("Resetting %d places...", int(stored.size()));
            runJob(stored, false);
        }))
        g_busy = false;
}
}  // namespace reveal_places
