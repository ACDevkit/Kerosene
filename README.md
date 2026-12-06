# Kerosene v0.9.0-alpha

<img width="2560" height="1369" alt="darner v2026 12 02 03-test_5KqHjylS3Q" src="https://github.com/user-attachments/assets/9ac82f37-cba7-4ec7-a855-ece45b9c6f97" />

A story-mode menu for **GTA VI** (Xbox Series build **1.0.2.1**) running under **VIctory**, **foxhound**,
**darner**, **larp** (listed as CNF, including forks of it such as GIMZZY's build and **larp-amd**) or **Ocean Drive**, built on the **ViceHook** SDK. Offline only.

**[Download the latest release](https://github.com/ACDevkit/Kerosene/releases/latest)** · [kerosene.gg](https://kerosene.gg)

## Install

1. Download `Kerosene-<version>-victory-darner.zip` from [Releases](https://github.com/ACDevkit/Kerosene/releases/latest)
   (under larp / CNF, GIMZZY's build or larp-amd: `Kerosene-<version>-larp.zip`, see below).
2. Open your emulator's mods folder (paste the path into Explorer's address bar):
   - VIctory, foxhound or Ocean Drive: `%LOCALAPPDATA%\victory\mods` (Ocean Drive loads mods from there, not from its own folder)
   - darner: `%LOCALAPPDATA%\darner\mods`
3. Copy everything in the zip's `mods` folder into it, replacing files:
   - `ViceHook.dll`: ViceHook (the `larp-support` build, reports 0.3.2), the script hook Kerosene runs on
   - `Kerosene.asi`
   - the folder `Kerosene` (`banner.png`, the `.txt` lists, `pricedown\` and `themes\`)
4. Start the game. A notification says "Kerosene ... ready" and names the menu key: **F7** under VIctory,
   **F6** under darner (darner uses F7 itself), **F7** under larp, GIMZZY's build and larp-amd. Change keys in Menu Settings > Hotkeys. Themes: Menu Settings > Accent Color (see `themes\README.txt`).

**larp (CNF)** has no mods folder of its own, so it has its own download, `Kerosene-<version>-larp.zip`, laid out
like larp's folder. The same zip works on **GIMZZY's larp build** and on **larp-amd** (iceboerg00's AMD fork of larp), both forks of larp, tested
in game (GIMZZY's: menu, controller and keyboard; larp-amd on an NVIDIA PC):

1. Copy the zip's `bin` and `mods` folders into larp's folder (the one with `series-x.cmd`, or `play.cmd` in GIMZZY's
   build; larp-amd uses `series-x.cmd`), so you get
   `larp\bin\xinput1_4.dll` (a small loader) and `larp\mods\ViceHook.dll`, `Kerosene.asi` and `Kerosene\`.
2. Start the game as usual (`series-x.cmd`, or `play.cmd` in GIMZZY's build) and press **F7**.

Copy only the zip's files into it: copying another larp's `bin` over GIMZZY's build replaces its own `larp.exe` and
scripts (its `play.cmd` then stops with "not an option: recording_threads").

The loader passes every controller call on to Windows' own `xinput1_4.dll` and loads `mods\ViceHook.dll`; it writes
one line to `mods\ViceHookLoader.log`. To remove Kerosene from larp, delete `bin\xinput1_4.dll` and the `mods` folder.

`INSTALL.txt` in each zip has the same steps, plus updating, uninstalling and what to check if the menu doesn't open.

## Building from source

1. Install [Visual Studio](https://visualstudio.microsoft.com) 2022 or newer (Community is free) or the Build
   Tools, with the **Desktop development with C++** workload.
2. Double-click `build.bat`. It finds the compiler, builds against the ViceHook SDK in `sdk\vicehook`, and writes
   `build\Kerosene.asi`.

`release.bat` does the same, then makes the two install zips in `dist\` (`Kerosene-<version>-victory-darner.zip`, and
`Kerosene-<version>-larp.zip` laid out for larp; it prints their SHA-256, which GitHub also lists beside each file) (it expects the `ViceHook.dll` to ship at
`build\ViceHook.dll`, or `VICEHOOK_DLL`, and ViceHook's larp loader at `build\xinput1_4.dll`, or `VICEHOOK_LOADER`). To build against another ViceHook SDK, set `VICEHOOK_SDK` to the folder
with `inc\natives.h`. The version lives in `src\version.h`: bump it and add a `CHANGELOG.md` entry for every build
you hand out.

## Known limits (alpha)

These need a native function GTA VI 1.0.2.1 doesn't have, or one nobody has found yet. The rows are in the menu,
marked **N/A**, and say what to use instead.

- Custom RGB vehicle paint, liveries and part upgrades (engine power and top speed work). The mod shop's own script
  fits them, and the game ignores the same calls from a plugin outside the shop.
- Ped clothing components (outfit variants work for any ped).
- Playing a single animation clip (1,424 scenario animations work).
- Aborting a mission or skipping a checkpoint directly (Force Mission Fail runs the game's own fail screen).
- Hiding the game's own HUD (Clean Recording Mode hides everything Kerosene draws).
- Wardrobe: pieces change in the game's wardrobe and outfits save, but the on-screen look doesn't always update.
- Cash is EXP and for game build 1.0.2.1 only: Player > Add Cash / Set Cash change the wallet through the game's own
  inventory code (not a native), so they switch themselves off on any other build. The game's own cash display shows
  the new amount the next time it shows cash (a shop or a purchase); the wallet holds at most $20,000 (the game's own limit, above it the shops reject purchases), and you
  need at least $1 in your wallet first (the game removes an empty cash item). Add BuckMe raises your BuckMe bank account (up to $999,999,999) the same way; Set BuckMe is greyed out because it doesn't work reliably yet. See `research\cash\NOTES.md`.
- larp only: larp itself can stop with "GPU device removed" after a while (its own GPU work fails). The fix is
  the NVIDIA driver setting 0x001abc0f (GIMZZY's play.cmd offers to set it; for plain larp the CNF announcement has the NVIDIA Profile Inspector steps). See `research\larp\NOTES.md`.
- World: Clear Area clears with Kerosene's own deletion and works; its **Spare Story Missions** check (by the game's
  population type) and the game's own `CLEAR_AREA` flags aren't confirmed in game yet, and Traffic / Pedestrian Density,
  Peds Flee, No Random Police and Gravity are EXP (never checked in game). Density changes how many *new* cars and
  people appear; Clear Area removes what's already there.
- Revealing the map (World > Reveal Map): the fog reveal native needs a fog-map hash and none tried works; the game
  clears the fog itself, so its scripts don't show the hash. See `research\map\NOTES.md`.
- Ped relationship groups (who likes or hates you) and wanted-level tuning: not in the menu yet. Their natives
  aren't verified in GTA VI and the game's own scripts don't call them. See `research\relationships\NOTES.md`.

## Controls

| | Keyboard | Pad (Xbox / PlayStation) |
|---|---|---|
| Open / close | F7 (F6 under darner)* | RB + d-pad left (R1 + left) |
| Move | Up / Down (or Num 8 / 2) | d-pad |
| Change value / page long lists | Left / Right (Num 4 / 6) | d-pad left / right |
| Select | Enter (Num 5) | A (cross) |
| Back | Backspace (Num 0) | B (circle) |
| Ghost Observer on / off | F9 (F6 under larp and GIMZZY's build)* | |
| Noclip on / off | F11* | |
| First Person on / off | F5* | |
| Clean recording mode | F8 (F10 under darner)* | |
| Noclip | WASD (where the camera looks), Space/E up, Ctrl/Q down, Shift fast, Alt slow | left stick, triggers |
| Freecam | WASD, Space/E up, Ctrl/Q down, Shift fast, Alt slow, mouse or arrows look, Z/X zoom | left stick, triggers, right stick look |

\* Hotkeys can be changed in Menu Settings > Hotkeys (press a row, then the new key) or in `Kerosene\settings.ini`
(`menu_key`, `clean_key`, `ghost_key`, `noclip_key`, `first_person_key`: F1-F12, Home, End, Page Up, Page Down, Delete, Num * / - +, Scroll Lock,
Pause, or `auto`). darner uses F1-F3, F7 and F8 for its own menus, larp F9 and F10 (GIMZZY's build also F2); ViceHook uses ` and Insert.
Pads: Xbox pads (and anything DS4Windows or Steam shows as one) under every layer; under larp, larp-amd and GIMZZY's build
also every pad larp reads itself, PlayStation pads included. **Ocean Drive** doesn't pick up a PlayStation pad by itself:
start DS4Windows (or Steam Input) first, as under VIctory.

Text prompts (bookmark names, searches, coordinates): type, Enter saves, Esc cancels.

## Badges

- **(no badge)**: built on natives that were checked in the running game (by ViceMenu, ViceHook or ScriptHook VI).
- **EXP**: built on natives that exist in your build but whose GTA VI arguments haven't been confirmed in game.
  They're on by default; *Menu Settings > Experimental Options* locks them.
- **N/A**: no native for it exists in 1.0.2.1 yet. The row explains why and names the working alternative.

*Menu Settings > Diagnostics* checks every feature's natives live in your game.

## Feature status (all 25 requested)

| # | Feature | Status |
|---|---|---|
| 1 | Vehicle model names from .rpf | Done. 327 names ship in `vehicles.txt`; all 327 hash to the 64-bit keys of the game's vehicle model table. `tools\extract_models.py` rebuilds the list, with exact archive categories, from **your** files |
| 2 | Ped / character model names from .rpf | Done. 2,319 ped names in `peds.txt`; each is checked in game and the ones the game rejects are hidden. Same tool rebuilds it |
| 3 | Multi-page menu, submenus, back | Done |
| 4 | Categorized spawner (Super, Sports, Muscle, Emergency, Helicopters, Planes, Boats, Unreleased...) | **Works in game** (own creation path through the game's TLS slot; see CHANGELOG 0.3.0). Default categories are a best guess from names; run the tool for exact ones |
| 5 | Spawn inside toggle | Done |
| 6 | Despawn previous toggle | **Works in game** |
| 7 | Custom RGB primary / secondary paint | **N/A**: no GTA V-style colour setter exists in 1.0.2.1; paint is an item the mod shop's own script fits, and calls from a plugin outside the shop do nothing (traced and tested 0.8.0) |
| 8 | Performance upgrades, instant repair | Repair, auto repair, indestructible, engine power x1-x50, top speed boost, max performance: **work in game** (0.8.0, top speed checked with the speedometer). Part upgrades: **N/A** (only the mod shop's own script can fit them) |
| 9 | Player model changer (story, police, gangs, animals) | **Works in game, checked on screen** (0.3.1): you become the ped with control and camera, it is visible, you keep your seat in a vehicle; your story character is kept hidden and restorable, and comes back by itself if the borrowed ped dies |
| 10 | Player clothing & hair components | **Wardrobe (0.4.0, EXP)** for Jason and Lucia through the game's own wardrobe items. It shows what they are wearing by name, switches between every owned clothing, hair and cosmetic item in 43 categories, lets you take items off, and saves outfits. You can browse the full 6,311-item catalog, but items the character doesn't own yet can't be added. Changes are saved in the game's wardrobe; the on-screen look didn't update in the first test. Other peds: NPC Inspector > Next / Previous Outfit. |
| 11 | Nearby NPC scanner | **Works in game** (reads the game's own array) |
| 12 | 3D marker above the selected NPC | Done on ViceHook's overlay (GTA VI has no 3D draw natives) |
| 13 | NPC clothing & appearance | Outfit swap **works in game**; component editing **N/A** |
| 14 | Give weapons to NPC | Weapon sets: done (the game's cheat loadouts). For you: **Weapons menu (0.4.0)**: every weapon by name and category, **Loadouts** (0.9.0: presets, your own and a builder for the 2 long guns, 2 handguns, melee and throwable you carry, swapped without drops), ammo, infinite ammo, no reload, explosive / incendiary rounds, teleport, delete and force guns, one-hit kills |
| 15 | Freeze, unfreeze, clone, delete NPC | **All work in game** |
| 16 | NPC flee, attack, animations, scenarios | Flee / attack / hands up: **work in game**. **Animations menu (0.4.0)**: 1,424 scenario animations, named and grouped, on you, the nearest ped or everyone nearby. Playing a single clip on its own: **N/A** |
| 17 | Mass world: freeze traffic/peds, riot, clear area | Freeze and riot: **work in game** (built on the confirmed scan, freeze and combat). Clear Area (0.9.0): clears peds and vehicles itself with the tested deletion (also what you spawned), spares story-mission characters (EXP, by population type), optional Keep Area Clear; the game's own `CLEAR_AREA` (fires, debris) runs too with Experimental Options on. Densities, peds flee, no police and gravity: EXP (not checked in game yet) |
| 18 | One-click Ghost Observer | Done (F9, changeable): freeze + invisible + everyone & police ignore + freecam |
| 19 | Detached freecam, WASD + mouse | Script camera: EXP, checked in game and remembered. If none renders: no-clip fallback (tested natives) |
| 20 | Freecam speed & FOV | Done (FOV applies in script-camera mode) |
| 21 | Hide menu HUD for OBS | Done: Clean Recording Mode (F8, changeable) hides every Kerosene drawing and notification. The game's own HUD can't be hidden (no natives) |
| 22 | Coordinate bookmarks | Done: `bookmarks.txt`, name / rename / overwrite / delete, waypoint, coordinates |
| 23 | Game speed presets 0.1 / 0.25 / 0.5 / 1.0 | Done, plus a fine slider |
| 24 | Time-of-day scrubber, weather presets | Done (11 weathers tested in game by ViceMenu) |
| 25 | Abort mission / checkpoint fail-skip | Force Mission Fail (EXP): gets you wasted so the game's own fail screen runs. Direct abort / checkpoint skip: **N/A** |

Since then: **Bodyguards** (0.6.0, no longer flee from a fight as of 0.6.6), **Undo Last Teleport** (0.6.0),
**Ped Spawner** (0.6.2, on the Peds page: every ped in the list, spawned in front of you), the **Speedometer**
(0.8.0, Vehicle Options: speed on screen in mph, km/h or m/s, peak speed, and a check against how far you actually moved), **Noclip** (0.8.0, Player: fly through everything on foot or in a vehicle, see-through, F11), **First Person** (0.9.0, Player: the game's own built-in first-person view, F5, optional in vehicles), **Loadouts** (0.9.0, Weapons: presets, your own and a builder for what you carry, swapped without drops), **Locations** (0.8.0: teleport to 1,414 named places, with search, nearest, regions, categories and interiors), **Custom themes** (0.8.0: a `.ini` file in `themes\` themes the whole menu, colours, sizes, images, frame and effects; picked in Menu Settings > Accent Color), a **Cash** display (0.8.0, Player, EXP) and **Add Cash / Set Cash / Add BuckMe / Set BuckMe** (0.9.0, Player, EXP: cash up to the game's $20,000 pocket-cash limit, BuckMe up to $999,999,999, needs at least $1 in the wallet, the game's own display catches up after your next purchase), **Visuals** (0.8.0: ped and vehicle ESP filtered by type, distance and count, waypoint marker, crosshair, radar, info panel, colours by type, 0.9.0: **Game Minimap Blips** (EXP), the peds and vehicles around you as the game's own blips on its minimap, and Hide From Capture to keep it all off recordings), **larp (CNF) support** (0.8.1: a loader for larp's `bin` folder, larp's hotkeys, and PlayStation pads through larp's SDL), **larp-amd and Ocean Drive** (0.9.0, verified with the existing downloads), and a working **Clear Area** (0.9.0, World: with Clear What and Keep Area Clear). The old Ped & Clothing page is now **Peds**.

## Data files (`mods\Kerosene\`)

| File | |
|---|---|
| `vehicles.txt`, `peds.txt` | `category|model name` (optional `|0xKEY`). Missing files fall back to a built-in copy |
| `bookmarks.txt` | `name|x|y|z|heading` |
| `loadouts.txt` | your loadouts: `name|weapon hash,weapon hash,...` (hex), written by Weapons > Loadouts |
| `scenarios.txt` | `Label|0xHASH` for NPC scenarios |
| `settings.ini` | menu position, colours, hotkeys (`menu_key`, `clean_key`, `ghost_key`, `noclip_key`, `first_person_key`), First Person in vehicles (`first_person_vehicles`), Christmas snow on / off (`snow`), noclip speed and transparency, the selected theme (`theme_file`), speedometer (`speedo_*`), Visuals (`vis_*`), experimental lock, and the freecam camera hash once found |
| `banner.png` | header logo; `titles\<menu>.png` (1024x128, transparent) adds per-menu title art. `pricedown\` holds the heading letters |
| `outfits.ini` | saved Wardrobe outfits |
| `locations.txt` | the 1,414 named places of Locations (region, district, category, flags); add your own lines |
| `locations_fixes.txt` | exact spots saved with Locations > Fix Last Location (they also calibrate the rest) |
| `themes\*.ini` | custom themes (colours, sizes, PNG images, frame, effects); see `themes\README.txt` |
| `state.ini` | runtime state used after a hot reload: the freecam camera, noclip and your bodyguards |

### Exact categories from your game files

Needs Python 3 and [vicerpf](https://github.com/0x000NULL/vicerpf):

```
python tools\extract_models.py "D:\path\to\your GTA VI folder" --out "%LOCALAPPDATA%\victory\mods\Kerosene"
```

Then *Menu Settings > Reload Data Files* (or restart).

## How it's organised

`src/version.h` (version), `core.h` (the hook-free core: `util` / `jobs` / `models` / `ui`), `engine.h` (what
features need from the game, in Kerosene's own types), `engine_vicehook.cpp` (the only place engine calls become
ViceHook natives), `builds/` (numbers that belong to one game build, picked at runtime), `kerosene.h` (core + the
hook, for files not yet moved), one file per feature area, `main.cpp` (entry, two script fibers). Features on the
engine can't call natives at all; `src/ENGINE.md` explains moving a feature, adding a build or swapping the hook,
and `python tools/check_layers.py` shows how far the move has got. Slow work (spawning, model loading, ground
probing) runs on a second fiber so the menu never freezes. `tests/sim` runs the whole plugin against a
simulated game and checks every native call's cell count against the NativeDB (`tests/sim/run_sim.sh`).

## Research notes (what this build relies on)

- Model keys are the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case model name: checked against
  all 327 keys of the game's vehicle model table (ScriptHook VI's list, read from game memory) and the
  player's `0x6B13B6B43F959856` (`player_story000_00`).
- `natives.h` types model parameters as 32-bit; Kerosene calls every model native with the full 64-bit key.
- Entities are 16-byte references; headings are radians; camera rotation units are learned in game.
- While a plugin blocks game input, `GetAsyncKeyState` returns nothing to plugins too; use the keyboard handler.
- Probe before building: `trace count 10` in `ViceConsole.run` counts every native the game's scripts call for
  10 s (cheap, safe). If the game never calls a native, test it with one `lab.run` line before writing a feature
  on it. Most native names are carried over from GTA V and only `verified-*` entries in the NativeDB are proven.
- Research folders: `research\larp` (running ViceHook and Kerosene under larp / CNF), `research\cash` (wallet), `research\map` (fog of war, N/A; `BLIPS.md` and `blip_styles.txt` are the game's blip styles and icons behind Game Minimap Blips, decoded by `tools\re\blips\blip_styles.py`),
  `research\camera` (the game's first-person view: the camera component, its fields and how Kerosene finds it), `research\weapons` (how a give lands, the carry limits and classes, and how Loadouts swap without drops), `research\wardrobe` (outfit natives, what works and the leads), `research\paint` (vehicle paint and parts, N/A), `research\relationships` (ped attitudes and wanted tuning, untested), `research\visuals` (how the overlay draws
  and captures, what ESP is built on, what's next).

## Credits

- [ViceHook](https://github.com/0x000NULL/vicehook) (MIT): the script hook Kerosene runs on. Its SDK headers ship in
  `sdk\vicehook` (with its licence and notices). The zip's `ViceHook.dll` and larp loader are built from the
  [`larp-support`](https://github.com/ACDevkit/vicehook/tree/larp-support) branch: upstream 0.3.2 (which merged the
  darner support, [pull request #3](https://github.com/0x000NULL/vicehook/pull/3)) plus larp support and SDL 3 pads,
  offered upstream as a pull request.
- ScriptHook VI's GTA VI NativeDB (CC BY 4.0): native names and signatures, through ViceHook's `natives.h`.
- ViceViewerVI / OpenVI-CE public name list (MIT): model names.
- vicerpf: archive tool used by the data scripts in `tools/`.
- [GTA VI Landmarks Data](https://map.gtadb.org) (CC BY 4.0) by gtadb.org and contributors: the positions in
  `locations.txt`. Changes: reformatted for Kerosene, regions and categories added, only places with a position kept.
- [KillianG/gta6-mod-sdk](https://github.com/KillianG/gta6-mod-sdk) and [letilav0/VISE](https://github.com/letilav0/VISE)
  (MIT): how to reach the wallet (Add / Set Cash, BuckMe); VISE and KillianG's gta6-cheat-menu: the weapon carry limits
  behind Loadouts; VISE: the vehicle mod component the `vmod` probe reads.
- [ChuangHoward902/first-person-native](https://github.com/ChuangHoward902/first-person-native) (MIT): the camera fields
  and call behind First Person.
- [openrage](https://github.com/ragetools/openrage) (MIT): the blip natives and names behind Game Minimap Blips.
- [oakboat/gta6master](https://github.com/oakboat/gta6master) (MIT): the `CLEAR_AREA` flags and the ambient ped density
  native used by World.

Each finding was checked against the game exe, and Kerosene's code is its own; `release\THIRD-PARTY.txt` has the details.

Not affiliated with Rockstar Games or Take-Two. Story mode only; Kerosene never touches online play. This repository
contains no game files: the scripts in `tools/` read your own copy.

## Licence

Kerosene is MIT-licensed (`LICENSE`), copyright (c) 2026 ACDevkit and the Kerosene contributors. The official source is
[github.com/ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene) and the official site is [kerosene.gg](https://kerosene.gg).
Forks and rebuilds are welcome under the MIT terms: keep the copyright and permission notice in `LICENSE`, and keep the
third-party credits above and in `release\THIRD-PARTY.txt`, which carry their own terms (the NativeDB and the landmarks
data need attribution under CC BY 4.0). Third-party parts keep their own licences.
