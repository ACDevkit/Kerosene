# Kerosene addons

Add your own pages and options to Kerosene's menu from a separate `.asi`. For install and use of Kerosene itself, see the [README](../README.md).

An addon is an ordinary ViceHook plugin (an `.asi` in the mods folder) that exports two functions. Kerosene finds it, calls it with a table of functions, and lists its pages under **Addons** on the main menu. The header is plain C (`include\kerosene_addon.h`, C11 or C++17). Natives are still called through ViceHook as usual.

## Your first addon

This is a complete addon with one page and one button:

```cpp
#include "kerosene_addon.h"

#include <stdio.h>

static const KeroseneApiV1* g_api;
static int g_count;

static void onPress(void*) {
    char text[64];
    snprintf(text, sizeof text, "Pressed %d time(s)", ++g_count);
    g_api->notify(g_api->context, text);
}

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    snprintf(out->id, sizeof out->id, "example.hello");
    snprintf(out->name, sizeof out->name, "Hello");
    snprintf(out->version, sizeof out->version, "1.0");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    const KeroMenu page = api->menu_create(api->context, "Hello");
    api->add_action(api->context, page, "Press Me", "Shows a message.", onPress, nullptr);
    return KEROSENE_OK;
}
}
```

Build it as a 64-bit DLL named `.asi`, from the x64 Native Tools Command Prompt for VS:

    cl /nologo /std:c++17 /O2 /EHsc /MT /LD /I<kerosene>\include hello.cpp /Fe:Hello.asi /link /NOLOGO

`/MT` links the C runtime into the addon, so nothing else has to be installed. Copy `Hello.asi` into the mods folder next to `Kerosene.asi` and `ViceHook.dll`, start the game and open **Addons** in the menu. A new file is found a few seconds after start, or at once with *Addon Settings > Rescan Addons*. The addon needs no Kerosene or ViceHook library to link against, only `include\kerosene_addon.h`. Any compiler that makes a 64-bit Windows DLL works, and so does C: the header is plain C.

Every call takes `api->context` as its first argument. Items take a callback and a `user` pointer that is passed back to it; Kerosene remembers the value of a toggle, number or list, so the callback only has to react. This page lists what exists, and `include\kerosene_addon.h` has the exact signature and limits of every call. `examples\example-addon` uses nearly all of them.

## Writing a good addon

- Pick an `id` that is yours alone, such as `io.github.you.name`. It names your data folder and your saved values, and two addons with the same id can't both load. Don't change it between releases.
- Set `abi_minor` to the newest API you use. For a call added after 1.0, check `KEROSENE_API_HAS(api, field)` first, so the addon still loads on an older Kerosene.
- Keep state in your own variables and update the menu with `item_set_*` when it changes. Those calls don't call your callback.
- Do work in `register_tick` callbacks if it is quick, and in `post_job` if it must `WAIT`. Natives from the ViceHook SDK may be called on either, but only the job may wait.
- Don't keep page or item handles across a reload: build everything again in `kerosene_addon_init`.
- Write to your own data folder (`get_data_dir`), nowhere else in `mods\Kerosene`.
- Put anything that changes the game behind a toggle that starts off, and stop it on `KEROSENE_EVENT_EFFECTS_OFF`.

## Exports

| Export | |
|---|---|
| `kerosene_addon_info` | required. Fill in a unique `id` (for example `io.github.you.chaos`), a `name` and a `version` |
| `kerosene_addon_init` | required. Called once on the UI fiber: register your pages and items here |
| `kerosene_addon_shutdown` | optional. Called before the addon is stopped |

Kerosene looks for addons with its existing module scan; *Addon Settings > Rescan Addons* scans now.

## What you can add

| Call | |
|---|---|
| `menu_create` | a page of yours |
| `add_action`, `add_toggle`, `add_int`, `add_float`, `add_list`, `add_link`, `add_info` | the items |
| `item_set_*`, `item_set_visible`, `item_set_description`, `item_remove` | change, hide or remove an item later |
| `menu_clear` | removes every item of a page at once: rebuild a changing list with it (old item handles stop working) |
| `get_data_dir` | your own folder, `mods\Kerosene\addons\<id>\`, made if missing: keep your settings there |
| `add_header` | a heading on a page (an empty label gives a separator line) |
| `add_text_input`, `item_set_text` | a row that opens a text prompt; your function gets what the user typed |
| `item_set_saved` | keeps an item's value between sessions (see below) |
| `add_data`, `add_location` | adds a vehicle, ped, scenario or location to Kerosene's lists (see below) |
| `register_tick` | a function that runs every frame |
| `post_job` | runs a function on the worker fiber, where it may `WAIT` |
| `notify`, `log` | a corner message; a line in ViceHook.log |

Kerosene keeps the value of every toggle, number and list; you get an initial value in and a callback on every change. A page that changes often (a list of nearby peds) is best rebuilt with `menu_clear` and new items; a page takes 4096 items between clears.

## Saved values

Call `item_set_saved(ctx, item, 1)` right after creating a toggle, number, list or text item and Kerosene keeps its value in `values.ini` in your data folder. Next session the saved value replaces the one you created the item with, and your callback is called with it on the next tick (not inside `kerosene_addon_init`). Items are saved under "page title/label", so give saved items labels that are unique on their page and don't rename them. The user can turn this off with *Addon Settings > Save Addon Values*; then every item starts from your own default.

## Vehicles, peds, scenarios, locations and themes

An addon can add models to the spawner and scenarios to the NPC Inspector, in two ways: files in its data folder (`mods\Kerosene\addons\<id>\`), or `add_data` calls. The files use the same formats as Kerosene's own:

- `vehicles.txt` and `peds.txt`: `category|model name` or `category|model name|0xKEY`
- `scenarios.txt`: `Label|0xHASH` or `Label|scenario_name`
- `locations.txt`: `id|x|y|z|region|district|category|flags|name|area` (the format in Kerosene's own `locations.txt`). Ids are prefixed with your addon id, so they can't clash; `add_location` does the same from code.
- `themes\*.ini`: theme files as described in `themes\README.txt` (images next to the file). They appear in *Menu Settings > Accent Color* as *`<addon name>: <theme name>`*; up to 50 per addon.

Models appear under the category *`<addon name>: <category>`*, so they never mix with Kerosene's own or replace them. Kerosene checks every added model like its own and hides the ones the game rejects. Entries are removed when the addon is switched off or stops. A 4th column (a vehicle setup) is ignored in addon files. Locations show under the category *`<addon name>: <category>`* too. At most 2000 of each kind per addon (*Addon Settings > Limits > Max Data Entries*).

## Events

Since API 1.1 (`abi_minor = 1`) an addon can be told when something happens, instead of checking every frame. `subscribe(ctx, type, fn, user)` returns a handle (0 on failure, at most 32 subscriptions), `unsubscribe(ctx, handle)` drops it. Check `KEROSENE_API_HAS(api, subscribe)` first if the addon should also run on an older Kerosene.

| Event | Data |
|---|---|
| `KEROSENE_EVENT_MENU_OPENED`, `_MENU_CLOSED` | none |
| `KEROSENE_EVENT_ENTITY_SPAWNED` | `KeroEntitySpawnedV1`: kind (ped or vehicle), model key, entity reference. Only for peds and vehicles Kerosene creates |
| `KEROSENE_EVENT_PLAYER_MODEL_CHANGED` | `KeroModelChangedV1`: old and new model key (the model changer and restore) |
| `KEROSENE_EVENT_EFFECTS_OFF` | no data: *Turn Everything Off* was used; switch off what your addon applies |
| `KEROSENE_EVENT_DATA_RELOADED` | no data: *Reload Data Files* finished |
| `KEROSENE_EVENT_TELEPORTED` | `KeroTeleportedV1`: where the player was put (x, y, z) and whether it is water |
| `KEROSENE_EVENT_CLEAN_MODE_CHANGED` | `KeroCleanModeV1`: clean recording mode switched on or off |

`get_state` returns flags: `KEROSENE_STATE_MENU_OPEN`, `KEROSENE_STATE_CLEAN_MODE`, `KEROSENE_STATE_HIDDEN_FROM_CAPTURE`. An addon that draws its own overlay should draw nothing while clean mode is set.

Events are only news: an addon can't cancel or change what happened. They arrive on the UI fiber, after the action that caused them, in the order of the Addons page. The data is valid during the callback only, so copy what you need; an entity reference may stop existing later. A faulting event callback counts like any other fault.

## Rules

1. Callbacks run on the UI fiber. Return quickly and never `WAIT`; use `post_job` for that.
2. Don't keep page or item handles across a reload (**Insert**): `kerosene_addon_init` is called again.
3. Don't call Kerosene from `DllMain`. When you want to stop, call `unregister_addon` yourself; otherwise Kerosene notices within a second that your module is gone. Changing a value from code (`item_set_*`) doesn't call your callback.
4. Everything an addon may use is limited and the user can change each limit under *Addon Settings > Limits*: pending jobs (8), items shown on a page (128), pages (32), event subscriptions (32), queued events (64), one notification per 400 ms and 40 log lines per 10 s. A call over a limit returns 0 (or `KEROSENE_QUEUE_FULL` for jobs) and a line is logged once.
5. Every call into your addon is guarded. A crash or exception is logged and counted; at the **Fault Limit** inside the **Fault Window** (default 3 in 30 s) the addon is switched off and stays off, saved by id, until you switch it on again. *Addon Settings* shows its status and last error. A call slower than **Slow Callback Warning** (default 5 ms) is logged, at most once per 10 seconds, and is not stopped.

## Addon Settings

*Addons > Addon Settings* holds everything about addons: **Addons Enabled** (master switch), **Rescan Addons**, **Fault Limit** (1-10), **Fault Window** (5-120 s), **Slow Callback Warning** (0-50 ms, 0 is off), a **Limits** page and an on / off row for every addon with its status. Switching an addon off calls its `kerosene_addon_shutdown` and hides its pages; switching it on calls `kerosene_addon_init` again (`init_reason` is `KEROSENE_INIT_REENABLED`). The choices are saved in `settings.ini` (`addons_enabled`, `addon_job_cap`, `addon_max_items`, `addon_max_pages`, `addon_max_subscriptions`, `addon_max_events`, `addon_notify_ms`, `addon_log_lines`, `addon_fault_limit`, `addon_fault_window`, `addon_slow_ms`, `addon_disabled=id,id`), so an addon you switched off stays off.

## If an addon doesn't show up

Open `ViceHook.log` (next to `ViceHook.dll`) and look for lines starting with `addon `.

| You see | Meaning |
|---|---|
| nothing | the file isn't in the mods folder next to `Kerosene.asi`, or it is a 32-bit build, or it doesn't export both `kerosene_addon_info` and `kerosene_addon_init` |
| `exports kerosene_addon_init but not kerosene_addon_info` | the second export is missing; in C++ both must be inside `extern "C"` |
| `rejected` | the ABI version isn't supported, the `id` is empty or invalid, or another addon already uses it |
| `kerosene_addon_init returned N, so it is switched off` | init returned something other than `KEROSENE_OK` (or crashed); *Addon Settings* shows it as *Failed* |
| `loaded, N page(s)` | it worked; the pages are under **Addons** |
| `faulted in <call> (access violation)` | your code crashed in that callback; three faults in 30 seconds switch the addon off (see *Rules*) |
| `slow` | a callback took longer than *Slow Callback Warning* |

A status of *Failed* in *Addon Settings* means `kerosene_addon_init` returned an error: the reason is shown next to it. Switch the addon off and on to try again, or press **Insert** to reload everything while you work.

## Example

`examples\example-addon` is a complete small addon: one of each kind of item, a counter on the tick, a job, events with a list that changes, its data folder, an added vehicle, and a button that crashes the addon to try the fault guard. `build.bat` builds `ExampleAddon.asi` (run it from the x64 Native Tools Command Prompt for VS) and you copy it next to `Kerosene.asi`.

`examples\chaos-addon` is a larger one that changes the game: a random effect every few seconds (gravity, time scale, launch, explosion, clock, invisibility, health), a countdown overlay that hides in clean mode, and effects that stop on *Turn Everything Off*. It calls ViceHook's natives from its tick, so it builds against the ViceHook SDK in `sdk\vicehook` (or the folder in `VICEHOOK_SDK`); run its `build.bat` from the x64 Native Tools Command Prompt.

Addons are native code in the game process. Only load ones you trust.
