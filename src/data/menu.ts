// The in-game menu tree, mirrored from src/main.cpp and the feature files. Labels and descriptions are the
// plugin's own strings; the web replica on the landing page walks this tree.
import type { VehicleCategory } from '../lib/project';

export type ItemType = 'link' | 'toggle' | 'action' | 'list' | 'info';
export interface MenuItem {
  label: string;
  desc: string;
  type: ItemType;
  to?: string;
  on?: boolean;
  values?: string[];
  value?: number;
  info?: string;
  badge?: 'exp' | 'na';
}
export interface Menu { title: string; items: MenuItem[] }

const link = (label: string, to: string, desc: string): MenuItem => ({ label, desc, type: 'link', to });
const toggle = (label: string, desc: string, on = false, badge?: MenuItem['badge']): MenuItem => ({ label, desc, type: 'toggle', on, badge });
const action = (label: string, desc: string, badge?: MenuItem['badge']): MenuItem => ({ label, desc, type: 'action', badge });
const list = (label: string, values: string[], desc: string, value = 0): MenuItem => ({ label, desc, type: 'list', values, value });
const info = (label: string, value: string, desc: string): MenuItem => ({ label, desc, type: 'info', info: value });

/** Top-level tabs in menu order, with the description the menu shows for each. */
export const mainTabs: { label: string; id: string; desc: string }[] = [
  { label: 'Player', id: 'player', desc: 'God mode, invisibility, wanted level, run speed, vitals.' },
  { label: 'Weapons', id: 'weapons', desc: 'Every weapon by name, loadouts, infinite ammo, explosive rounds and gun modes.' },
  { label: 'Vehicle Spawner', id: 'spawner', desc: 'Every vehicle in the game by category, spawn inside, despawn previous.' },
  { label: 'Vehicle Options', id: 'vopts', desc: 'Repair, performance, indestructible, paint.' },
  { label: 'Wardrobe', id: 'wardrobe', desc: "Jason's and Lucia's clothing, hair, tattoos and accessories: what they wear now, and every item in the game." },
  { label: 'Animations', id: 'anims', desc: 'Every scenario animation in the game (dance, smoke, sit, lean, phone, workout...), on you or nearby peds.' },
  { label: 'Peds', id: 'peds', desc: 'Spawn any ped beside you, or become one. Story, police, gangs, animals and the rest.' },
  { label: 'NPC Inspector', id: 'npc', desc: 'Director mode: scan, select, marker, and command nearby peds.' },
  { label: 'Creator & Freecam', id: 'creator', desc: 'Ghost Observer, detached freecam, saved locations.' },
  { label: 'Teleport & Bookmarks', id: 'marks', desc: 'Waypoint, coordinates and your saved spots.' },
  { label: 'World', id: 'world', desc: 'Freeze traffic and peds, riot mode, clear area, density.' },
  { label: 'Time & Weather', id: 'time', desc: 'Slow motion, time-of-day scrubber, weather.' },
  { label: 'Mission', id: 'mission', desc: 'Force a mission fail.' },
  { label: 'Menu Settings', id: 'settings', desc: 'Position, colours, clean recording mode, diagnostics.' },
];

const density = ['Normal', 'Low', 'None', 'High'];
const weathers = ['Clear', 'Extra Sunny', 'Clouds', 'Overcast', 'Rain', 'Thunder', 'Foggy', 'Smog', 'Clearing', 'Haze', 'Storm'];

export function buildMenus(vehicles: VehicleCategory[], version: string, gameBuild: string): Record<string, Menu> {
  const menus: Record<string, Menu> = {
    main: { title: 'Main Menu', items: mainTabs.map((t) => link(t.label, t.id, t.desc)) },

    player: {
      title: 'Player',
      items: [
        toggle('God Mode', "Invincible and immune to damage. Re-applied every half second, because the game's scripts reset it."),
        toggle('Invisible', 'Hides your character.'),
        toggle('Freeze Player', 'Locks your character in place.'),
        toggle('Police Ignore You', "Police won't react to you."),
        toggle('Everyone Ignores You', 'No ped reacts to you.'),
        toggle('Never Wanted', 'Keeps your wanted level at zero and the cap at 0 stars.'),
        action('Clear Wanted Level', 'Clears your current wanted level.'),
        list('Wanted Level', ['0', '1', '2', '3', '4', '5'], 'The level Set Wanted Level raises you to.', 3),
        action('Set Wanted Level', 'Clears, then raises your wanted level to the value above.'),
        action('Heal & Restore Vitals', 'Full health and all six vitals.'),
        list('Run Speed', ['1.00x', '1.10x', '1.20x', '1.30x', '1.40x', '1.50x'], 'Move rate up to 1.15 plus a speed-limited push while you run. Measured: sprint 7.0 m/s to 8.4 m/s at 1.5x.'),
        toggle('No Ragdoll', "You don't fall over when hit."),
        toggle('Unlimited Stamina', 'Sprint forever.'),
        action('Bring Other Protagonist', 'Moves the other story character in front of you.'),
      ],
    },

    weapons: {
      title: 'Weapons',
      items: [
        link('Give Weapons', 'giveweapons', 'Every weapon in the game by category, with its real name.'),
        link('Ammo', 'ammo', 'Refill, infinite ammo, no reload.'),
        link('Bullets & Gun Modes', 'gunmodes', 'Explosive and incendiary rounds, teleport / delete / force guns, one-hit kills.'),
        action('Give All Weapons', 'Gives you every weapon the game has, with full ammo.'),
        action('Drop Current Weapon', 'Drops the weapon in your hands.'),
        info('Current Weapon', 'Klose K17', "What you're holding."),
      ],
    },
    giveweapons: {
      title: 'Give Weapons',
      items: [
        action('Give All Weapons', 'Every weapon below, with full ammo.'),
        ...['Pistols', 'Revolvers', 'SMGs', 'Assault Rifles', 'Rifles', 'Machine Guns', 'Shotguns', 'Sniper Rifles', 'Heavy & Launchers', 'Throwables', 'Melee', 'Tools & Other'].map(
          (c) => action(c, `Every weapon in ${c}, by its in-game name. Goes into the story character's real inventory, with full ammo.`),
        ),
        info('Weapons Found', '113', "Names from the game's own text table; only hashes the game accepts as weapons are listed."),
      ],
    },
    ammo: {
      title: 'Ammo',
      items: [
        action('Refill All Ammo', 'Max ammo for every weapon.'),
        toggle('Infinite Ammo', 'Keeps the weapon in your hands full.'),
        toggle('No Reload', 'Bottomless magazine.'),
        action('Remove All Ammo', 'Empties every weapon.'),
      ],
    },
    gunmodes: {
      title: 'Bullets & Gun Modes',
      items: [
        list('Impact Effect', ['None', 'Explosive', 'Incendiary', 'Teleport Gun', 'Delete Gun', 'Force Gun'], 'What happens where your shots land.'),
        list('Explosion Type', Array.from({ length: 81 }, (_, i) => String(i)), 'Explosion type 0-80 for explosive rounds.', 2),
        toggle('Explosion Sound', 'Audible explosions.', true),
        toggle('One-Hit Kills', 'Any ped you shoot dies at once.'),
      ],
    },

    spawner: {
      title: 'Vehicle Spawner',
      items: [
        toggle('Spawn Inside', "Seat you in the driver's seat as soon as it spawns. Off: it appears 6 m in front of you.", true),
        toggle('Despawn Previous', "Delete the last vehicle you spawned when you spawn the next one (never while you're sitting in it).", true),
        action('Delete Last Spawned', 'Remove the last vehicle you spawned.'),
        link('Search All Vehicles', 'vsearch', 'Find any vehicle by name.'),
        action('Spawn by Model Name...', 'Type a model name or a 64-bit key (0x...). Keeps exactly what you typed.'),
        action('Add Current Vehicle to List', 'Sit in any vehicle (a police car, a mission car...) and press this: its exact key is saved to vehicles.txt.'),
        ...vehicles.map((c, i) => link(`${c.name}`, `veh${i}`, `${c.models.length} models.`)),
      ],
    },
    vsearch: {
      title: 'Search All Vehicles',
      items: [action('Search...', 'Type part of a model name, e.g. "dom" for every Dominator.')],
    },

    vopts: {
      title: 'Vehicle Options',
      items: [
        action('Instant Repair', 'Fix engine, body and fuel tank, and wash it.'),
        action('Fix Tyres', 'Repair every tyre.'),
        toggle('Auto Repair', "Keep the vehicle you're in fully repaired."),
        toggle('Indestructible', "Your vehicle can't be damaged and its tyres can't burst."),
        list('Engine Power', ['x1', 'x2', 'x5', 'x10', 'x25', 'x50'], 'Engine power multiplier, held every frame while you drive.'),
        action('Max Performance', 'Engine x5, +40% top speed, indestructible, repaired.', 'exp'),
        action('Speed Boost', "Adds 15 m/s in the direction you're facing."),
        action('Stop', 'Brings the vehicle to a dead stop.'),
        action('Flip Upright', 'Puts the vehicle back on its wheels.'),
        action('Delete Current Vehicle', "Removes the vehicle you're in (you're put on foot first)."),
        action('Apply Custom Paint', 'Not possible yet: no vehicle colour setter exists in 1.0.2.1. The RGB sliders are wired for when one is found.', 'na'),
        action('Upgrade Parts (Engine, Brakes, Gearbox)', 'Not possible yet: no mod setter in this build.', 'na'),
      ],
    },

    wardrobe: {
      title: 'Wardrobe',
      items: [
        list('Character', ['Jason', 'Lucia'], 'Whose wardrobe to open.'),
        link('Wearing Now', 'wearing', 'Exactly what the character is wearing, by name.'),
        ...['Tops', 'Shirts', 'Hoodies', 'Jackets', 'Pants', 'Shoes', 'Hats', 'Glasses', 'Hairstyles', 'Tattoos'].map((c) =>
          action(c, `Every owned item in ${c}. Turn off Wardrobe Items Only to browse the full 6,311-item catalog.`, 'exp'),
        ),
        toggle('Wardrobe Items Only', 'Only what the character owns. Off: the whole catalog (items not owned yet are marked).', true),
        link('Saved Outfits', 'wearing', 'Up to 5 per character. Change back, or return to the original outfit.'),
      ],
    },
    wearing: {
      title: 'Wearing Now',
      items: [
        info('Top', 'Hinterland Logo T-Shirt (Faded Black)', 'Real names from the game\'s item database and English text tables.'),
        info('Hair', 'Shaggy Side Fringe', 'Hair & body: hairstyles, colour, facial hair, brows, makeup, nails, tattoos, piercings, grills.'),
        info('Shoes', 'Ankle Cushion Logger Boots (Tan Suede)', 'Switch between every owned item in 43 categories.'),
        action('Take Off Everything', 'Removes every clothing item.', 'exp'),
        action('Restore Story Outfit', 'Puts the mission outfit back.', 'exp'),
      ],
    },

    anims: {
      title: 'Animations',
      items: [
        list('Play On', ['You', 'Nearest Ped', 'Everyone Nearby'], 'Who plays the animation.'),
        toggle('Anchor at Your Position', 'Play in place, or anchored where you stand.'),
        toggle('Play Intro', 'With or without the scenario intro.', true),
        ...['Stand', 'Sit', 'Lean', 'Lying Down', 'Dance', 'Smoke & Drink', 'Phone & Camera', 'Workout', 'Work & Chores', 'Jason', 'Lucia', 'Animals'].map((c) =>
          action(c, `Scenario animations in ${c}, labelled from the clip dictionaries they play.`),
        ),
        action('Stop', 'Ends the animation.'),
        action('Random', 'Any of the 1,424.'),
      ],
    },

    peds: {
      title: 'Peds',
      items: [
        link('Ped Spawner', 'pedspawner', 'Spawn any ped in front of you: every category in the list, from story characters to animals.'),
        link('Model Changer', 'changer', 'Become any ped the game accepts: story characters, police, gangs, animals and more.'),
        action('Story Characters', 'Jason, Lucia and the other persistent story characters.'),
        link('Wardrobe (Jason & Lucia)', 'wardrobe', 'Every piece of clothing, hairstyle, tattoo and accessory in the game.'),
        link('Animations', 'anims', 'Every scenario animation in the game, on you or the peds around you.'),
        action('Restore Original Character', "Back to your own story character, where you're standing now."),
        info('Current Model', 'player_story000_00', "The model you're playing as."),
      ],
    },
    pedspawner: {
      title: 'Ped Spawner',
      items: [
        toggle('Despawn Previous', 'Delete the last ped this spawner made when you spawn the next one.'),
        action('Delete Last Spawned', 'Remove the last ped this spawner made.'),
        action('Delete All Spawned', 'Remove every ped this spawner made that is still in the world.'),
        action('Search All Peds', 'Find a ped by name and spawn it.'),
        action('Spawn by Model Name...', 'Type an internal model name (e.g. a_c_shark), or a 64-bit key (0x...).'),
        ...['Player & Protagonists', 'Story Characters', 'Police & Law', 'Gangs', 'Animals', 'Service & Workers', 'Mission & Other'].map((c) =>
          action(c, `Peds in ${c}. Select one to spawn it in front of you.`),
        ),
        toggle('Show Rejected Models', "Also list names the game rejected (they can't be used)."),
        info('Models Checked', '2,319', 'Every name is checked against the running game in the background.'),
      ],
    },
    changer: {
      title: 'Model Changer',
      items: [
        action('Search All Peds', 'Type part of a model name, e.g. "police" or "shark".'),
        ...['Story', 'Police & Law', 'Gangs', 'Ambient Men', 'Ambient Women', 'Animals'].map((c) => action(c, `Ped models in ${c}. Each is checked in game; rejected ones are hidden.`)),
        toggle('Show Rejected Models', "Also list names the game rejected (they can't be used)."),
        info('Models Checked', '2,319', 'Every name is checked against the running game in the background.'),
      ],
    },

    npc: {
      title: 'NPC Inspector',
      items: [
        toggle('Scan Nearby Peds', 'Keep a list of the peds around you, refreshed every second, to cycle through.', true),
        action('Next Ped', 'Select the next ped in the scan (nearest first).'),
        action('Previous Ped', 'Select the previous ped in the scan.'),
        action('Select Aimed Ped', "Select the ped you're aiming at (hold aim on them, then press this)."),
        toggle('3D Selection Marker', 'Floating marker above the selected ped, with its name and distance.', true),
        info('Selected', 'a_m_y_beach_01  12 m', 'The ped your commands go to.'),
        toggle('Lock Tasks', 'Stop ambient reactions from cancelling the commands below.'),
        action('Freeze', 'Pin the selected ped in place.'),
        action('Unfreeze', 'Release a frozen ped.'),
        action('Clone', 'Create a copy of the selected ped next to it (same model).'),
        action('Delete', 'Remove the selected ped from the world.'),
        action('Bring to Me', 'Move the selected ped in front of you.'),
        list('Weapon Set', ['Pistols', 'SMGs', 'Rifles', 'Shotguns', 'Heavy'], "Which of the game's weapon sets to hand over."),
        action('Give Weapons', 'Give the selected ped the weapon set above (replaces what it carries).'),
        action('Flee From You', 'The selected ped runs away from you.'),
        action('Attack You', 'The selected ped fights you.'),
        action('Hands Up', 'Hands up, facing you, for 10 seconds.'),
        action('Jump', 'Jump on the spot.', 'exp'),
        action('Play Scenario', 'Start a scenario on the selected ped.'),
        action('Next Outfit', 'Swap the selected ped for the same character in its next outfit variant (_00 -> _01).'),
      ],
    },

    creator: {
      title: 'Creator & Freecam',
      items: [
        toggle('Ghost Observer Mode', 'One switch (F9): freeze, invisible, everyone and police ignore you, detached freecam.'),
        toggle('Detached Freecam', 'WASD to fly, mouse to look, Space/E up, Ctrl/Q down, Shift fast, Alt slow, Z/X zoom.', false, 'exp'),
        list('Flight Speed', ['0.25x', '0.5x', '1x', '2x', '4x', '8x'], 'Freecam flight speed.', 2),
        list('Field of View', ['30', '40', '50', '60', '70', '80', '90'], 'Applies in script-camera mode.', 3),
        action('Move Player to Camera', 'Teleport your character to where the camera is.'),
        link('Saved Locations', 'marks', 'Your named X, Y, Z bookmarks.'),
        info('Camera Mode', 'script camera', 'Script camera (detached) or no-clip fallback.'),
      ],
    },

    marks: {
      title: 'Teleport & Bookmarks',
      items: [
        action('Save Current Location...', "Name it, and it's saved to bookmarks.txt (vehicle position when driving)."),
        action('Save Camera Location...', 'Save where the freecam is (freecam must be on).'),
        action('Teleport to Waypoint', 'Waits for the ground to load before dropping you.'),
        action('Go to Coordinates...', 'Type X Y Z (spaces or commas).'),
        info('Current Position', '-1043.2, 4377.9, 18.6', 'Where you are now.'),
        action('Ocean Drive Rooftop', 'Go to this bookmark (your vehicle comes with you).'),
        action('Port Gellhorn Bridge', 'Go to this bookmark (your vehicle comes with you).'),
        action('Keys Overlook', 'Go to this bookmark (your vehicle comes with you).'),
      ],
    },

    world: {
      title: 'World',
      items: [
        toggle('Freeze Traffic & Peds', 'Every car and pedestrian around you stops dead.'),
        toggle('Riot Mode', 'Everyone nearby turns on each other.'),
        toggle('Riot Includes You', 'Rioters may target you too.'),
        list('Clear Radius', ['25 m', '50 m', '100 m', '250 m'], 'Radius for Clear Area.', 1),
        action('Clear Area', 'Removes peds, vehicles, fires and debris around you.'),
        list('Traffic Density', density, 'Held every frame. None = empty streets.'),
        list('Pedestrian Density', density, 'Held every frame.'),
        toggle('Peds Flee From You', 'Every ambient ped runs from you.'),
        toggle('No Random Police', 'No ambient police are created.'),
        list('Gravity', ['Normal', 'Low', 'Very Low', 'None'], 'World gravity level.'),
      ],
    },

    time: {
      title: 'Time & Weather',
      items: [
        list('Slow Motion Preset', ['1.0x', '0.5x', '0.25x', '0.1x'], 'Game speed presets.'),
        list('Hour', Array.from({ length: 24 }, (_, h) => `${String(h).padStart(2, '0')}:00`), 'Time-of-day scrubber.', 19),
        action('Morning 07:00', ''),
        action('Noon 12:00', ''),
        action('Sunset 19:00', ''),
        action('Midnight 00:00', ''),
        toggle('Freeze Clock', 'Stops time from passing.'),
        list('Weather', weathers, 'Changes the weather as you scroll.'),
        toggle('Keep This Weather', "Re-applies the weather every 5 s so the game can't change it."),
        action('Back to Normal Weather', 'Hands the weather back to the game.'),
      ],
    },

    mission: {
      title: 'Mission',
      items: [
        action('Force Mission Fail (Wasted)', "Press twice. Gets you wasted so the game's own fail screen runs.", 'exp'),
        action('Abort Mission Directly', 'Not possible yet: no abort native in this build.', 'na'),
        action('Skip to Next Checkpoint', 'Not possible yet: no checkpoint native in this build.', 'na'),
      ],
    },

    settings: {
      title: 'Menu Settings',
      items: [
        list('Accent Color', ['Vice Violet', 'Neon Pink', 'Ocean Cyan', 'Sunset Drive', 'Miami Mint', 'Christmas (Limited)'], 'Neon accent for the selection bar, sliders and gradients.'),
        toggle('Show Logo Banner', 'Your logo (Kerosene\\logo.png) in the header, or the drawn wordmark.', true),
        toggle('Footer Key Hints', 'Show the controls under the menu.', true),
        toggle('Pricedown Headings', "Page titles in the GTA Pricedown font. Off: the overlay's Segoe UI.", true),
        toggle('Experimental Options', 'EXP features are on by default. Turn off to lock them.', true),
        toggle('Clean Recording Mode', 'F8. Hides every Kerosene drawing and notification for OBS.'),
        link('Diagnostics', 'about', "What this game build supports, checked live."),
        action('Reload Data Files', 'Re-read vehicles.txt, peds.txt and bookmarks.txt from the Kerosene folder.'),
        action('Turn Everything Off', 'Switch off every Kerosene effect: player, world, NPC, freecam.'),
        action('Reset UI', 'Default position, size and colours.'),
        link('About', 'about', 'Version, credits and licences.'),
      ],
    },
    about: {
      title: 'About',
      items: [
        info('Kerosene', 'v' + version, 'A story-mode menu for GTA VI under VIctory, built on the ViceHook SDK.'),
        info('Target', gameBuild, 'Every native id in this plugin was checked against this build.'),
        info('Vehicle Models', `${vehicles.reduce((n, c) => n + c.models.length, 0)}`, 'Accepted by the game / checked / listed.'),
        info('Offline Only', 'yes', 'Story mode only. Kerosene never touches online play.'),
      ],
    },
  };

  vehicles.forEach((c, i) => {
    menus[`veh${i}`] = {
      title: c.name,
      items: [
        action(`Search in ${c.name}`, 'Filter this category by name.'),
        ...c.models.map((m) => action(m, `Spawn ${m}. Key = low 64 bits of MurmurHash3_x64_128 of the name.`)),
      ],
    };
  });

  return menus;
}
