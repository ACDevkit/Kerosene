# Focus meter (Refill Focus, Infinite Focus)

Game build 1.0.2.1 (larp), 2026-12-09, through ViceConsole named natives with `me`.

The Focus meter is the player's **special ability, slot 0**:
- `IS_SPECIAL_ABILITY_ENABLED me N`: slots 0 and 1 true, 2 and 3 false.
- `VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT me 0`: **13** with the bar full (Focus level 1/4 in the fitness app); slot 1 reads 0.
  It drops while Focus is used and refills slowly (about +0.2/s) when it isn't.
- `VI_CHARGE_SPECIAL_ABILITY me 0 100.0 true false`: adds up to about 7 a call (13 -> 20, above "full"; the bar shows full).
- `VI_FILL_PLAYER_SPECIAL_ABILITY_PART me 0 0..3`: no visible effect.
- `IS_SPECIAL_ABILITY_ACTIVE me 0`: true while Focus (slow motion) is on.

**Infinite:** a charge every 0.5 s for 45 s while the player used Focus: the amount stayed 13.5-18.6 while active, and the
player saw the bar never go down. oakboat/gta6master hooks the meter's apply-delta function instead (focus_lock.cpp);
the natives make that unnecessary.
