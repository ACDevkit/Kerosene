# Wardrobe and ped outfits: what is known (2026-12-05, game 1.0.2.1)

Working today (src/wardrobe.cpp): the story characters' clothes are inventory items under character 0x4F31C2D3 >
wardrobe 0x350BCC77 (slot 0x3DABBFA7); _INVENTORY_EQUIP_ITEM_WITH_GUID wears an owned item, VI_GIVE_ITEM_TO_PED_ASYNC adds one.
Known gap: the on-screen look doesn't always update after a wear (README, known limitations).
Not available: clothing components on other peds (no component/variation natives in the 6,829-native list); outfit
variants of a ped model work (Peds menu).

Leads from other projects (not tried in game unless noted):
- letilav0/VISE (`docs/re-deep/player-swap-and-mods-1.0.2.1.md`, `discovered-unnamed-natives`): story-character outfit natives
  _SET_PERSCHAR_OUTFIT 0x12E2F421D207632D (character hash, outfit hash) and its getter 0x8213FCAC2369AA2B. Kerosene's lab
  command `pout CHAR [OUTFIT]` already calls both, so the probe is `pout 0x<character hash>` to read, then with an outfit hash.
  Others listed there: _COPY_PED_OUTFIT_TO_COLLECTION, _INSERT_OUTFIT_COLLECTION_ITEM, _REQUEST_OUTFIT_FROM_MODEL.
- Travers' closed-source trainers claim to wear any clothing item by name (colour variants, full outfits, situational outfits), so
  it is possible; how isn't public.
- Save editors only cover money, ammo and stats on PS5 saves.
Next step if picked up: after a wear, call the outfit-refresh natives above on the character to see whether the look updates.
