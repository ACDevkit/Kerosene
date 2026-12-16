// Vehicle Doors for Kerosene. All callbacks run on the Kerosene UI fiber.
#define NOMINMAX
#include "kerosene_addon.h"
#include "natives.h"
#include <cstdio>

namespace {
enum class Position { Missing, Closed, Ajar, Open };
enum Mode { Auto, ForceOpen, ForceClosed };
const char* const modes[] = {"Auto", "Force Open", "Force Closed"};

struct Door {
    int index;
    const char* label;
    KeroItem item = 0;
    Position position = Position::Missing;
    Mode mode = Auto;
    double retryAt = 0, stableSince = 0;
    int corrections = 0;
};

// Build 1.0.2.1 orders the left doors first. Keep the menu in front/rear order.
// The passenger door on a two-door car is still slot 2. See docs/ADDONS.md.
Door doors[] = {{0, "Front Left"}, {2, "Front Right"}, {1, "Rear Left"},
                {3, "Rear Right"}, {4, "Hood"}, {5, "Trunk / Cargo"}};
const KeroseneApiV1* host;
KeroItem message, ignoreToggle, releaseButton, logButton;
enum class Notice { None, OnFoot, NoDoors };
Notice notice;
Ped driver, changedPed;
Vehicle displayed;
uint64_t model;
double now, nextPoll;
bool ignoreEnabled, checkExit, haveModel;

template <class... Args> void logInfo(const char* fmt, Args... args) {
    char line[256];
    std::snprintf(line, sizeof line, fmt, args...);
    host->log(host->context, KEROSENE_LOG_INFO, line);
}

Vehicle currentVehicle(Ped& player) {
    player = PLAYER::PLAYER_PED_ID();
    if (!player.valid() || !ENTITY::DOES_ENTITY_EXIST(player)) return {};
    const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(player, FALSE);
    if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return {};
    // The experiment applies while seated only. Stop controlling the door as soon as exit starts.
    if (checkExit && AITRANSPORT::IS_PED_EXITING_TRANSPORT(player, v)) return {};
    return v;
}

bool sameVehicle() {
    Ped player;
    return displayed.valid() && currentVehicle(player) == displayed && player == driver;
}

// The three unnamed queries are presence, damage and angle ratio. A negative
// sentinel covers absent, damaged and invalid slots. Never query a missing door's angle.
float angleOf(const Door& d) {
    if (!displayed.valid() || !_UNNAMED::_0x668E1BDBC2DA5019(displayed, d.index) ||
        VEHICLE::_0x1CCF9BB8A9653CFA(displayed, d.index)) return -1.f;
    const float angle = VEHICLE::_0x098A5D55219FEBD4(displayed, d.index);
    return angle >= 0.f && angle <= 1.f ? angle : -1.f;
}

Position positionOf(float angle) {
    if (angle < 0.f) return Position::Missing;
    if (angle <= 0.01f) return Position::Closed;
    return angle >= 0.99f ? Position::Open : Position::Ajar;
}

const char* stateName(Position p) {
    switch (p) {
    case Position::Closed: return "Closed";
    case Position::Ajar: return "Ajar";
    case Position::Open: return "Open";
    default: return "Unavailable";
    }
}

void report(const Door& d, const char* event, float angle) {
    logInfo("%s model=0x%016llX slot=%d (%s) mode=%s state=%s angle=%.3f",
            event, static_cast<unsigned long long>(model), d.index, d.label,
            modes[d.mode], stateName(positionOf(angle)), angle);
}

bool holding() {
    for (const Door& d : doors) if (d.mode != Auto) return true;
    return false;
}

// PCF_DontCloseVehicleDoor is documented for exit on 1.0.2.1. Its effect
// while seated is experimental. Only undo a false -> true change we made.
constexpr int dontClose = 546;
void restoreDriver() {
    if (!changedPed.valid()) return;
    const Ped original = changedPed;
    changedPed = {};
    if (!ENTITY::DOES_ENTITY_EXIST(original)) return;
    if (PED::GET_PED_CONFIG_FLAG(original, dontClose)) PED::SET_PED_CONFIG_FLAG(original, dontClose, FALSE);
    if (PED::GET_PED_CONFIG_FLAG(original, dontClose)) {
        host->log(host->context, KEROSENE_LOG_WARNING, "ignore: player flag 546 still set after restore");
        host->notify(host->context, "Ignore Open Doors could not restore the player setting.");
    } else logInfo("ignore: released player flag %d", dontClose);
}

void updateDriver() {
    const bool wanted = ignoreEnabled && (doors[0].mode == ForceOpen || doors[1].mode == ForceOpen);
    if (!wanted) { restoreDriver(); return; }
    if (PED::GET_PED_CONFIG_FLAG(driver, dontClose)) return;
    if (changedPed.valid()) {
        // The game has revoked our setting. Do not keep writing it back.
        changedPed = {};
        ignoreEnabled = false;
        host->item_set_toggle(host->context, ignoreToggle, 0);
        host->log(host->context, KEROSENE_LOG_WARNING, "ignore: game cleared player flag 546");
        return;
    }
    PED::SET_PED_CONFIG_FLAG(driver, dontClose, TRUE);
    if (PED::GET_PED_CONFIG_FLAG(driver, dontClose)) {
        changedPed = driver;
        logInfo("ignore: enabled player flag %d", dontClose);
    } else {
        ignoreEnabled = false;
        host->item_set_toggle(host->context, ignoreToggle, 0);
        host->notify(host->context, "The game declined Ignore Open Doors.");
    }
}

void release(Door& d) {
    d.mode = Auto;
    host->item_set_list(host->context, d.item, Auto);
}

void KEROSENE_CALL releaseAll(void*) {
    if (holding()) host->log(host->context, KEROSENE_LOG_INFO, "release: all doors returned to Auto");
    for (Door& d : doors) if (d.mode != Auto) release(d);
    if (ignoreEnabled) host->item_set_toggle(host->context, ignoreToggle, 0);
    ignoreEnabled = false;
    restoreDriver();
    nextPoll = 0;
}

void KEROSENE_CALL effectsOff(void*, const KeroEventV1*) { releaseAll(nullptr); }

void KEROSENE_CALL setIgnore(void*, int32_t value) {
    ignoreEnabled = value && sameVehicle();
    if (value && !ignoreEnabled) host->item_set_toggle(host->context, ignoreToggle, 0);
    updateDriver();
}

void KEROSENE_CALL snapshot(void*) {
    if (!sameVehicle()) return;
    for (const Door& d : doors) report(d, "snapshot", angleOf(d));
    host->notify(host->context, "Door states sent to ViceHook.log");
}

bool atTarget(const Door& d, Position p) {
    return p == (d.mode == ForceOpen ? Position::Open : Position::Closed);
}

void command(Door& d) {
    if (d.mode == ForceOpen) VEHICLE::SET_VEHICLE_DOOR_OPEN(displayed, d.index, FALSE, FALSE);
    else VEHICLE::SET_VEHICLE_DOOR_SHUT(displayed, d.index, FALSE);
    d.retryAt = now + 1.25; // give the animation time to finish
}

void KEROSENE_CALL selectMode(void* user, int32_t value) {
    Door& d = *static_cast<Door*>(user);
    nextPoll = 0;
    if (!sameVehicle()) {
        release(d); // the host has already moved the list to the new option
        releaseAll(nullptr);
        return;
    }
    const float angle = angleOf(d);
    if (angle < 0.f || value < Auto || value > ForceClosed) {
        release(d);
        updateDriver();
        return;
    }
    d.mode = static_cast<Mode>(value);
    d.corrections = 0;
    d.stableSince = now;
    d.retryAt = now;
    report(d, "request", angle);
    updateDriver();
    if (d.mode != Auto && !atTarget(d, positionOf(angle))) command(d);
}

// Leave a settled door alone. Stop fighting an obstruction or a repeated
// character animation after three corrections without three stable seconds.
void maintain(Door& d, float angle) {
    const Position p = positionOf(angle);
    if (d.mode == Auto) return;
    if (p == Position::Missing) {
        report(d, "unavailable", angle);
        release(d);
        return;
    }
    if (p != d.position) report(d, "observed", angle);
    if (atTarget(d, p)) {
        if (p != d.position) d.stableSince = now;
        if (now - d.stableSince >= 3.0) d.corrections = 0;
        return;
    }
    if (now < d.retryAt) return;
    if (d.corrections >= 3) {
        report(d, "released after repeated resistance", angle);
        release(d);
        host->notify(host->context, "Door resisted control. Returned to Auto.");
        return;
    }
    ++d.corrections;
    report(d, "correction", angle);
    command(d);
}

void updateRow(Door& d, Position p) {
    if (p == d.position) return;
    void* c = host->context;
    const bool visible = p != Position::Missing;
    if (visible != (d.position != Position::Missing)) host->item_set_visible(c, d.item, visible);
    if (visible) {
        char label[64];
        std::snprintf(label, sizeof label, "%s  [%s]", d.label, stateName(p));
        host->item_set_label(c, d.item, label);
    }
    d.position = p;
}

void KEROSENE_CALL tick(void*, double dt) {
    now += dt;
    void* c = host->context;
    const bool menu = (host->get_state(c) & KEROSENE_STATE_MENU_OPEN) != 0;
    if (!menu && !holding()) {
        if (ignoreEnabled) releaseAll(nullptr);
        displayed = {};
        nextPoll = 0;
        return;
    }
    if (now < nextPoll) return;
    Ped player;
    const Vehicle current = currentVehicle(player);
    if (displayed != current || driver != player) {
        releaseAll(nullptr);
        driver = player;
        displayed = current;
        // Read the complete 64-bit model key, as Kerosene's game::modelOf does.
        model = current.valid() && haveModel ? vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, current) : 0;
    }
    nextPoll = now + 0.1;
    bool any = false;
    for (Door& d : doors) {
        if (!menu && d.mode == Auto) continue;
        const float angle = angleOf(d);
        maintain(d, angle);
        updateRow(d, positionOf(angle));
        any |= d.position != Position::Missing;
    }
    if (changedPed.valid()) updateDriver();
    if (!menu) return;
    const Notice next = any ? Notice::None : displayed.valid() ? Notice::NoDoors : Notice::OnFoot;
    if (notice == next) return;
    if (next != Notice::None)
        host->item_set_label(c, message, next == Notice::OnFoot ? "Get in a vehicle" : "No operable doors");
    host->item_set_visible(c, message, !any);
    host->item_set_visible(c, releaseButton, any);
    host->item_set_visible(c, logButton, any);
    if (ignoreToggle) host->item_set_visible(c, ignoreToggle, any);
    notice = next;
}

bool supported() {
    const uint64_t required[] = {
        0x6471F11FF69D8A77ull, 0xD1F0E9882BD42914ull, 0xE5D157829F6B52FEull, // player, entity, vehicle
        0x668E1BDBC2DA5019ull, 0x1CCF9BB8A9653CFAull, 0x098A5D55219FEBD4ull, // presence, damage, angle
        0x5B98DBEDAAF31C6Dull, 0xE02F15F695C3DB46ull                        // open, shut
    };
    for (uint64_t id : required) if (!nativeExists(id)) return false;
    return true;
}
} // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    std::snprintf(out->id, sizeof out->id, "vehicle-doors");
    std::snprintf(out->name, sizeof out->name, "Vehicle Doors");
    std::snprintf(out->version, sizeof out->version, "0.2.0");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(api, get_state))
        return KEROSENE_UNSUPPORTED_ABI;
    host = api;
    void* c = api->context;
    const KeroMenu page = api->menu_create(c, "Vehicle Doors");
    if (!page) return KEROSENE_ERROR;
    if (!supported()) {
        return api->add_info(c, page, "Door controls unavailable", "Check your game build and ViceHook version.",
                             nullptr, nullptr) ? KEROSENE_OK : KEROSENE_ERROR;
    }
    displayed = driver = changedPed = {};
    now = nextPoll = 0;
    notice = Notice::OnFoot;
    ignoreEnabled = false;
    ignoreToggle = 0;
    checkExit = nativeExists(0x9FEA8FB799F9C643ull);
    haveModel = nativeExists(0x6DEF2C9A2589560Cull);
    message = api->add_info(c, page, "Get in a vehicle", "Only intact door slots reported by the vehicle are shown.",
                            nullptr, nullptr);
    if (!message) return KEROSENE_ERROR;
    for (Door& d : doors) {
        d.position = Position::Missing;
        d.mode = Auto;
        char help[128];
        std::snprintf(help, sizeof help,
                      "Slot %d. Left/right sets the target. Brackets show the actual position. Auto releases control.", d.index);
        d.item = api->add_list(c, page, d.label, help, modes, 3, Auto, selectMode, &d);
        if (!d.item || api->item_set_visible(c, d.item, 0) != KEROSENE_OK) return KEROSENE_ERROR;
    }
    if (api->game_build == 1794606036u && nativeExists(0x376D4AEC811ACEE7ull) && nativeExists(0x40BE3B9CE6EC01B3ull)) {
        ignoreToggle = api->add_toggle(c, page, "Ignore Open Doors",
            "Experimental. Try to stop the player closing a forced-open front door while seated. Released on exit.", 0, setIgnore, nullptr);
        if (!ignoreToggle || api->item_set_visible(c, ignoreToggle, 0) != KEROSENE_OK) return KEROSENE_ERROR;
    }
    releaseButton = api->add_action(c, page, "Release All", "Return every door to Auto and turn off Ignore Open Doors.",
                                    releaseAll, nullptr);
    logButton = api->add_action(c, page, "Log Door States", "Write this vehicle's six slot readings to ViceHook.log.",
                                snapshot, nullptr);
    if (!releaseButton || !logButton || api->item_set_visible(c, releaseButton, 0) != KEROSENE_OK ||
        api->item_set_visible(c, logButton, 0) != KEROSENE_OK ||
        !api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, effectsOff, nullptr)) return KEROSENE_ERROR;
    return api->register_tick(c, tick, nullptr);
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() {
    restoreDriver();
    host = nullptr;
}
}
