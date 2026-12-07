# Known limits (alpha)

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
- **Player > Add Cash to Current Character** is EXP on game build 1.0.2.1 and uses the controlled character's own spendable wallet. An NPC that lacks a separate wallet cannot receive spendable cash through this action.
- larp only: larp itself can stop with "GPU device removed" after a while (its own GPU work fails). The fix is
  the NVIDIA driver setting 0x001abc0f (GIMZZY's play.cmd offers to set it; for plain larp the CNF announcement has the NVIDIA Profile Inspector steps). See `research\larp\NOTES.md`.
- World: Clear Area clears with Kerosene's own deletion and works; its **Spare Story Missions** check (by the game's
  population type) and the game's own `CLEAR_AREA` flags aren't confirmed in game yet, and Traffic / Pedestrian Density,
  Peds Flee, No Random Police and Gravity are EXP (never checked in game). Density changes how many *new* cars and
  people appear; Clear Area removes what's already there.
- Revealing the map (World > Reveal Map): the fog reveal native needs a fog-map hash and none tried works; the game
  clears the fog itself, so its scripts don't show the hash. See `research\map\NOTES.md`.
- Bodyguards: police outfits can't be bodyguards. In this game a police model won't fight police and goes after you
  when the police come for you, whatever Kerosene sets (its group, law flags, combat profile), so the SWAT types are gone
  and a cop can't be recruited (0.9.1). See `research\bodyguards\POLICE.md`.
- Vehicle Spawner > Placement > On the Road is EXP: the game's road nodes (GET_CLOSEST_VEHICLE_NODE_WITH_HEADING) aren't
  checked in game yet; Beside You is the default. `lab vplace` shows what a spawn would do.
- larp only: larp has its own first-person view (F7, and its F10 menu). While it's on, Kerosene's First Person can't
  turn it off: use one of the two.
- Ped relationship groups (who likes or hates you) and wanted-level tuning: not in the menu yet. Their natives
  aren't verified in GTA VI and the game's own scripts don't call them. See `research\relationships\NOTES.md`.
