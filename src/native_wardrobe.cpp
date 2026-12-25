// Kerosene - Wardrobe Anywhere (0.14.1, EXP; Solilord's pull request #206, written with Codex's help as its author says).
// Wardrobe > Wardrobe Anywhere opens the game's own wardrobe where you stand, as Jason or Lucia: its outfits and its
// vehicle trunk storage, the same screen a safehouse wardrobe opens, with nothing of Kerosene's own in between. It finds
// the story script's wardrobe controller in the script heap (the one story000 creates when the game loads, so it isn't
// only near a safehouse: D-E-N-U's report on the PR), prepares its provider once if needed, and calls the game's script
// function that starts a wardrobe session, on the story script's thread, with your position and your character.
// Build-specific: Xbox Series 1.0.2.1 only (the script-call entry's bytes checked first); the offsets agree with
// ViceHook's own patterns (script_call game+0x3DE1F10, young_space +0xABCE178, old_space +0xABCE1E8). Refused in a
// vehicle, as a non-story ped, while a switch, death or loading screen blocks you, or with a session already open;
// after an uncertain script call it stays off until the game restarts. No mission check is known: free roam only.
// Windows (MSVC) only: it reads the TLS slots and guards the call with SEH, which the Linux simulator can't build.
#include "kerosene.h"
#include "undo.h"

#if defined(_WIN32) && defined(_MSC_VER)
#include <array>
#include <cmath>
#include <cstring>

#include "story_vm.h"

namespace nativeWardrobe {
namespace {
// Verified against Xbox Series 1.0.2.1 / build 1794606036 under Vodka. The story VM helpers live in story_vm.cpp.
using storyVm::importProgram;
using storyVm::kObjectTypeMask;
using storyVm::kSharedStory;
using storyVm::read;
using storyVm::typeRecord;
using ScriptContext = storyVm::Context;
constexpr uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;
constexpr uint32_t kStart = 0x167C57;
constexpr uint32_t kPrepareProvider = 0x65CCB5;
constexpr uintptr_t kProvider = 0x128;

struct ControllerSearch {
    uintptr_t controller = 0;
    bool storyOwned = false;
};

ControllerSearch findController(uintptr_t image, ScriptContext script) {
    const auto type = typeRecord(script.shared, 0x1BFF, 0x3EDA3A7ABD0045D0ull);
    if (!type) return {};
    // story000:04F44D creates the controller and :050969 stores it in the story services object.
    const auto ownerType = typeRecord(importProgram(script.root, kSharedStory), 0x41A, 0xE9B5D96A49B84556ull);
    const auto scan = storyVm::findObjects(image, {type, ownerType});
    uintptr_t controller = 0;
    uintptr_t storyController = 0;
    unsigned controllers = 0;
    unsigned storyOwners = 0;
    for (const auto object : scan.objects) {
        if ((read<uint64_t>(object) & kObjectTypeMask) == type) {
            ++controllers;
            controller = object;
            continue;
        }
        const auto owned = read<uintptr_t>(object + 0x88);
        if (owned && (read<uint64_t>(owned) & kObjectTypeMask) == type) {
            ++storyOwners;
            storyController = owned;
        }
    }
    const auto selected = storyOwners == 1 ? storyController : controllers == 1 ? controller : 0;
    util::log("Wardrobe Anywhere: controllers=%u storyOwners=%u provider=%d complete=%d readFailures=%u",
              controllers, storyOwners, selected && read<uintptr_t>(selected + kProvider) ? 1 : 0,
              scan.complete ? 1 : 0, scan.readFailures);
    if (!scan.complete || storyOwners > 1) return {};
    return {selected, storyOwners == 1};
}

uintptr_t g_controller = 0, g_controllerType = 0;
double g_opened = -1e9;
}  // namespace

// 0.15.0: is the game's wardrobe open, by Wardrobe Anywhere or by the game itself? Only asked while an addon dresses a lead. Four
// reads in 0.25 s. The controller is looked for (a search in the script heap) when it isn't where it was, and now and then
// while a session is on, since what's left of a moved one would stay "open".
bool session() {
    static bool on = false;
    static double next = 0, findAt = 0;
    static Ped who;
    const double now = util::now();
    // Another character or a loaded save: the controller can be a new one, and the old one's memory still look like it
    if (const Ped me = game::me(); game::exists(me) && !(me == who)) who = me, g_controller = 0, findAt = 0, on = false;
    if (now < g_opened + 5) return findAt = 0, on = true;  // it's starting
    if (now < next) return on;
    next = now + 0.25;
    const auto there = [] { return g_controller && (read<uint64_t>(g_controller) & kObjectTypeMask) == g_controllerType; };
    if (now >= findAt && (on || !there())) {
        findAt = now + 30;
        const auto image = reinterpret_cast<uintptr_t>(getGameBase());
        const auto script = image && getGameVersion() == storyVm::kBuild ? storyVm::current() : ScriptContext{};
        if (const auto type = typeRecord(script.shared, 0x1BFF, 0x3EDA3A7ABD0045D0ull)) {
            if (const auto found = findController(image, script).controller) g_controller = found, g_controllerType = type;
            else if (!on) findAt = now + 300;  // the search takes a while, and it isn't there
        }
    }
    return on = there() && (read<uintptr_t>(g_controller + 0x68) || read<uintptr_t>(g_controller + 0x130));
}

void open() {
    const auto me = game::me();
    if (storyVm::uncertain()) return util::notify("Wardrobe Anywhere: restart the game before retrying");
    const auto image = reinterpret_cast<uintptr_t>(getGameBase());
    if (!storyVm::supported(image))
        return util::notify("Wardrobe Anywhere: unsupported game build");
    if (!game::exists(me) || game::basePed() != me || game::exists(game::vehicle()))
        return util::notify("Wardrobe Anywhere: use Jason or Lucia on foot in free roam");
    // Reuse the existing, known-native guard for death, character switching, fading and vehicles.
    // No reliable mission-state check is known here; use this experimental action in free roam only.
    // 0.14.1: says why (a loading screen, a switch...), as the Model Changer does, not only "wait"
    if (const char* why = game::npcSwitchBlocked())
        return util::notify("Wardrobe Anywhere: %s", i18n::tr(why).c_str());
    const auto character = uint32_t(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(0));
    if (character != kJason && character != kLucia)
        return util::notify("Wardrobe Anywhere: use Jason or Lucia on foot in free roam");
    const auto storyPed = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(character));
    if (!game::exists(storyPed) || storyPed != me)
        return util::notify("Wardrobe Anywhere: the story character is not ready");
    // 0.15.0: it can save what they wear, and that must not be an addon's
    undo::playerDresses();
    if (!undo::ownLook()) return util::notify("Wardrobe Anywhere: your own clothes are coming back on first. Try again in a moment");
    const auto script = storyVm::current();
    if (!script.shared) return util::notify("Wardrobe Anywhere: the story script is not ready");
    const auto search = findController(image, script);
    auto controller = search.controller;
    if (!controller)
        return util::notify("Wardrobe Anywhere: the wardrobe controller is not ready");
    if (read<uintptr_t>(controller + 0x68) || read<uintptr_t>(controller + 0x130))
        return util::notify("Wardrobe Anywhere: a wardrobe session is already active");

    const auto position = game::coords(me);
    const auto heading = game::heading(me);
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) || !std::isfinite(heading))
        return util::notify("Wardrobe Anywhere: player position unavailable");

    if (!read<uintptr_t>(controller + kProvider)) {
        if (!search.storyOwned) return util::notify("Wardrobe Anywhere: the wardrobe controller is not ready");
        // shared:85514E calls this initializer with true before a wardrobe interaction.
        storyVm::FunctionRef prepare{kPrepareProvider, 0, script.shared};
        const uint64_t prepareArgs[]{controller, 1};
        uint64_t ready = 0;
        if (!storyVm::call(image, script, &prepare, 2, prepareArgs, 1, &ready, "Wardrobe Anywhere"))
            return util::notify("Wardrobe Anywhere: the script call failed; restart the game");
        util::log("Wardrobe Anywhere: story provider initialized, ready=%d", ready ? 1 : 0);
        // Preparing may allocate in the moving VM heap. Resolve the owner again before using the controller.
        if (!ready) return util::notify("Wardrobe Anywhere: the wardrobe controller is not ready");
        const auto refreshed = findController(image, script);
        if (!refreshed.storyOwned || !read<uintptr_t>(refreshed.controller + kProvider))
            return util::notify("Wardrobe Anywhere: the wardrobe controller is not ready");
        controller = refreshed.controller;
    }
    // The controller copies six VM cells and sets bit 0x80 in the second word of cell 2.
    // Stock wardrobe traces on this build agree on the non-spatial words except word 6,
    // which is the persistent-character hash of the active lead (Jason or Lucia).
    const std::array<float, 5> location{position.x, position.y, position.z, position.x, heading};
    std::array<uint32_t, 12> payload{0, 0, 0, 0, 0, 0x52, character, 0xA5B6815E,
                                     0x2E2FE61D, 0x402D9168, 0xBEB3B646, 0};
    std::memcpy(payload.data(), location.data(), sizeof(location));
    uint64_t args[9]{controller, 2};
    std::memcpy(args + 2, payload.data(), sizeof(payload));  // argument 8 stays null, selecting the game's task creation path
    uint64_t result{};
    storyVm::FunctionRef function{kStart, 0, script.shared};
    g_controller = controller, g_controllerType = read<uint64_t>(controller) & kObjectTypeMask, g_opened = util::now();
    if (!storyVm::call(image, script, &function, 9, args, 1, &result, "Wardrobe Anywhere"))
        return util::notify("Wardrobe Anywhere: the script call failed; restart the game");
    logLine("[Kerosene] Wardrobe Anywhere: wardrobe initialization returned");
    ui::close();
}
}  // namespace nativeWardrobe
#else
namespace nativeWardrobe {
void open() { util::notify("Wardrobe Anywhere: unsupported game build"); }  // the simulator
bool session() { return false; }
}  // namespace nativeWardrobe
#endif
