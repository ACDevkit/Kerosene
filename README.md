# Kerosene v0.10.1-alpha

<img width="2560" height="1369" alt="darner v2026 12 02 03-test_5KqHjylS3Q" src="https://github.com/user-attachments/assets/b0f86cd1-7500-45b1-8f2f-5f3111240581" />

![Watch the Kerosene 0.9.0 showcase](https://www.youtube.com/watch?v=_8GTZNQ_laI)

A story-mode menu for **GTA VI** (Xbox Series build **1.0.2.1**) running under **VIctory**, **foxhound**,
**darner**, **larp** (listed as CNF, including forks of it such as GIMZZY's build, **larp-amd** and **Nerr**), **Ocean Drive**
or **Vodka**, built on the **ViceHook** SDK. Offline only.

**[Download the latest release](https://github.com/ACDevkit/Kerosene/releases/latest)** · [kerosene.gg](https://kerosene.gg)

**Community:** [Discord](https://discord.gg/sDN7XhsYy7) · [Fluxer](https://fluxer.gg/FzUNNmdM) · [YouTube](https://www.youtube.com/@GetKerosene) · [X](https://x.com/KEROSENEGG)

**New in 0.10.1: Nerr and Vodka, Play as Nearest NPC and Saved NPCs.** The larp zip works on Nerr and on
[Vodka](https://github.com/skuza-oss/vodka), and `install.bat` finds both by itself; under Vodka the menu opens with **F4**
(see [Install](#install)). **Peds > Play as Nearest NPC** takes over a person in the street (Restore Original Character
brings you back), **Copy Nearest NPC** makes you a copy of anyone near you, **Peds > Saved NPCs** keeps twenty people with their exact outfit, to spawn again or become,
and **Saved Character Looks** keeps the model looks you star (from [woxa99](https://github.com/woxa99)'s pull request #20).
**Player > Add Cash** now works from $0 and pays the character you control. **Unlimited Focus**, **Infinite Fuel** and
cars that start without the Key Cloner, **Criminal Profile** and **Relationship** editing with locks, up to **6 stars**
with a wanted lock, **Lock Cash / BuckMe** and a working **Reveal Map** come from Gamen0ut, lixiangwuxian, Kyuhl and
woxa99's pull requests. Also fixed: a freeze, then a crash, under Nerr when a
Bluetooth controller disconnected.

**New in 0.10.0: Addons.** Other plugins can now add their own pages to Kerosene's menu. Drop an addon's `.asi` next
to `Kerosene.asi` and its pages show under **Addons** on the main menu; making your own takes one C header and two
functions (see [Addons](#addons), [docs/ADDONS.md](docs/ADDONS.md) and [kerosene.gg/addons](https://kerosene.gg/addons/)).
The addon API is by [NaVAWU](https://github.com/NaVAWU).

Also new: the menu shows in full screen again; **Body Shape** for Jason and Lucia (body sliders, size, face, clothes fit
and bounce); the **Wardrobe works on any ped** (NPCs, spawned peds, a model you became) and lists the game's whole
catalog, unowned pieces included; **Character Looks**; **Simplified Chinese**; **No Ragdoll** holds against explosions;
**310 animals** by class and habitat, with **controls to attack, jump, call and fly** as one; **Run Speed** goes up to
5x; a tidier Player page with Cash & Bank on its own page; the Police Stockade and Tempesta spawn with their bodies
again. Everything is in the [changelog](CHANGELOG.md).

## Install

**Easy way:** download the zip for your emulator (below), extract it (right-click, *Extract All*) and double-click
**`install.bat`**. It finds your emulator's folder (VIctory, foxhound, Ocean Drive, darner, larp and its forks, Nerr included, or Vodka),
copies Kerosene in, moves any second copy of Kerosene or ViceHook out so nothing runs twice, and saves whatever it
replaces in a `Kerosene-backup` folder. Use it again to update. It's a plain batch file (open it in Notepad to read it):
no admin rights, no internet. Or install by hand:

1. Download `Kerosene-<version>-victory-darner.zip` from [Releases](https://github.com/ACDevkit/Kerosene/releases/latest)
   (under larp / CNF, GIMZZY's build, larp-amd, Nerr or Vodka: `Kerosene-<version>-larp.zip`, see below).
2. Open your emulator's mods folder (paste the path into Explorer's address bar):
   - VIctory, foxhound or Ocean Drive: `%LOCALAPPDATA%\victory\mods` (Ocean Drive loads mods from there, not from its own folder)
   - darner: `%LOCALAPPDATA%\darner\mods`
3. Copy everything in the zip's `mods` folder into it, replacing files:
   - `ViceHook.dll`: ViceHook (the `larp-support` build, reports 0.3.2), the script hook Kerosene runs on
   - `Kerosene.asi`
   - the folder `Kerosene` (`banner.png`, the `.txt` lists, `pricedown\`, `themes\` and `locales\`)
4. Start the game. A notification says "Kerosene ... ready" and names the menu key: **F7** under VIctory,
   **F6** under darner (darner uses F7 itself), **F5** under larp, GIMZZY's build, larp-amd and Nerr (larp uses F7 for its own
   first-person view, Nerr for Menyoo), **F4** under Vodka (it uses F5 to F10). Change keys in Menu Settings > Hotkeys. Themes: Menu Settings > Accent Color (see `themes\README.txt`).

**larp (CNF)** has no mods folder of its own, so it has its own download, `Kerosene-<version>-larp.zip`, laid out
like larp's folder. The same zip works on **GIMZZY's larp build**, on **larp-amd** (iceboerg00's AMD fork of larp) and on
**larp 1.2.4** (gamingwithhomie's release), tested in game (GIMZZY's: menu, controller and keyboard; larp-amd on an
NVIDIA PC; larp 1.2.4: windowed and Alt+Enter full screen, keyboard and controller):

1. Copy the zip's `bin` and `mods` folders into larp's folder (the one with `series-x.cmd`, or `play.cmd` in GIMZZY's
   build; larp-amd uses `series-x.cmd`), so you get
   `larp\bin\xinput1_4.dll` (a small loader) and `larp\mods\ViceHook.dll`, `Kerosene.asi` and `Kerosene\`.
2. Start the game as usual (`series-x.cmd`, or `play.cmd` in GIMZZY's build) and press **F5** (F7 is larp's own
   first-person view).

Copy only the zip's files into it: copying another larp's `bin` over GIMZZY's build replaces its own `larp.exe` and
scripts (its `play.cmd` then stops with "not an option: recording_threads").

**Nerr** keeps larp's layout one folder down, in `Nerr-Windows-x64\runtime`, and the larp zip works there: `install.bat`
finds Nerr by itself (or drag the `Nerr-Windows-x64` folder onto it). By hand, copy the zip's `bin` and `mods` folders
into `Nerr-Windows-x64\runtime` (not into `Nerr-Windows-x64` itself) and leave Nerr's `runtime\mods\Menyoo` alone.
Start the game from Nerr Launcher and press **F5**. Nerr uses F1 to F4, F7 (Menyoo) and F9 itself; if Ghost Observer's
F4 gets in the way, change it in Menu Settings > Hotkeys. Leave Nerr's own "Load local DLL and ASI mods" off: Kerosene
starts through its own loader. Tested in game on Nerr 4.0 r5: menu, noclip, wardrobe, model change, vehicle spawning.

Keep **one** copy of Kerosene in the mods folder. Two copies (an older `.asi`, a renamed or repackaged one, or
ViceHook loaded twice) made every action happen twice before 0.9.1: two cars per spawn, every message twice. From
0.9.1 only one copy runs; an older copy is stopped and a notification names its file, so you can delete it
(*Menu Settings > Diagnostics > One Copy Check* shows the state).

**Vodka** (skuza's fork of larp, with `vodka.exe` and `vodka-launcher.exe`) uses the larp zip too (0.10.1, the port by
[woxa99](https://github.com/woxa99), [pull request #20](https://github.com/ACDevkit/Kerosene/pull/20)). Vodka has no
`bin` folder: it loads `xinput1_4.dll` from beside `vodka.exe`. `install.bat` finds Vodka by itself (from the Vodka
launcher's settings, a running Vodka, or by looking around your Desktop, Downloads, Games and drives) and puts the
loader there. By hand:

1. Close the game and copy the zip's `bin\xinput1_4.dll` (the file, not the `bin` folder) and its `mods` folder beside
   `vodka.exe`, so you get `vodka\xinput1_4.dll` and `vodka\mods\ViceHook.dll`, `Kerosene.asi` and `Kerosene\`. Vodka
   ships neither, and its updater leaves both alone. Keep a copy of any other mod's `xinput1_4.dll` first.
2. Press Play in the Vodka launcher, then **F4** (Vodka uses F5 to F10 itself: on foot, cursor, first person,
   camera, HUD, menu).

To remove Kerosene from Vodka, delete `xinput1_4.dll` and the `mods` folder beside `vodka.exe`.

`INSTALL.txt` in each zip has the same steps (and `install.bat` does them for you), plus updating, uninstalling and what to check if the menu doesn't open. To remove Kerosene from larp, delete `bin\xinput1_4.dll` and the `mods` folder (under Nerr: `runtime\bin\xinput1_4.dll`, and Kerosene's files in `runtime\mods`, not `Menyoo`).

**Linux:** Kerosene is Windows-only, but a Linux user has run it on **larp** under Wine/Proton. larp's folder sits inside its Wine prefix, so install the larp zip there as usual: `~/.local/share/larp/pfx/drive_c/users/steamuser/AppData/Local/larp` (copy the zip's `bin` and `mods` folders into it). The other launchers are untested on Linux; the same idea should apply, with their `mods` folder inside the launcher's Wine prefix (`%LOCALAPPDATA%\victory\mods` becomes `.../drive_c/users/steamuser/AppData/Local/victory/mods`), but nobody has confirmed it.

## Features

- **Spawning:** all 327 vehicles of the game in its own categories, 20 police, coast guard, military and taxi versions
  (Police Lowline, Stanier, Buffalo, Granger, Lurepredator...), and 2,535 peds, plus a player model changer (become
  any ped and keep control), **Play as Nearest NPC** (take over a person in the street and switch back, 0.10.1), **Copy Nearest NPC**
  (become a copy of anyone near you, a story scene's cast too, 0.10.1), **Saved NPCs** (twenty people kept with their exact outfit, spawned again whenever you like, 0.10.1) and **Saved
  Character Looks** (star a model's look with Right in Character Looks, spawn or become it later, 0.10.1). 310 of the peds are animals, by class (mammals, birds, reptiles, fish...) and habitat
  (land, water, sky); as one you can attack, jump, call and, as a bird, fly (Animal Controls, 0.10.0).
  Every vehicle goes to a clear spot (never into another car), one at a time with Despawn Previous, or parked side by
  side up to a limit without it. Spawned vehicles come without a tracker (No Trackers, on by default), and Vehicle
  Options > Remove Tracker takes it off any car you're in. They start without the Key Cloner too (No Key Needed), and
  Vehicle Options has Unlock (No Key), Refuel and Infinite Fuel (0.10.1)
- **Player and weapons:** god mode, No Ragdoll (explosions included), Run Speed up to 5x, Unlimited Focus and Refill Focus (0.10.1), invisibility, the wanted level up to 6 stars with a lock, Jason's and Lucia's **Criminal Profile** and their **Relationship** (set and lock them, 0.10.1), Noclip, First Person (even in vehicles), cash and bank (with Lock Cash and Lock BuckMe), every weapon by name, infinite ammo, explosive / incendiary rounds, one-hit kills, **Loadouts**
- **Bodyguards:** armed guards that follow you, ride with you and stay and fight, and never turn on you (police outfits can't be guards in this game)
- **Wardrobe:** the game's whole 6,311-piece clothing catalog by name, for anyone: Jason and Lucia from their wardrobe,
  and since 0.10.0 any other ped (NPCs, peds you spawn, a model you became) on its live look. Put any piece on, owned or
  not, or take any piece off where they stand, see everything they wear (an NPC's own clothes too), Take Off Everything, Stay
  Undressed, Put Clothes Back, saved outfits, and copy a look between you and an NPC (the path for any ped by [nvianin](https://github.com/nvianin)).
  **Character Looks** puts any of a model's own looks on it, even ones the game never picks (Mandy's look 1; by
  [dschmidt10](https://github.com/dschmidt10)). **Body Shape** (0.10.0, EXP) reshapes Jason and Lucia: Body Fat and
  Body Muscle, 36 body sliders (chest, belly, hips and butt, legs, arms, back), Body Size, 30 face sliders, Clothes Fit
  and Bounce, each character with their own (from the [Modmee Character Editor](https://github.com/Modmee/modmee-character-editor))
- **NPC Inspector:** scan nearby peds, then freeze, clone, arm, swap outfits, **dress them** (Clothing: the whole
  wardrobe for that ped), make them flee / attack, or **play as them** (Play As Selected Ped, 0.10.1)
- **Director tools:** freecam, Ghost Observer, Clean Recording Mode for OBS, slow-mo, time of day, every
  weather type of the game (set at once and kept), rain, wind and snow (EXP), Speedometer, Visuals and Game Minimap Blips
- **World:** Clear Area, Reveal Map (0.10.1), freeze traffic, riots, teleport bookmarks, 1,414 named Locations, 1,424 scenario animations.
  Every teleport lands you on the ground (or the water), never under it
- **Languages:** English and Simplified Chinese (Menu Settings > Language), translated by [xuanwoa](https://github.com/xuanwoa)
- **Addons:** other people's pages in the menu. Drop an addon's `.asi` next to `Kerosene.asi` and it shows under
  **Addons**, switched on and off in Addon Settings, with every call guarded (see [Addons](#addons))
- Custom themes (`themes\*.ini`), keyboard and Xbox / PlayStation pads

Every feature, with its status, is in [docs/FEATURES.md](docs/FEATURES.md).

## Translation

Kerosene ships in English (US) and **Simplified Chinese** (简体中文), translated by [xuanwoa](https://github.com/xuanwoa) (0.10.0, [pull request #15](https://github.com/ACDevkit/Kerosene/pull/15)).
English is the default. To switch, open **Menu Settings > Language**, pick 简体中文 and restart the game (it's saved
as `language=zh-CN` in `Kerosene\settings.ini`). Menus, descriptions, notifications, ESP and overlay labels and the
names of vehicles, peds, weapons, places, animations and wardrobe items are translated; anything that isn't yet
shows in English.

To add or update a translation, follow [docs/TRANSLATING.md](docs/TRANSLATING.md). Translation changes should
keep game-facing identifiers such as model names, hashes and location IDs unchanged.

## Addons

An addon adds its own pages to Kerosene's menu: a separate `.asi`, made by anyone, whose pages show under **Addons**
on the main menu (0.10.0, the addon API by [NaVAWU](https://github.com/NaVAWU),
[pull request #30](https://github.com/ACDevkit/Kerosene/pull/30)).

- **Install one:** copy its `.asi` into your mods folder next to `Kerosene.asi`, then start the game (or press
  **Insert** to reload plugins) and open **Addons**. Delete the file to remove it.
- **Addons > Addon Settings:** switch each addon on or off (it's remembered), see its status and last error, rescan,
  and set limits. An addon that crashes is caught; three crashes in 30 seconds switch it off until you switch it on
  again.
- **Only install addons you trust:** an addon is native code running inside the game, like any plugin.
- **Make one:** a single C header (`include/kerosene_addon.h`) and two exported functions. Add buttons, switches,
  numbers, lists and text prompts, keep settings between sessions, add vehicles, peds, places and themes to Kerosene's
  lists, run code every frame, and hear about spawns, teleports and Turn Everything Off. Start with the two examples in
  `examples\` (double-click their `build.bat`) and [docs/ADDONS.md](docs/ADDONS.md) (also at
  [kerosene.gg/addons](https://kerosene.gg/addons/)): installing, a first addon in a few minutes, how it works and the
  full reference.

## Controls

| | Keyboard | Pad (Xbox / PlayStation) |
|---|---|---|
| Open / close | F7 (F6 under darner, F5 under larp and Nerr, F4 under Vodka)* | RB + d-pad left (R1 + left) |
| Move | Up / Down (or Num 8 / 2) | d-pad |
| Change value / page long lists | Left / Right (Num 4 / 6) | d-pad left / right |
| Select | Enter (Num 5) | A (cross) |
| Back | Backspace (Num 0) | B (circle) |
| Add to / take off the Quick Menu | Q | X (square) |
| Open / close the Quick Menu | the key you pick in Menu Settings > Quick Menu | the combo you pick there |
| Ghost Observer on / off | F9 (F4 under larp and its forks, F2 under Vodka)* | |
| Noclip on / off | F11* | |
| First Person on / off | F5 (F12 under larp and Vodka, which have their own on F7)* | |
| Clean recording mode | F8 (F10 under darner, F3 under Vodka)* | |
| Noclip | WASD (where the camera looks), Space/E up, Ctrl/Q down, Shift fast, Alt slow | left stick, triggers |
| Freecam | WASD, Space/E up, Ctrl/Q down, Shift fast, Alt slow, mouse or arrows look, Z/X zoom | left stick, triggers, right stick look |

\* Hotkeys can be changed in Menu Settings > Hotkeys (press a row, then the new key) or in `Kerosene\settings.ini`
(`menu_key`, `clean_key`, `ghost_key`, `noclip_key`, `first_person_key`: F1-F12, Home, End, Page Up, Page Down, Delete, Num * / - +, Scroll Lock,
Pause, or `auto`). darner uses F1-F3, F7 and F8 for its own menus; larp F6 (lets the mouse go), F7 (its first-person
view), F9 and F10 (GIMZZY's build also F2); Vodka F5 to F10. Those can't be Kerosene hotkeys there; ViceHook uses ` and Insert.
Nerr uses F1 to F4 (settings, FPS advisor, performance panel, pipeline panel), F7 (Menyoo) and F9 (mouse) itself:
Kerosene runs there with larp's keys, so if Ghost Observer's F4 gets in the way, change it in Menu Settings > Hotkeys.
Pads: Xbox pads (and anything DS4Windows or Steam shows as one) under every layer; under larp, larp-amd, GIMZZY's build, Nerr and Vodka
also every pad larp reads itself, PlayStation pads included. **Ocean Drive** doesn't pick up a PlayStation pad by itself:
start DS4Windows (or Steam Input) first, as under VIctory. larp reads PlayStation pads only when `SDL3.dll` is in
its `bin` folder (larp doesn't ship it); without it, use DS4Windows or Steam Input there too.

**Menu not showing in full screen?** Fixed in 0.10.0: install the whole zip, `ViceHook.dll` included (the old ViceHook
picked the game's window once at start and could keep the menu hidden in larp's full screen). The new ViceHook.log
starts with an `overlay: ready` line; if the menu still doesn't show, its `overlay:` lines say why: send the log with
your report.

**Pad doesn't open the menu?** Since 0.9.2 Kerosene reads the pad itself as well as through ViceHook, so RB + d-pad
left opens the menu in full screen too (before, a pad could do nothing in full screen on some larp builds). Under larp,
PlayStation pads still need `SDL3.dll` (above).

Text prompts (bookmark names, searches, coordinates): type, Enter saves, Esc cancels.

**Quick Menu.** Press **Q** (pad: **X** / square) on any row to put it on the Quick Menu, up to ten: an action
(Teleport to Waypoint), an on/off row (God Mode), a slider or list, or a whole page (Wardrobe). Q again takes it off,
on its own page or on the Quick Menu. **Quick Menu** is the first row of the main menu, and the key and pad combo you
pick in Menu Settings > Quick Menu open the menu straight on it (again closes it). Rows there work as on their own
page; a page opens from it and Back comes back. Saved in `settings.ini`. The pad's X still reaches the game while the
menu is open (ViceHook blocks only the d-pad, A and B), so a gun may reload.

## Badges

- **(no badge)**: built on natives that were checked in the running game (by ViceMenu, ViceHook or ScriptHook VI).
- **EXP**: built on natives that exist in your build but whose GTA VI arguments haven't been confirmed in game.
  They're on by default; *Menu Settings > Experimental Options* locks them.
- **N/A**: no native for it exists in 1.0.2.1 yet. The row explains why and names the working alternative.

*Menu Settings > Diagnostics* checks every feature's natives live in your game.

## Known limits (alpha)

These need a native function GTA VI 1.0.2.1 doesn't have, or one nobody has found yet. The rows are in the menu,
marked **N/A**, and say what to use instead. The full list, with the reasons, is in [docs/KNOWN-LIMITS.md](docs/KNOWN-LIMITS.md).

- Custom RGB vehicle paint, liveries and part upgrades (engine power and top speed work).
- Playing a single animation clip. On Jason and Lucia, hairstyles, hair colour, makeup and tattoos can be changed
  but not taken off. Clothing on NPCs, spawned peds and models (0.10.0) is EXP: a piece made for another body may not show,
  and the game can dress an ambient ped again when it reloads it.
- Aborting a mission or skipping a checkpoint directly, hiding the game's own HUD, revealing the map.
- Cash is EXP, for game build 1.0.2.1 only, wallet up to $20,000; Set BuckMe is greyed out. See [research/cash/NOTES.md](research/cash/NOTES.md).
- Vehicle Spawner > Placement > On the Road is EXP (the game's road nodes, not yet checked in game); Beside You is the default.
- World: Clear Area works; Spare Story Missions and the game's own `CLEAR_AREA` flags aren't confirmed in game, and densities, Peds Flee, No Random Police and Gravity are EXP.
- Body Shape is EXP and for Jason and Lucia only (never a model you became); don't run it together with the Modmee
  Character Editor itself.
- Bodyguards: police outfits can't be guards (the game turns them on you when you're wanted). See [research/bodyguards/POLICE.md](research/bodyguards/POLICE.md).
- larp only: larp can stop with "GPU device removed"; the fix is the NVIDIA driver setting 0x001abc0f. larp's own first person (F7) and Kerosene's First Person (F12 there) are two ways to one view: use one. See [research/larp/NOTES.md](research/larp/NOTES.md).

## Building from source

1. Install [Visual Studio](https://visualstudio.microsoft.com) 2022 or newer (Community is free) or the Build
   Tools, with the **Desktop development with C++** workload.
2. Double-click `build.bat`. It finds the compiler, builds against the ViceHook SDK in `sdk\vicehook`, and writes
   `build\Kerosene.asi`.

`release.bat` does the same, then makes the two install zips in `dist\` (`Kerosene-<version>-victory-darner.zip`, and
`Kerosene-<version>-larp.zip` laid out for larp, which also covers Nerr and Vodka; it prints their SHA-256, which
GitHub also lists beside each file). It expects the `ViceHook.dll` to ship at `build\ViceHook.dll`, or `VICEHOOK_DLL`,
and ViceHook's loader at `build\xinput1_4.dll`, or `VICEHOOK_LOADER`. The loader already finds `mods\` beside
`vodka.exe`;
[`release/vicehook-vodka-loader.patch`](release/vicehook-vodka-loader.patch) (for ViceHook's `larp-support` checkout,
optional) also stops it from ever taking a `mods\ViceHook.dll` in the folder above Vodka's. To build against another
ViceHook SDK, set `VICEHOOK_SDK` to the folder with `inc\natives.h`. The version lives in `src\version.h`: bump it
and add a `CHANGELOG.md` entry for every build you hand out.

How the code is organised, the data files and the research notes are in [docs/DEVELOPING.md](docs/DEVELOPING.md). Writing your own menu pages as an addon: [docs/ADDONS.md](docs/ADDONS.md); the examples are in `examples\`.

## Credits

- [ViceHook](https://github.com/0x000NULL/vicehook) (MIT): the script hook Kerosene runs on. Its SDK headers ship in
  `sdk\vicehook` (with its licence and notices). The zip's `ViceHook.dll` and larp loader are built from the
  [`larp-support`](https://github.com/ACDevkit/vicehook/tree/larp-support) branch: upstream 0.3.2 (which merged the
  darner support, [pull request #3](https://github.com/0x000NULL/vicehook/pull/3)) plus larp support and SDL 3 pads
  (read from what the layer itself reads, so a controller that drops can't stall the game),
  offered upstream as a pull request.
- ScriptHook VI's GTA VI NativeDB (CC BY 4.0): native names and signatures, through ViceHook's `natives.h`.
- ViceViewerVI / OpenVI-CE public name list (MIT): model names.
- vicerpf: archive tool used by the data scripts in `tools/`.
- [arcalone](https://github.com/arcalone) ([issue #13](https://github.com/ACDevkit/Kerosene/issues/13)): found why Take
  Off Everything failed and the game's MetaPed removal routine and base-body layers behind the new one, and tested it.
- [nvianin](https://github.com/nvianin) ([issue #1](https://github.com/ACDevkit/Kerosene/issues/1)): the CMetaPed
  load-and-equip path (item key, all-LOD mask, loading, RemoveMetaPedItem, ped checks) behind the wardrobe for NPCs,
  spawned peds and models, tested under larp, and the crash to avoid with the game's own async equip.
- [dschmidt10](https://github.com/dschmidt10) ([pull request #26](https://github.com/ACDevkit/Kerosene/pull/26)): Character
  Looks, any ped in one of its model's own looks, tested in game. The game routines and their order come from the
  [Protagonist Swap Mod](https://github.com/Sweet-Victory/protagonist-swap-mod) by Sweet-Victory (GPL-3.0-or-later;
  Kerosene's `looks.cpp` is its own code calling the game).
- [lemonteaau](https://github.com/lemonteaau) ([pull request #16](https://github.com/ACDevkit/Kerosene/pull/16)): No Ragdoll that holds against explosions, and the
  high-fall recovery, tested in game.
- [NaVAWU](https://github.com/NaVAWU) ([pull request #30](https://github.com/ACDevkit/Kerosene/pull/30)): the addon API
  (`include/kerosene_addon.h`, `src/addons.cpp`, `docs/ADDONS.md`, the two examples and their simulator test).
- [woxa99](https://github.com/woxa99) ([pull request #20](https://github.com/ACDevkit/Kerosene/pull/20)): the Vodka port
  (Vodka's keys, the layer, the loader change in `release/vicehook-vodka-loader.patch`), Play as Nearest NPC, Saved
  Character Looks, Select Nearest Ped on the Clothing page, the addresses behind Add Cash from $0, Unlimited Focus, the idea of Saved NPCs, the Right action on menu rows and the game-session check in `state.ini` (0.10.1). Vodka itself is by
  [skuza](https://github.com/skuza-oss/vodka).
- [Gamen0ut](https://github.com/Gamen0ut) (pull requests [#54](https://github.com/ACDevkit/Kerosene/pull/54),
  [#55](https://github.com/ACDevkit/Kerosene/pull/55), [#56](https://github.com/ACDevkit/Kerosene/pull/56),
  [#57](https://github.com/ACDevkit/Kerosene/pull/57), [#58](https://github.com/ACDevkit/Kerosene/pull/58)): No Key Needed,
  Refuel and Infinite Fuel; Irredeemable and the Criminal Profile lock; Refill Focus and the natives behind Unlimited
  Focus; Relationship; the Wanted Level page, 6 stars, Lock Wanted Level, Lock Cash and Lock BuckMe. Each checked in game
  with its research notes (0.10.1).
- [lixiangwuxian](https://github.com/lixiangwuxian) ([pull request #35](https://github.com/ACDevkit/Kerosene/pull/35)): the
  Criminal Profile research (the temperament score, its bands and the game's own setter) and the profile editor (0.10.1).
- [Kyuhl](https://github.com/Kyuhl) ([pull request #48](https://github.com/ACDevkit/Kerosene/pull/48)): Reveal Map, by
  finding the game's one fog map in the running game (0.10.1).
- [Modmee](https://github.com/Modmee) ([Modmee Character Editor](https://github.com/Modmee/modmee-character-editor),
  GPL-3.0-or-later, used with its author's permission): how Body Shape works, the body controls, size, the pose hook,
  face shape, clothes fit, bounce and standing height. Kerosene's `bodyshape.cpp` is its own code written from it.
- KLVS and Z-ROX: the research and data the Modmee Character Editor is built on (the body-control store, the setter and
  the bone look-up).
- SixNG by holdmysocks, the library behind OpenVI by TheoBIET (GPL-3.0): the game's own
  names of the body controls.
- [xuanwoa](https://github.com/xuanwoa) ([pull request #15](https://github.com/ACDevkit/Kerosene/pull/15)): the translation system (`src/i18n.cpp`, `data/locales`,
  `docs/TRANSLATING.md`, `tools/validate_locales.py`) and the Simplified Chinese translation.
- [wangziyi12939](https://github.com/wangziyi12939): an independent zh-CN implementation shared on pull request #15
  (CJK text width and wrapping, non-Latin titles in the normal font), which the Chinese wrapping follows.
- [GTA VI Landmarks Data](https://map.gtadb.org) (CC BY 4.0) by gtadb.org and contributors: the positions in
  `locations.txt`. Changes: reformatted for Kerosene, regions and categories added, only places with a position kept.
- [KillianG/gta6-mod-sdk](https://github.com/KillianG/gta6-mod-sdk) and [letilav0/VISE](https://github.com/letilav0/VISE)
  (MIT): how to reach the wallet (Add / Set Cash, BuckMe); VISE and KillianG's gta6-cheat-menu: the weapon carry limits
  behind Loadouts; VISE: the vehicle mod component the `vmod` probe reads, and the petrol natives behind Refuel and Infinite
  Fuel (0.10.1).
- worldsmith by worldsmithh and the worldsmith contributors (GPL-3.0-or-later, used as research, no code taken): how to pay
  a character's own inventory through the game's transaction, behind Add Cash from $0 and for the character you control
  (0.10.1; the 1.0.2.1 addresses found by woxa99). Also the Quick Menu's idea, from worldsmith's quick menu by
  [Syarx](https://github.com/Syarx), who wrote Kerosene's.
- [ChuangHoward902/first-person-native](https://github.com/ChuangHoward902/first-person-native) (MIT): the camera fields
  and call behind First Person.
- [openrage](https://github.com/ragetools/openrage) (MIT): the blip natives and names behind Game Minimap Blips.
- [oakboat/gta6master](https://github.com/oakboat/gta6master) (MIT): the `CLEAR_AREA` flags and the ambient ped density
  native used by World; the unlock behind No Key Needed, the way the Relationship is set past the story's range, and the
  scores Criminal Profile picks (0.10.1).

Each finding was checked against the game exe, and Kerosene's code is its own; `release\THIRD-PARTY.txt` has the details.

Not affiliated with Rockstar Games or Take-Two. Story mode only; Kerosene never touches online play. This repository
contains no game files: the scripts in `tools/` read your own copy.

## Licence

Kerosene is MIT-licensed (`LICENSE`), copyright (c) 2026 ACDevkit and the Kerosene contributors. The official source is
[github.com/ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene) and the official site is [kerosene.gg](https://kerosene.gg).
Forks and rebuilds are welcome under the MIT terms: keep the copyright and permission notice in `LICENSE`, and keep the
third-party credits above and in `release\THIRD-PARTY.txt`, which carry their own terms (the NativeDB and the landmarks
data need attribution under CC BY 4.0). Third-party parts keep their own licences.
