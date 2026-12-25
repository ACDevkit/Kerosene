// Kerosene - Make It My Personal Vehicle (EXP). Vehicle > Make It My Personal Vehicle hands the vehicle you're driving
// to the story's vehicle manager, as the character you play (Jason or Lucia), so the game itself makes it the personal
// vehicle: the registration is the game's own work, no garage value is written here.
// The manager is a field of the story services object (the one Wardrobe Anywhere finds). The game keeps two records: the
// vehicle equipped in the character's garage and the one the story tracks. The grant sets both, but the tracking can be
// left behind, so the garage is read again until both name this vehicle. It only waits: in four
// tests the vehicle was gone right after the game's own finishing call (0x3A1A82), until a save was loaded.
// The functions and layouts were found by the scripthook-vi project; this code is Kerosene's own.
// Build-specific: Xbox Series 1.0.2.1 only (see story_vm.h). No mission check is known: free roam only.
#include "kerosene.h"

#if defined(_WIN32) && defined(_MSC_VER)
#include "story_vm.h"

namespace personalVehicle {
namespace {
using storyVm::read;

constexpr uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;            // player_jason, player_lucia
constexpr uint32_t kJasonShort = 0x257E5BACu, kLuciaShort = 0x2FE5AF54u;  // jason, lucia
constexpr uint32_t kVehicles = 0x0E8E47D1;                                // the story's vehicle program
constexpr uint32_t kLists = 0xB6CB0CEB;
constexpr uint32_t kItems = 0x48391B87;
constexpr int kSerialDecor = 0x45EEBD7D;
constexpr uint32_t kGrantReason = 0x8DDD3E99;
constexpr DWORD kPollMs = 500, kTimeoutMs = 10000;
// Once the vehicle is sent, only the rounds that could read the game's answer count: a character switch hides it for
// several seconds. kGiveUpMs ends the wait anyway, the worker fiber has other jobs.
constexpr DWORD kAnswers = kTimeoutMs / kPollMs, kGiveUpMs = 30000;

bool g_running = false;

// Who you play, as the vehicle manager names them; 0: neither Jason nor Lucia.
uint32_t playing() {
    switch (uint32_t(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(0))) {
        case kJason: case kJasonShort: return kJason;
        case kLucia: case kLuciaShort: return kLucia;
        default: return 0;
    }
}

// game::npcSwitchBlocked without its on-foot rule.
const char* blocked() {
    if (!game::exists(game::me()) || ENTITY::IS_ENTITY_DEAD(game::me())) return "the story character is not ready";
    if (STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return "Wait for the character switch to finish";
    if (CAM::IS_SCREEN_FADED_OUT()) return "Wait for the loading screen to finish";
    return nullptr;
}

uint32_t serialOf(Vehicle v) {
    const int serial = DECORATOR::DECOR_GET_INT(v, kSerialDecor);
    return serial == -1 ? 0 : uint32_t(serial);
}

struct ItemId {
    uint64_t a = 0, b = 0;
    bool valid() const { return a || b; }
};

struct Session {
    uintptr_t image = 0;
    storyVm::Context script;
    uint32_t key = 0;

    // False when the call failed; storyVm::uncertain() is then true, or the program isn't loaded.
    bool call(uint32_t program, uint32_t offset, std::initializer_list<uint64_t> args, uint64_t* result = nullptr,
              uint32_t returns = 0) const {
        const auto owner = storyVm::importProgram(script.root, program);
        if (!owner) {
            util::log("Personal Vehicle: program %08X isn't loaded", program);
            return false;
        }
        storyVm::FunctionRef function{offset, 0, owner};
        return storyVm::call(image, script, &function, uint32_t(args.size()), args.begin(), returns, result,
                             "Personal Vehicle");
    }

    bool serves(uintptr_t manager) const {
        return storyVm::isType(manager, kVehicles, 0x4D1) && read<uint32_t>(manager + 0x124) == key;
    }

    // This character's vehicle manager, 0 when it isn't there or more than one could be it.
    uintptr_t manager() const {
        const auto type = storyVm::typeRecord(storyVm::importProgram(script.root, storyVm::kSharedStory), 0x41A,
                                              0xE9B5D96A49B84556ull);
        if (!type) return 0;
        const auto scan = storyVm::findObjects(image, {type});
        uintptr_t found = 0;
        bool several = false;
        for (const auto services : scan.objects) {
            auto candidate = read<uintptr_t>(services + 0x58);
            for (uintptr_t at = 8; !serves(candidate) && at < 0x200; at += 8) candidate = read<uintptr_t>(services + at);
            if (!serves(candidate)) continue;
            several |= found && found != candidate;
            found = candidate;
        }
        if (!found || several || !scan.complete)
            util::log("Personal Vehicle: manager not usable (services=%u found=%d several=%d complete=%d)",
                      unsigned(scan.objects.size()), found ? 1 : 0, several ? 1 : 0, scan.complete ? 1 : 0);
        return several || !scan.complete ? 0 : found;
    }

    // The serial `item` was registered with, when it's this character's and marked as the equipped vehicle; 0 otherwise.
    uint32_t equippedSerial(uint64_t garage, const ItemId& item) const {
        uint64_t entry = 0, known = 0;
        call(storyVm::kShared, 0x6F19F, {garage, item.a, item.b, reinterpret_cast<uint64_t>(&entry)}, &known, 1);
        if (!uint32_t(known) || !entry) return 0;
        uint64_t vehicle = 0;
        call(storyVm::kShared, 0x2756B9, {entry}, &vehicle, 1);
        if (!storyVm::isType(vehicle, kItems, 0x972) || read<uint32_t>(vehicle + 0x10) != key) return 0;
        constexpr uint32_t kEquipped = 1u << 11;
        return read<uint32_t>(vehicle + 0x24) & kEquipped ? read<uint32_t>(vehicle + 0x14) : 0;
    }

    // Every item of the garage. False when the game doesn't give the list.
    bool items(uint64_t garage, std::vector<ItemId>& out) const {
        uint64_t listed = 0, all = 0, size = 0;
        if (!call(storyVm::kShared, 0x612CD5, {garage, reinterpret_cast<uint64_t>(&all)}, &listed, 1) || !all) return false;
        if (!call(kLists, 0x81050, {all}, &size, 1)) return false;
        for (uint32_t n = 0; n < uint32_t(size); ++n) {
            uint64_t cells[8]{};  // a list element is eight cells, the item's id first
            if (!call(kLists, 0x810A2, {all, n}, cells, 8)) return false;
            out.push_back({cells[0], cells[1]});
        }
        return true;
    }

    // Finds the equipped vehicle; its serial stays 0 when there is none. False when the garage can't be read.
    bool equipped(uintptr_t manager, uint32_t& serial) const {
        uint64_t garage = 0, open = 0;
        call(kVehicles, 0x4C5B7, {manager, key, reinterpret_cast<uint64_t>(&garage), 0}, &open, 1);
        if (!uint32_t(open) || !garage) return false;
        uint64_t last[2]{};
        if (!call(storyVm::kShared, 0x6E0BD, {garage}, last, 2)) return false;
        // The last used item is the quick answer. It can be out of date (a loaded save), so the whole garage is the
        // other one.
        std::vector<ItemId> candidates;
        const ItemId remembered{last[0], last[1]};
        if (remembered.valid()) {
            if ((serial = equippedSerial(garage, remembered)) != 0) return true;
        }
        if (!items(garage, candidates)) return false;
        for (const ItemId& candidate : candidates) {
            if (!candidate.valid()) continue;
            if ((serial = equippedSerial(garage, candidate)) != 0) return true;
        }
        return !storyVm::uncertain() && !remembered.valid();  // remembered, yet found nowhere: don't guess
    }
};

struct Garage {
    bool readable = false;
    uint32_t equipped = 0;  // the serial of the vehicle equipped in the garage, 0: none
    uint32_t tracked = 0;   // the serial the story tracks as the personal vehicle, 0: none
};

Garage readGarage(const Session& s, uintptr_t manager) {
    Garage g;
    uint64_t tracked = 0;
    if (!s.call(kVehicles, 0x2373F9, {manager, s.key}, &tracked, 1)) return g;
    if (uint32_t(tracked) != UINT32_MAX) g.tracked = uint32_t(tracked);
    const auto now = s.manager();  // that call may have moved it
    g.readable = now && s.equipped(now, g.equipped);
    return g;
}

// Runs on the worker fiber. Returns what to tell the player.
const char* registerVehicle(Session s, Vehicle v) {
    const DWORD start = GetTickCount();
    bool sent = false;
    DWORD answers = 0;  // rounds since the grant that could read the garage
    const char* waiting = "Personal Vehicle: the game's vehicle manager is not ready";  // said when time runs out
    for (; answers < kAnswers && GetTickCount() - start < (sent ? kGiveUpMs : kTimeoutMs); WAIT(kPollMs)) {
        const bool here = !blocked() && playing() == s.key && game::exists(v);
        if (!sent && (!here || !game::driverSeat() || game::vehicle() != v))
            return "Personal Vehicle: stay at the wheel until it's done";
        if (!here) {
            if (!blocked() && playing() == s.key)  // sent, and only the vehicle is missing
                return "Personal Vehicle: the vehicle is gone; loading your save may bring it back";
            continue;
        }
        // The VM moves its objects: everything is found again at each round, and before a call that changes something.
        s.script = storyVm::current();
        const auto manager = s.script.shared ? s.manager() : 0;
        if (!manager) continue;
        const Garage g = readGarage(s, manager);
        if (storyVm::uncertain()) return "Personal Vehicle: the script call failed; restart the game";
        if (!g.readable) {
            if (!sent) waiting = "Personal Vehicle: the garage can't be read";
            continue;
        }
        if (sent) ++answers;
        const uint32_t serial = serialOf(v);  // 0 until the game registers it
        util::log("Personal Vehicle: vehicle=%08X equipped=%08X tracked=%08X sent=%d", serial, g.equipped, g.tracked,
                  sent ? 1 : 0);
        if (serial && serial == g.equipped) {
            if (g.tracked == serial)
                return sent ? "Personal Vehicle: this vehicle is now yours" : "Personal Vehicle: it's already yours";
            // Equipped, the tracking still behind: only wait.
            waiting = "Personal Vehicle: registered, but the game hasn't caught up; load your save";
            continue;
        }
        if (sent) continue;
        const auto now = s.manager();
        if (!now) continue;
        sent = true;
        waiting = "Personal Vehicle: the game didn't confirm it";
        if (!s.call(kVehicles, 0x3B079C, {now, v.a, v.b, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, kGrantReason}))
            return "Personal Vehicle: the script call failed; restart the game";
    }
    return sent && !answers ? "Personal Vehicle: couldn't check it; retry as the same character, in the same vehicle"
                            : waiting;
}
}  // namespace

void replace() {
    if (g_running) return;
    if (storyVm::uncertain()) return util::notify("Personal Vehicle: restart the game before retrying");
    Session s;
    s.image = reinterpret_cast<uintptr_t>(getGameBase());
    if (!storyVm::supported(s.image)) return util::notify("Personal Vehicle: unsupported game build");
    if (const char* why = blocked()) return util::notify("Personal Vehicle: %s", i18n::tr(why).c_str());
    s.key = playing();
    const auto me = game::me();
    if (!s.key || game::basePed() != me || !game::driverSeat())
        return util::notify("Personal Vehicle: drive the vehicle as Jason or Lucia in free roam");
    if (PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(s.key)) != me)
        return util::notify("Personal Vehicle: the story character is not ready");
    const Vehicle v = game::vehicle();
    g_running = jobs::post("Make It My Personal Vehicle", [s, v] {
        const char* outcome = registerVehicle(s, v);
        g_running = false;
        util::notify(outcome);
    });
}
}  // namespace personalVehicle
#else
namespace personalVehicle {
void replace() { util::notify("Personal Vehicle: unsupported game build"); }  // the simulator
}  // namespace personalVehicle
#endif
