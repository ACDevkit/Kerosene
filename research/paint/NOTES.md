# Vehicle paint & mods research (started 2026-12-04, game 1.0.2.1)

## What's known before the in-game trace
- No GTA V-style colour setter exists: the game's native handlers are laid out in name order, and nothing with
  (vehicle, int, int) sits where SET_VEHICLE_COLOURS / SET_VEHICLE_CUSTOM_*_COLOUR would sort. The unnamed
  natives in that gap all take (vehicle, bool) (disassembly shows `!= 0`), so they're switches, not colours.
- 6,829 natives, ~4,700 unnamed (ScriptHook VI NativeDB). "No native" means "not named yet".
- Getters that do exist: GET_VEHICLE_COLOURS 0x9CD285459F2C40F9 (vehicle, int*, int*),
  GET_NUMBER_OF_VEHICLE_COLOURS 0xED2A9000E44053EB.
- Vehicles have a named-component system. The game scripts pass these name hashes (joaat) into:
  - 0x5F92584040AFFA8B (vehicle, name) -> int, 176 call sites in 51 programs: alarm, dirt, truckbed,
    propset_exterior, bonnet, wear, livery, tracker, boost, suspension, cargo
  - 0xBAF45734DD937C4E (vehicle, name), 110 sites / 49 programs, sorts just before REMOVE_VEHICLE_ASSET
    (so probably REMOVE_VEHICLE_<something>): dirt, livery, tracker, integrated_tracker, advanced_tracker, cargo
  - 0x84DF289BC5755C43 (int) -> int: exhaust, livery, spoiler
  - "wraps" goes to 0x015459341C6A1F83 (int, int) -> bool with player_story000_00 (an ownership/unlock check?)
- 0xAD1695F626AD9EE8 (vehicle, int, int), 1 call site, sorts just before SET_VEHICLE_MOD_KIT:
  ScriptHook VI's best guess is SET_VEHICLE_MOD_COLOR_2 (perfect signature match).
- Story mode has 14 mod shops (Cosmetics: respray with paint types, customizable + curated liveries, plates;
  Bodywork, Wheels, Interior, Performance, Pro Builds). The shop previews every option on the car as you scroll,
  so its script calls the setters: that's what the trace catches.

## In-game session 1: trace the mod shop
First try (990 `trace 0xID` lines) froze the game: one MinHook apply per line (all threads suspended each
time), then per-call argument logging on every vehicle native, traffic included. Don't trace hundreds of
natives with arguments.
Now: ViceHook's count mode (one hook pass, counters only) in four timed phases (idle, respray, liveries +
plates, wheels + bodywork + interior). Natives counted in a phase but not at idle are the candidates; step 2
traces only those few with arguments.

## Session 1 result (18:00, Coastal Auto Care, Jason's car)
Customization runs through the item database / inventory (ITEMDATABASE_* prices, slots, fill-outs;
INVENTORY_GET_INVENTORY_ITEM / _CHILD / GET_CHILDREN_IN_SLOT_COUNT) plus the component getter 0x5F92 (36k calls
in the livery phase). The preview never calls _INVENTORY_EQUIP_ITEM_WITH_GUID or INVENTORY_GET_GUID_FROM_ITEMID.
Vehicle-taking writers that appear only in the shop: 0x0E0FD900737C79F8 (veh, int, any, any*) [0,2,226,62],
0xA94B764BC661FD57 (veh, any*) [0,25,84,43], 0xD4FDD90280068F62 (veh, int, bool, bool, any, int) [0,0,0,28];
[idle, respray, liveries, wheels+bodywork] calls. Step 2 traces ~40 candidates with arguments.

## Session 2 result (18:07, step 2 trace with arguments)
Parts / liveries (plain hashes, callable):
- 0x5F92584040AFFA8B(vehicle, slotHash) -> itemHash fitted in that slot (0 = empty)
- 0xF8D9720AB9633C40(vehicle, itemHash): fit an item
- 0xBAF45734DD937C4E(vehicle, itemHash): remove an item
Each preview step: remove the 6 previous items, fit 6 new ones. Jason's car slots -38467381, -1394179322,
-1769654767, 2136082792, 1513980709, 86449193 held -1938343803, 882818528, -23462944, 209263163, 2106421356,
-1377654745 (the first set the shop removed).
Respray: 0xA94B764BC661FD57(vehicle, ptr) and 0x0E0FD900737C79F8(vehicle, hash, ptr, ptr): data blocks, contents
not in the trace. Paint needs a look at those blocks.
Test: test_apply.cmd / test_revert.cmd (ViceConsole.run) fit one preview set, then put the originals back.

## Session 3 result (18:14): parked
From a plugin (Kerosene lab, outside the shop, Jason's car, the same entity reference the shop used), 0x5F92 /
0xBAF4 / 0xF8D9 ran without a fault but did nothing: the reads returned no value (the result cell kept the
argument) and the car didn't change. They likely only work while the shop script has the car in its
customization state. Paint (0xA94B, data block) was never callable. Parked as N/A, 2026-12-04.
Next idea if this is picked up again: trace what the shop calls when it opens (puts the car into that state),
or look at the 0xA94B data block with ViceHook's peek during a respray.
The lab `shot` command froze the game under darner: don't use it there.

## Session 4 result (18:45): shop-open trace, no switch found
Four counts (outside idle, enter, shop menu idle, exit). Nothing vehicle-taking appears only on shop entry/exit.
In the shop menu phase: START_NEW_SCRIPT_WITH_NAME_HASH (1 call), _INVENTORY_GET_FULL_INVENTORY_ITEM_DATA,
FREEZE_ENTITY_POSITION, SET_ENTITY_VISIBLE, GET_PLAYERS_LAST_VEHICLE, _IS_TRACKED_ENTITY_VISIBLE.
Conclusion: the shop starts its own script, which owns the customization state. Next step if resumed: trace
START_NEW_SCRIPT_WITH_NAME_HASH with arguments (script name hash), then try launching that script. Stopped 2026-12-04.
Scripts and logs removed; changelog/README/menu text updated to say why paint/parts/wardrobe are N/A.
