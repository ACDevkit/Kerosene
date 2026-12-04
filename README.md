# Kerosene v0.7.0-alpha

<img width="2560" height="1369" alt="darner v2026 12 02 03-test_5KqHjylS3Q" src="https://github.com/user-attachments/assets/9ac82f37-cba7-4ec7-a855-ece45b9c6f97" />

A story-mode menu for **GTA VI** (Xbox Series build **1.0.2.1**) running under **VIctory**, **foxhound** or
**darner**, built on the **ViceHook** SDK. Offline only.

**[Download the latest release](https://github.com/ACDevkit/Kerosene/releases/latest)** · [kerosene.gg](https://kerosene.gg)

## Install

1. Download `Kerosene-<version>.zip` from [Releases](https://github.com/ACDevkit/Kerosene/releases/latest).
2. Open your emulator's mods folder (paste the path into Explorer's address bar):
   - VIctory or foxhound: `%LOCALAPPDATA%\victory\mods`
   - darner: `%LOCALAPPDATA%\darner\mods`
3. Copy everything in the zip's `mods` folder into it, replacing files:
   - `ViceHook.dll`: ViceHook 0.3.1, the script hook Kerosene runs on (needed for darner; fine for VIctory)
   - `Kerosene.asi`
   - the folder `Kerosene` (`banner.png`, the `.txt` lists, `pricedown\` and `xmas\`)
4. Start the game. A notification says "Kerosene ... ready" and names the menu key: **F7** under VIctory,
   **F6** under darner (darner uses F7 itself). Change keys in Menu Settings > Hotkeys.

`INSTALL.txt` in the zip has the same steps, plus updating, uninstalling and what to check if the menu doesn't open.

Upgrading from Vice VI: delete `ViceVI.asi` from the mods folder. On its first load Kerosene renames the old
`ViceVI` folder to `Kerosene`, so your settings, bookmarks and outfits carry over.

## Building from source

1. Install [Visual Studio](https://visualstudio.microsoft.com) 2022 or newer (Community is free) or the Build
   Tools, with the **Desktop development with C++** workload.
2. Double-click `build.bat`. It finds the compiler, builds against the ViceHook SDK in `sdk\vicehook`, and writes
   `build\Kerosene.asi`.

`release.bat` does the same, then makes the install zip in `dist\` (it expects the `ViceHook.dll` to ship at
`build\ViceHook.dll`, or `VICEHOOK_DLL`). To build against another ViceHook SDK, set `VICEHOOK_SDK` to the folder
with `inc\natives.h`. The version lives in `src\version.h`: bump it and add a `CHANGELOG.md` entry for every build
you hand out.

## Known limits (alpha)

These need a native function GTA VI 1.0.2.1 doesn't have, or one nobody has found yet. The rows are in the menu,
marked **N/A**, and say what to use instead.

- Custom RGB vehicle paint, and vehicle part upgrades (engine power and top speed work).
- Ped clothing components (outfit variants work for any ped).
- Playing a single animation clip (1,424 scenario animations work).
- Aborting a mission or skipping a checkpoint directly (Force Mission Fail runs the game's own fail screen).
- Hiding the game's own HUD (Clean Recording Mode hides everything Kerosene draws).
- Wardrobe: pieces change in the game's wardrobe and outfits save, but the on-screen look doesn't always update.

## Controls

| | Keyboard | Xbox pad |
|---|---|---|
| Open / close | F7 (F6 under darner)* | RB + d-pad left |
| Move | Up / Down (or Num 8 / 2) | d-pad |
| Change value / page long lists | Left / Right (Num 4 / 6) | d-pad left / right |
| Select | Enter (Num 5) | A |
| Back | Backspace (Num 0) | B |
| Ghost Observer on / off | F9* | |
| Clean recording mode | F8 (F10 under darner)* | |
| Freecam | WASD, Space/E up, Ctrl/Q down, Shift fast, Alt slow, mouse or arrows look, Z/X zoom | left stick, triggers, right stick look |

\* Hotkeys can be changed in Menu Settings > Hotkeys (press a row, then the new key) or in `Kerosene\settings.ini`
(`menu_key`, `clean_key`, `ghost_key`: F1-F12, Home, End, Page Up, Page Down, Delete, Num * / - +, Scroll Lock,
Pause, or `auto`). darner uses F1-F3, F7 and F8 for its own menus; ViceHook uses ` and Insert.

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
| 7 | Custom RGB primary / secondary paint | **N/A**: no vehicle colour setter exists in 1.0.2.1 (ScriptHook VI checked every candidate; ViceHook lists colours as not possible). Sliders are wired for when one is found |
| 8 | Performance upgrades, instant repair | Repair, auto repair, indestructible, engine power x1-x50: done. Top speed boost / max performance: EXP. Part upgrades: **N/A** (no mod setter) |
| 9 | Player model changer (story, police, gangs, animals) | **Works in game, checked on screen** (0.3.1): you become the ped with control and camera, it is visible, you keep your seat in a vehicle; your story character is kept hidden and restorable, and comes back by itself if the borrowed ped dies |
| 10 | Player clothing & hair components | **Wardrobe (0.4.0, EXP)** for Jason and Lucia through the game's own wardrobe items. It shows what they are wearing by name, switches between every owned clothing, hair and cosmetic item in 43 categories, lets you take items off, and saves outfits. You can browse the full 6,311-item catalog, but items the character doesn't own yet can't be added. Changes are saved in the game's wardrobe; the on-screen look didn't update in the first test. Other peds: NPC Inspector > Next / Previous Outfit. |
| 11 | Nearby NPC scanner | **Works in game** (reads the game's own array) |
| 12 | 3D marker above the selected NPC | Done on ViceHook's overlay (GTA VI has no 3D draw natives) |
| 13 | NPC clothing & appearance | Outfit swap **works in game**; component editing **N/A** |
| 14 | Give weapons to NPC | Weapon sets: done (the game's cheat loadouts). For you: **Weapons menu (0.4.0)**: every weapon by name and category, ammo, infinite ammo, no reload, explosive / incendiary rounds, teleport, delete and force guns, one-hit kills |
| 15 | Freeze, unfreeze, clone, delete NPC | **All work in game** |
| 16 | NPC flee, attack, animations, scenarios | Flee / attack / hands up: **work in game**. **Animations menu (0.4.0)**: 1,424 scenario animations, named and grouped, on you, the nearest ped or everyone nearby. Playing a single clip on its own: **N/A** |
| 17 | Mass world: freeze traffic/peds, riot, clear area | **Work in game** (built on the confirmed scan, freeze and combat) |
| 18 | One-click Ghost Observer | Done (F9, changeable): freeze + invisible + everyone & police ignore + freecam |
| 19 | Detached freecam, WASD + mouse | Script camera: EXP, checked in game and remembered. If none renders: no-clip fallback (tested natives) |
| 20 | Freecam speed & FOV | Done (FOV applies in script-camera mode) |
| 21 | Hide menu HUD for OBS | Done: Clean Recording Mode (F8, changeable) hides every Kerosene drawing and notification. The game's own HUD can't be hidden (no natives) |
| 22 | Coordinate bookmarks | Done: `bookmarks.txt`, name / rename / overwrite / delete, waypoint, coordinates |
| 23 | Game speed presets 0.1 / 0.25 / 0.5 / 1.0 | Done, plus a fine slider |
| 24 | Time-of-day scrubber, weather presets | Done (11 weathers tested in game by ViceMenu) |
| 25 | Abort mission / checkpoint fail-skip | Force Mission Fail (EXP): gets you wasted so the game's own fail screen runs. Direct abort / checkpoint skip: **N/A** |

Since then: **Bodyguards** (0.6.0, no longer flee from a fight as of 0.6.6), **Undo Last Teleport** (0.6.0),
and **Ped Spawner** (0.6.2, on the Peds page: every ped in the list, spawned in front of you). The old Ped & Clothing page is now **Peds**.

## Data files (`mods\Kerosene\`)

| File | |
|---|---|
| `vehicles.txt`, `peds.txt` | `category|model name` (optional `|0xKEY`). Missing files fall back to a built-in copy |
| `bookmarks.txt` | `name|x|y|z|heading` |
| `scenarios.txt` | `Label|0xHASH` for NPC scenarios |
| `settings.ini` | menu position, colours, hotkeys (`menu_key`, `clean_key`, `ghost_key`), experimental lock, and the freecam camera hash once found |
| `banner.png` | header logo; `titles\<menu>.png` (1024x128, transparent) adds per-menu title art. `pricedown\` holds the heading letters, `xmas\` the Christmas lights |
| `outfits.ini` | saved Wardrobe outfits |
| `state.ini` | runtime state used after a hot reload: the freecam camera and your bodyguards |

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

## Credits

- [ViceHook](https://github.com/0x000NULL/vicehook) (MIT): the script hook Kerosene runs on. Its SDK headers ship in
  `sdk\vicehook` (with its licence and notices). Kerosene's darner support needs ViceHook 0.3.1, from the
  [`darner-support`](https://github.com/ACDevkit/vicehook/tree/darner-support) branch, whose changes are offered
  upstream as [pull request #3](https://github.com/0x000NULL/vicehook/pull/3).
- ScriptHook VI's GTA VI NativeDB (CC BY 4.0): native names and signatures, through ViceHook's `natives.h`.
- ViceViewerVI / OpenVI-CE public name list (MIT): model names.
- vicerpf: archive tool used by the data scripts in `tools/`.

Not affiliated with Rockstar Games or Take-Two. Story mode only; Kerosene never touches online play. This repository
contains no game files: the scripts in `tools/` read your own copy.

## Licence

Kerosene is MIT-licensed (`LICENSE`). Third-party parts keep their own licences (above; `release\THIRD-PARTY.txt`).
