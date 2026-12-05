# Cash research (2026-12-05, game 1.0.2.1)

Goal: Unlimited / set cash. Result: the balance can be read, not written. Set cash parked as N/A; the read ships in
0.8.0 as Player > Cash (read only, EXP), from `player::walletRecord` in `src/player.cpp`.

## What works
- The story wallet is inventory item 0x7C407083, slot 0xF8248DC6, under the active character's tree
  (7B78A969 > ED7F9A66 > wallet; character slot D07C7F8D). Record +0x30 = quantity = the cash on screen.
- Read: _INVENTORY_GET_INVENTORY_ID_FROM_PED -> INVENTORY_GET_GUID_FROM_ITEMID(inv, zero, item, slot, out) ->
  INVENTORY_GET_INVENTORY_ITEM(inv, guid, out, FALSE) (returns a copy). Lab: `wallet`. Menu: Player > Cash.
- Snapshot diff (lab `tree`, tools\re\invdiff.py): spending 33 changed 7C407083@F8248DC6 q 2480 -> 2447.

## What doesn't
- SET_PED_MONEY / GET_PED_MONEY: a separate 16-bit carried-cash field (999999 -> 16959), never touches the wallet.
- STAT_ID_*: not keyed by joaat of the name. STAT_ID_IS_VALID faulted (0xC0000005) and froze the game. `statscan`
  was removed from the lab for 0.8.0 (code archived, see below).
- A shop purchase (clean trace, 2962 -> 2959) adds a worn wardrobe item and debits the wallet through the
  transaction natives 0x6798EC4CB000A1CB, 0xEA985A67AAF84F7A, 0x61AFCD525911DC6C, 0xDB7F6CAE1493F80E,
  0xC18C6FA3D796192A, 0xCF585BE8C3E5AD49, 0x7DD4B79896E5E480 (opaque 64-bit handles and data blocks). No named
  inventory write native is called, so there is nothing to replay.
- Memory poke: `walletfind` (private RW memory, 11.7 GB in ~8 s) found only the probe's own stack copy of the GUID
  (two hits at 0x4853BFxxxx, no item/quantity fields after it). The game doesn't keep the GUID inline. `walletfind2`
  (item 7C407083 with the quantity 0x20 later, all memory types) froze the game; a private-only retry crashed it.
  Dropped: it's risky and a write wouldn't show whether the HUD or save accept it.

## If picked up again
Trace the transaction natives' data blocks during a purchase (peek the blocks) to see if a sale or reward can be
built, or wait for those natives to get names. Reading the balance for an on-screen display is safe.

## Register robbery trace (2026-12-05, 05:40-05:54)
Counts during a register robbery (3,363 -> 4,238, +875) showed the shop purchase natives 6798 / EA98 once each
(they also appear at idle, so they are generic), DB7F polled 12 times, and no 61AF / C18C / CF58 / 7DD4.
Traced with arguments: 0xEF0DACEE0FEC2E10(slot, 0x81DBF0B9, amount) was called with 450, 300, 300, 110, 15, 15;
450 + 300 + 110 + 15 = 875 = the payout. 0x06400395719392FD(slot) followed for slots 0..4 (collect).
Replayed from a plugin during the robbery (lab: native EF0D 0 0x81DBF0B9 5000, then native 0640 0), both ran with no
fault and the cash rose by only the normal 422 (4,238 -> 4,660): they do not credit the wallet outside the script.
A second trace of 15 rarely-called robbery natives (F797, 0307, 5259, 3BFB, 63DA, 3478, DBEA, 3F09, 0F6E, B6F2,
BA77 and others) showed only entity / item handle calls, none with the payout amount (4,660 -> 4,949, +289).
The payout credit was not found. Parked as N/A.

## Removed lab code (0.8.0 cleanup, 2026-12-05)
`walletfind`, `walletfind2`, `walletset`, `walletset2` and `statscan` froze or crashed the game and were removed from
`src/lab.cpp` before release. Their code (the scanChunk / findGuid / findItemQty scanners, peek32 / poke32 and the
command bodies) is kept, not built, in `lab_memscan_archive.cpp.txt` in this folder. Don't run them again.
