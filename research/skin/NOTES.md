# Skin layers: what is known (game 1.0.2.1)

src/skin.cpp uses all of this. "In game" was seen in game; the rest comes from the game's files and code.

## Layers
- Tan, freckles, scars, dirt, mud, body paint... are pieces (tag 2D497CDB = `skinlayer` 4ED5BF9D), like clothes: 1,093 base
  ones in 274 categories, plus the category `skintone` (2B7F9BC8) with 128 tones. 90 categories have a name found by
  hashing (`<kind>_body` / `_head` / `_legs`); the other 184 don't.
- A piece holds a layer number (tag 37192355) and a strength 0 to 100 (tag AE947435). The game reads the strength as it
  builds the skin, so a worn layer whose strength changed has to go on again. (in game)
- `data/metadata/pedskinappearance.zmt` (data.rpf) defines the layers by number, with the key of each one's mask texture
  (`peds_loose.ttpf`).
- The game calls a tan `suntan`: environment_suntan_head 56B9E6B8, _body DAFC38D7, _legs 7DEF79EA (8, 22 and 23 patterns).
- No tone piece at all is a tone too: the colour of the body itself. Lucia has none; Jason has one. (in game)
- A layer goes on only when a registered kit defines it (`looks::pinKit`, before the piece is first asked for: #317).
  `data/skin_items.txt` lists the kits, read from the game's character kits.

## Scars
- `scars_body/_head/_legs` (8FAF94B4, 4DF80F3A, 3C99DACA; one style each) have blotchy masks: burn scars.
- The scars that are lines have unnamed categories. Told by their masks, and seen in game on Lucia; mostly gang members wear them:
  arms 834701CB, 4758F393, EFDBB318, A7D9CAF0 (right),
  5349DE06, 41983AA3, D7D99404, EFFC976D, left hand B4C0E4BE (one style each; the arms from
  5349DE06 on are the left one);
  torso 7900BAE7 (right side, 6), 6BAA89F8 (left side, 7), 106C0C58 (stomach, 1).
- With all nine arm scars on, only those of the right arm showed; the left ones came up once the first four were off.
- 9FF7EF68 / 1C6AA108 / F621D393 (upper body, head, legs; cs_raul) are open burns, not scars. (in game)

## A look's own layers
- An NPC's look has its layers in two lists (tags 37192355 and AE947435), not as pieces: `metaped::worn` doesn't show them.
  Every ped in that look shares the lists in memory.
- 00FA1350 builds the list of a body's skin: the look's layers first, then the worn ones. It reads them through
  00FA1680 (body, tag, parts, out: hashes) and 00FA1440 (body, tag, out: numbers); body is the ped's MetaPed + 0xC8, which
  comes from 00FE83B0 (ped's number at ped + 0x9C).
- Skin wears the look's layers as pieces and hooks 00FA1680: for your body only, the numbers of those layers are 0 in the
  copy it hands out, so the game skips them. The shared lists are never written. (in game: another ped in the same look
  doesn't change)
- Places (027BF6C0, 010D5320, 00333E60): each part of the body has 1 to 4 places for a kind of layer; tan and sunburn
  share 3. What doesn't fit is dropped without a word, and a layer with strength 0 takes a place too. That's why the
  look's layers are hidden by number and not by strength.

## The list of pieces
- Each piece put on by itself is a record in MetaPed + 0x150 (count + 0x154). At 24 the game (02778520) refuses every piece,
  a whole look too, and a record only goes when the next piece goes on. A whole look is one record, so Skin has Jason or
  Lucia built again from what they wear (`metaped::rebuild`) when the room runs out: 22 records to 1 (in game).

## Strength
- 00065FB0 (table 0 to 2, item) returns a piece's definition; its number tags: pointer + 0x48, count + 0x50, 24 bytes each
  (key + 0, count + 0xC, pointer + 0x10). Skin writes the strength there, checks everything first, and puts it back on Restore.

## Wetness and sweat
- 04E726B0 (ped's number): + 0x94 the water line (-1 feet, 0 middle, up to 1.99), + 0x9C its level, + 0x3A0 / 3A4 / 3AC the wetness of
  the whole body, + 0x374 sweat. `_SET_PED_WETNESS_AMOUNT` sets the line's level and the whole body at once, which hides the line.
- `SET_PED_SWEAT` takes 0 to 1 and holds it until it gets a negative number.
