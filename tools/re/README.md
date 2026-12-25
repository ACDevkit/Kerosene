# Data generators for the Wardrobe and Animations menus

These rebuild `src/wardrobe_catalog.inc` and `src/animations_data.inc` from the game's files. Paths at the top of
each script point at the analysis workspace they were run in; adjust them to your extraction folder.

1. Extract with vicerpf (`tools/bin/vicerpf`):
   - `pack/story000/story000.rpf/data/itemdatabase/catalog_sp.rpf/catalog_sp.zmt` (item catalog, PSIN)
   - `data.rpf/data/scenario/info/*.zmt` and `data.rpf/data/scenario/conditionalanims/*.zmt`
   - the English text tables (`data.rpf/8410e9bb60b98d7e.rpf`, converted to JSON)
2. `cat.py` decodes the catalog items (`items.json`); `dec.py` decodes the whole catalog (`cat_sp.json`), whose
   map `50b297c8` holds each item's localisation labels.
3. `gen_wardrobe.py` writes the wardrobe catalog (names, colours, categories, gender tags).
4. `walk.py` + the scenario step in the session notes write `scen.json`; `gen_scen.py` writes the animation list.

`psin.py` / `dec.py` are a small PSIN (PSO v122) reader: block table, LSCH schema, arrays (types 82/92),
sorted maps (type 113: { u64, u64 ref, u16 count }), hash pools (type 77).

`catalog_classes.py items.json` lists the catalog's item classes (clothing, cosmetic, vehiclemod...) and which carry a
gender tag: a check that the Wardrobe has every piece (0.10.0: clothing + cosmetic = the 6,311 items).

## 0.11.0: the audited catalog

`gen_wardrobe2.py` replaces `gen_wardrobe.py`. Inputs come from `make_catalog_inputs.py` (items.json and cat_sp.json as
above, plus the English and Chinese text of the base game and the story pack: the story pack's English names 125 pieces
the base text doesn't). The audit's data is in `wardrobe_audit/`: `overrides.json` (gender and category per piece, with
the reason), `display_names.json` (each category's name for men and for women), `renames.json` (tattoo design first,
nail lengths, duplicates numbered), `flags.json` (shops, prices, awards, unlocks per piece) and `extra_items.json`
(pieces outside the catalog: kit table, story outfit sets, phone cases); `wardrobe_audit/scripts` rebuilds them.

`flags.json` and `npc_kit_items.json` are raw tables read from the game, so they aren't in the repo. Without them
`gen_wardrobe2.py` leaves out the shop and award notes and the NPC pieces: make them first with `wardrobe_audit/scripts`.

    python3 make_catalog_inputs.py items.json cat_sp.json en,en_story zh_base,zh_story inputs/
    python3 gen_wardrobe2.py inputs/catalog_all.json inputs/text_en_all.json ../../src/wardrobe_catalog.inc --data wardrobe_audit --zh inputs/text_zh_all.json
    python3 merge_locales.py ../../src/wardrobe_catalog_locale.json wardrobe_audit/display_names.json ../../data/locales

**Added by hand: put back after a rebuild.** The generator only knows the game's catalog, so these lines of
`wardrobe_catalog.inc` aren't in its output; add them again (string at the end of `kStr`, item in its category's
alphabetical place in `kItems`) until the generator takes them from a data file:

- 0.14.2, D-E-N-U's #350 (#327): `"Chapter 2 Hair (Lucia, story)"` and `{0xA187DEC1u, 31, <its kStr index>, 0, 2, 4, 31}`
  in Hairstyles, after "Cecilia Chop": Lucia's chapter 2 hair, an NPC hair piece with no name in the game files, sold in
  no shop.

## 0.11.0: ped bodies (Wear Their Look > Match Body)

`gen_ped_bodies.py` writes `src/ped_bodies.inc`: for each human model in `data/peds.txt`, the body it's built on (man,
woman, XXL, bodybuilder, child, infant) and its scale, from the `FragName` and `Scale` of
[DurtyFree's GTA VI data dumps](https://github.com/DurtyFree/gta-vi-data-dumps) `peds.json` (build 1.0.2.1). Match Body
puts a woman's look on Lucia and a man's on Jason from it. Run it again after `peds.txt` changes:

    python3 gen_ped_bodies.py path/to/gta-vi-data-dumps/peds.json

## 0.13.0: the weapon catalog (Give Weapons, issue #17)

`gen_weapons.py` writes `src/weapons_catalog.inc` (every weapon item of the catalog, with its category and labels, and
the unique variants with their gun and slot), `data/weapons.txt`, and the weapon name / label keys of
the locale files, from `items.json` and `cat_sp.json` (as above) and the text tables of each language
(research/wardrobe/NOTES.md lists the archive of each). research/weapons/CATALOG.md has the audit.

    python3 gen_weapons.py items.json cat_sp.json EN_BASE,EN_STORY ../.. fr-FR=FR_BASE,FR_STORY de-DE=... zh-CN=...

`weapon_lines.py` (0.15.0) puts Kerosene's own line about each weapon, and the names of the shops with a unique variant,
into `src/weapons_catalog.inc` and the locale files. They're in `weapon_lines.json`, in every language. The game's own
descriptions don't go in this repo. After a change in the JSON (`gen_weapons.py` runs it too):

    python3 weapon_lines.py            (--check only says what's out of date)

`gen_items.py` (0.13.0) writes the Item Spawner's list from the same inputs: `src/items_catalog.inc` (every item of the
kinds a story character keeps: cards, treasures, documents, valuables, story items, consumables, tools, loot, vouchers;
its category, its group: a card's subject or an animal; the catalog's name), `data/items.txt` and the
`name.item*` keys of the locale files. research/items/CATALOG.md has the audit.

    python3 gen_items.py items.json cat_sp.json EN_BASE,EN_STORY ../.. fr-FR=FR_BASE,FR_STORY de-DE=... zh-CN=...


`gen_weapon_mods.py` (0.13.0) writes Customize Weapons' catalog, `src/weapon_mods_catalog.inc` (every weapon's part
and finish slots, the parts each takes with their stats and needs, the finish palettes) and the `name.weapon_part`
keys of the locale files (the game's own names in each language), from `weapon_mods/run_all.sh`'s
`weapon_slots.json` and `finishes.json` (research/weapons/MODS.md):

    python3 gen_weapon_mods.py weapon_slots.json finishes.json cat_sp.json EN_BASE,EN_STORY ../.. de-DE=DE_BASE,DE_STORY ...

`gen_weapon_info.py` (0.13.0) writes `src/weapon_info_catalog.inc`: each weapon's facts (About This Weapon), the game's
own builds (Game Builds) and the tones of the unnamed colors, from `weapon_data/run_all.sh`'s `weapon_stats.json`,
`presets.json` and `finish_colors.json` (research/weapons/DATA.md). Run it after gen_weapon_mods.py:

    python3 gen_weapon_info.py weapon_stats.json presets.json finish_colors.json ../..

`vehicle_pictures/` (0.13.0): `etpf.py` reads the game's texture store index (data\ttdb\ui\ttdb_ui.ttpf) and
`vehicle_pictures.tsv` maps each vehicle to its picture (research/vehicles/PICTURES.md). Kerosene reads the pictures
itself at run time (src/ttpf.cpp, a port of bcpack-rs): nothing is extracted or shipped.

`gen_vehicle_data.py` (0.14.5, D-E-N-U's #262): `BY_SLOT` names the parts the handling table numbers as "Engine Tune
N" by the slot the game fits them in (and the five body armour parts, the tyre armour part and the bulletproof glass),
and the two armour slots, which no kit lists, are added under Performance. These were hand edits of vehicle_parts.txt
in the pull request; they're in the generator now, so a regeneration keeps them. After a game update, check them
against vehicle_metadata.rpf's presets (#262's thread says how they were read).

## Native picture tables

The generator covers the original animal, weapon, item and prop tables from afkarxyz's #151 in 0.14.2 and the additional preview tables.

Run `tools/re/gen_picture_keys.py` from a checkout with Python 3.9+ (standard library only).
It uses the repository's PSIN reader and name hash. It reads the UI index and emits only IDs and labels.
Keep both game files outside the checkout.

1. Extract `catalog_sp.zmt` from the story item catalog listed above.
2. Locate `data/ttdb/ui/ttdb_ui.ttpf` in the game root. The small copies under `pack/` are incomplete.
3. From the repository root, compare the generated tables with the checked-in headers.

```sh
python tools/re/gen_picture_keys.py --catalog "/path/to/catalog_sp.zmt" --store "/game/data/ttdb/ui/ttdb_ui.ttpf" --check
```

Use `--write` instead of `--check` to regenerate both headers. Add `--out /path/to/scratch` to
write a separate copy for review. Use `--base-only` with either mode for just the four tables
in `picture_keys.h` used by 0.14.2. After a game update, refresh the four menu lists in `data/`
(`peds.txt`, `objects.txt`, `items.txt`, `weapons.txt`) and `src/wardrobe_catalog.inc` first.
Pass the new game version with `--build` (default `1.0.2.1`). Review the diff before committing.

- `src/picture_keys.h` maps animal models, weapons, inventory items and prop models to textures.
- `src/extra_picture_keys.h` covers Mod Shop parts, wardrobe styles, tattoos, category icons and wildlife items.
- `picture_species.tsv` records exceptions to the animal naming convention and shared wildlife group names.
  An animal's full model ID takes precedence over its stem. The last field is a suffix of
  `GRID_SML_L_ANML_` or a verified texture key where the suffix is unknown. Check new aliases visually.
  Ambiguous prop and part associations are skipped.

On build 1.0.2.1 the two headers contain 434 and 3,057 rows respectively. The generator filters formats and
chunk codecs supported by `src/ttpf.cpp`. If decoder support changes, update `texture_index` as well.
`--check` compares both headers without writing them. It does not decode pixels. To check all rows and
decode each picture with the actual reader, use the test below (a Visual Studio developer prompt at the repo root).

```bat
cl /nologo /std:c++17 /O2 /EHsc /W4 /WX tests\picture_keys_test.cpp src\ttpf.cpp /Fe:picture_keys_test.exe
picture_keys_test.exe "D:\Game\data\ttdb\ui\ttdb_ui.ttpf"
```

Without a path or `KEROSENE_SIM_TTPF`, the test only checks the tables. Vehicle model name overrides and
the game's store selection remain in `src/vpreview.cpp` and `src/vpreview_store.h`.
