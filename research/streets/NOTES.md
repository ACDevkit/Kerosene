# Street names (2026-12-19, game 1.0.2.1)

Goal: show the street you're on, GTA V style, and name map markers after streets. [run] in a ViceHook plugin under
larp-more-better and VODKA. More notes: https://github.com/DarthPotato/gta6-mod-research

## From a spot to a street's name
- `PATHFIND::GET_STREET_NAME_AT_COORD(Vector3 pos, Any* street, Any* crossing)` (`0x4B3E1B3FD14BEF8D`) writes two
  32-bit codes into the two buffers: the street, and at a junction the crossing street. Off the road both are 0; at
  a junction it may give only the crossing. [run]
- A code is the joaat of a road's key in `common.rpf/data/levels/americas/locationnamelookups.meta`, `<RoadNames>`:
  `<Item key="CustomEntity19_2030"><Name>STREET_SHOREDRIVE_NAME</Name></Item>`, so joaat("CustomEntity19_2030") is
  Shore Drive's code. 409 roads, every one with a text; 71 codes from a drive in game all matched. [archive] [run]
- The road's `<Name>` is a text key: joaat(`STREET_SHOREDRIVE_NAME`) is its label in `global.zldbmt`. [archive]
- The codes are **not** text labels and aren't in the usual name lists: a map marker named with a code shows nothing.
  Named with the road's text key (ViceHook `mapMarkerName(id, joaat("STREET_..._NAME"))`), it shows the street name
  on the pause map. [run]
- The native also gives codes that no list names, on land too (`CustomEntity19_2217` near -1300, -500; `CustomEntity19_2245` near -1500, -300):
  treat an unknown code as "no street". [run]
- The same file has `<LocationNames>`, `<InteriorNames>` (for example `LOCATION_JASONS_HOUSE_NAME`) and
  `<RiverNames>`. [archive]
- No native turns a label into text, so a plugin that draws the name itself needs a table built from the game's
  text (for example with `vicerpf lang export`).

## Rivers, lakes, bays and the ocean (2026-12-24)
- The street native never gives a water: on open water both codes are 0, near a road you get the road. [run]
- The outlines are in the map layer
  `levels.rpf/levels/americas/gameshapes/americascommon.rpf/americascommon/map_regions_97_water/all.zmt`: 66 shapes in `_0x2FEEA5D2`, each with
  its outline in `_0xAB0B13D9` / `_0x6120CADE` (metres) and in `_0x183B01C0` a `_0x9FEAE987`: for 64 of them the joaat of the water's key in `<RiverNames>`, the other two are below. [archive]
- Checked by swimming in 49 of the 66: the right name each time, and the same as the game's own blue label in the five we have pictures of. [run]
- Two shapes don't lead to a key. 0x0D808394 (`CustomEntity19_3220`) is Catalan Bay, the game's own label says so. [run] One with code 0, beside
  Peregrine Pass, is probably Peregrine Bay; the game only shows "Shoeless Keys" there. [guess, from its place]
- The shapes reach onto land: only use one for a player who is in the water, or whose boat is (`IS_ENTITY_IN_WATER`). [run]
- The layers `map_regions_10_states` to `90_subneighborhoods` beside it are built the same way. Their codes are in
  `<LocationNames>` for the state, 5 of 5 counties and 46 of 52 towns, but only 26 of 182 neighbourhoods and 2 of 837 sub-neighbourhoods. [archive]
- `IS_THIS_MODEL_A_BOAT` (`0xA48BC4EA86630383`) with the whole 64-bit key of `GET_ENTITY_MODEL`: yes for four boats, no for an e-bike. [run]
- `GET_CLOSEST_VEHICLE` (`0xC9BAE7E4AD0BA2FC`) with flags 71 doesn't find boats, with 12294 it does. [run]
