// The 25 requested features and where each one stands, condensed from README.md "Feature status".
// verified: checked in the running game. done: built on natives checked by ViceMenu / ViceHook / ScriptHook VI.
// exp: natives exist but GTA VI arguments are unconfirmed. partial: part works, part has no native. na: no native yet.
import { vehicleCount } from '../lib/project';

export type Status = 'verified' | 'done' | 'exp' | 'partial' | 'na';

export interface Feature { n: number; area: string; name: string; status: Status; note: string }

export const statusLabel: Record<Status, string> = {
  verified: 'Works in game',
  done: 'Done',
  exp: 'Experimental',
  partial: 'Partial',
  na: 'No native yet',
};

export const features: Feature[] = [
  { n: 1, area: 'Data', name: 'Vehicle model names from .rpf', status: 'done', note: `${vehicleCount} names; every one hashes to a key in the game's vehicle table. tools/extract_models.py rebuilds the list from your files.` },
  { n: 2, area: 'Data', name: 'Ped model names from .rpf', status: 'done', note: '2,319 names, each checked in game; the ones the game rejects are hidden.' },
  { n: 3, area: 'Menu', name: 'Multi-page menu, submenus, back', status: 'done', note: '14 top-level menus, paging, search in every long list.' },
  { n: 4, area: 'Vehicles', name: 'Categorised spawner', status: 'verified', note: 'Own creation path through the game\'s TLS slot. Super, Sports, Muscle, Emergency, Helicopters, Planes, Boats, Unreleased and more.' },
  { n: 5, area: 'Vehicles', name: 'Spawn inside', status: 'done', note: 'Off: the vehicle appears 6 m in front of you.' },
  { n: 6, area: 'Vehicles', name: 'Despawn previous', status: 'verified', note: 'Never while you are sitting in it.' },
  { n: 7, area: 'Vehicles', name: 'Custom RGB paint', status: 'na', note: 'No vehicle colour setter exists in 1.0.2.1. Sliders are wired for when one is found.' },
  { n: 8, area: 'Vehicles', name: 'Performance upgrades, instant repair', status: 'partial', note: 'Repair, auto repair, indestructible, engine x1-x50 work. Top speed boost is EXP. Part upgrades have no setter.' },
  { n: 9, area: 'Peds', name: 'Player model changer', status: 'verified', note: 'Story, police, gangs, animals. You keep your seat in a vehicle; your story character comes back if the borrowed ped dies.' },
  { n: 10, area: 'Peds', name: 'Clothing & hair editor', status: 'exp', note: 'Wardrobe for Jason and Lucia over 43 categories and a 6,311-item catalog. On-screen look does not refresh yet.' },
  { n: 11, area: 'NPC', name: 'Nearby NPC scanner', status: 'verified', note: 'Reads the game\'s own nearby-ped array.' },
  { n: 12, area: 'NPC', name: '3D marker above selected NPC', status: 'done', note: 'Drawn on ViceHook\'s overlay; GTA VI has no 3D draw natives.' },
  { n: 13, area: 'NPC', name: 'NPC clothing & appearance', status: 'partial', note: 'Outfit swap works in game. Component editing has no native.' },
  { n: 14, area: 'NPC', name: 'Give weapons to NPC', status: 'done', note: 'The game\'s weapon sets. For you: the full Weapons menu.' },
  { n: 15, area: 'NPC', name: 'Freeze, unfreeze, clone, delete', status: 'verified', note: 'All four checked in game.' },
  { n: 16, area: 'NPC', name: 'Flee, attack, animations, scenarios', status: 'verified', note: '1,424 scenario animations. Playing a single clip alone has no native yet.' },
  { n: 17, area: 'World', name: 'Freeze traffic, riot, clear area', status: 'verified', note: 'Built on the confirmed scan, freeze and combat natives.' },
  { n: 18, area: 'Creator', name: 'One-click Ghost Observer', status: 'done', note: 'F9: freeze, invisible, everyone and police ignore you, freecam.' },
  { n: 19, area: 'Creator', name: 'Detached freecam, WASD + mouse', status: 'exp', note: 'Script camera checked in game and remembered; no-clip fallback if none renders.' },
  { n: 20, area: 'Creator', name: 'Freecam speed & FOV', status: 'done', note: 'FOV applies in script-camera mode.' },
  { n: 21, area: 'Creator', name: 'Hide menu HUD for OBS', status: 'done', note: 'F8 hides every Kerosene drawing. The game\'s own HUD can\'t be hidden (no natives).' },
  { n: 22, area: 'Teleport', name: 'Coordinate bookmarks', status: 'done', note: 'bookmarks.txt: name, rename, overwrite, delete. Plus waypoint and typed coordinates.' },
  { n: 23, area: 'Time', name: 'Slow motion 0.1 / 0.25 / 0.5 / 1.0', status: 'done', note: 'Plus a fine slider.' },
  { n: 24, area: 'Time', name: 'Time-of-day scrubber, weather', status: 'done', note: '11 weathers tested in game.' },
  { n: 25, area: 'Mission', name: 'Abort mission / checkpoint skip', status: 'partial', note: 'Force Mission Fail (EXP) runs the game\'s fail screen. Direct abort and checkpoint skip have no native.' },
];

export interface RoadmapItem { name: string; state: 'shipped' | 'next' | 'planned'; note: string }

export const roadmap: RoadmapItem[] = [
  { name: 'Teleport to Waypoint', state: 'shipped', note: 'Drop a map pin, press one row. Waits for the ground to stream in before dropping you.' },
  { name: 'Undo Last Teleport', state: 'next', note: 'One step back to where you stood before any teleport, bookmark or waypoint jump.' },
  { name: 'Partner controls', state: 'next', note: 'Partner invincible, teleport to partner, bring partner. Bring Other Protagonist already works.' },
  { name: 'Keybinds & favourites in a config file', state: 'planned', note: 'Rebind F7, F8 and F9 in settings.ini, and keep favourite cars between sessions. Outfits already save to outfits.ini.' },
  { name: 'Bodyguard spawner', state: 'planned', note: 'Loyal peds built on the spawn, weapon and task code that already works in the NPC Inspector.' },
  { name: 'Add-on auto-detect', state: 'planned', note: 'Pick up add-on vehicles and peds without editing vehicles.txt by hand.' },
];
