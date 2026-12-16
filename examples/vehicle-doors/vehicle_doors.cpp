// Vehicle Doors for Kerosene. All callbacks run on the Kerosene UI fiber.
#define NOMINMAX
#include "kerosene_addon.h"
#include "natives.h"
#include <cstdio>

namespace {
enum class Position { Missing, Closed, Ajar, Open };
struct Door {
    int index;
    const char* label;
    KeroItem item = 0;
    Position position = Position::Missing;
};

// Script slots can have gaps. The physical part used by a slot depends on the model.
Door doors[] = {{0, "Front Left"}, {1, "Front Right"}, {2, "Rear Left"},
                {3, "Rear Right"}, {4, "Hood"}, {5, "Trunk / Cargo"}};
const KeroseneApiV1* host;
KeroItem message;
Vehicle displayed;
enum class Notice { None, OnFoot, NoDoors };
Notice notice;
double untilRefresh;

Vehicle currentVehicle() {
    const Ped player = PLAYER::PLAYER_PED_ID();
    if (!player.valid() || !ENTITY::DOES_ENTITY_EXIST(player)) return {};
    const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(player, FALSE);
    return v.valid() && ENTITY::DOES_ENTITY_EXIST(v) ? v : Vehicle{};
}

// ViceHook leaves these three queries unnamed. See VISE's vehicle-physics-controls
// notes for 1.0.2.1, linked in docs/ADDONS.md. Never request an angle for a missing door.
Position readDoor(Vehicle v, int index) {
    if (!v.valid() || !_UNNAMED::_0x668E1BDBC2DA5019(v, index) ||
        VEHICLE::_0x1CCF9BB8A9653CFA(v, index)) return Position::Missing;
    const float angle = VEHICLE::_0x098A5D55219FEBD4(v, index);
    if (!(angle >= 0.0f && angle <= 1.0f)) return Position::Missing;
    if (angle <= 0.01f) return Position::Closed;
    return angle >= 0.99f ? Position::Open : Position::Ajar;
}

void refresh() {
    void* c = host->context;
    displayed = currentVehicle();
    bool any = false;
    for (Door& door : doors) {
        const Position now = readDoor(displayed, door.index);
        const bool visible = now != Position::Missing;
        any |= visible;
        if (now == door.position) continue;
        if (visible != (door.position != Position::Missing))
            host->item_set_visible(c, door.item, visible);
        if (visible) {
            const char* status = now == Position::Closed ? "Closed" : now == Position::Open ? "Open" : "Ajar";
            char label[64];
            std::snprintf(label, sizeof label, "%s  [%s]", door.label, status);
            host->item_set_label(c, door.item, label);
        }
        door.position = now;
    }
    const Notice next = any ? Notice::None : displayed.valid() ? Notice::NoDoors : Notice::OnFoot;
    if (next != notice) {
        if (next != Notice::None)
            host->item_set_label(c, message, next == Notice::OnFoot ? "Get in a vehicle" : "No operable doors");
        host->item_set_visible(c, message, next != Notice::None);
        notice = next;
    }
}

void KEROSENE_CALL toggleDoor(void* user) {
    const Door& door = *static_cast<Door*>(user);
    const Vehicle v = currentVehicle();
    // The player or door can change between painting a row and selecting it.
    // Never redirect an old selection to a different vehicle or reverse the intended action.
    if (v.valid() && v == displayed && door.position != Position::Missing) {
        const Position now = readDoor(v, door.index);
        if (now != Position::Missing && (now == Position::Closed) == (door.position == Position::Closed)) {
            if (now == Position::Closed) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, door.index, FALSE, FALSE);
            else VEHICLE::SET_VEHICLE_DOOR_SHUT(v, door.index, FALSE);
        }
    }
    untilRefresh = 0.0;
}

void KEROSENE_CALL tick(void*, double dt) {
    if (!(host->get_state(host->context) & KEROSENE_STATE_MENU_OPEN)) {
        untilRefresh = 0.0;
        displayed = {};
        return;
    }
    untilRefresh -= dt;
    if (untilRefresh > 0.0) return;
    untilRefresh = 0.1;
    refresh();
}

bool supported() {
    const uint64_t required[] = {
        0x6471F11FF69D8A77ull, 0xD1F0E9882BD42914ull, 0xE5D157829F6B52FEull, // player, entity, vehicle
        0x668E1BDBC2DA5019ull, 0x1CCF9BB8A9653CFAull, 0x098A5D55219FEBD4ull, // presence, damage, angle
        0x5B98DBEDAAF31C6Dull, 0xE02F15F695C3DB46ull                        // open, shut
    };
    for (uint64_t id : required)
        if (!nativeExists(id)) return false;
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
    std::snprintf(out->version, sizeof out->version, "0.1.0");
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
    displayed = {};
    untilRefresh = 0.0;
    notice = Notice::OnFoot;
    message = api->add_info(c, page, "Get in a vehicle", "Only intact door slots reported by the vehicle are shown.",
                            nullptr, nullptr);
    if (!message) return KEROSENE_ERROR;
    for (Door& door : doors) {
        door.position = Position::Missing;
        char help[128];
        std::snprintf(help, sizeof help,
                      "Slot %d. Select to open or close. Ajar doors close. Door locations vary by model.", door.index);
        door.item = api->add_action(c, page, door.label, help, toggleDoor, &door);
        if (!door.item || api->item_set_visible(c, door.item, 0) != KEROSENE_OK) return KEROSENE_ERROR;
    }
    return api->register_tick(c, tick, nullptr);
}
}
