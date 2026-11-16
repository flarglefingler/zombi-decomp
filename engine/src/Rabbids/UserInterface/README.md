# UserInterface: What the player sees: the HUD, the GamePad apps, dialogues and menus

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); what the player sees: the HUD, the GamePad apps, dialogues and menus.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: hud, drc, inventory, dialog, the menus of flow
Holds: the folders `GamePad/`, `Hud/`, `Menus/`; 1 files (`DialogManager`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Inventory` is the player's item store, not a screen: it moves to `Player/Inventory` (the screen is `GamePad/AppInventory`); `TutorialManager` comes in from `Managers` (to `Hud`); `Dialogue/` folds into this folder (`DialogManager`), the one-app folders of `GamePad/` fold into `GamePad/`.
Docs: [docs/gameplay/firearms.md](../../../../docs/gameplay/firearms.md), [docs/gameplay/game_manual.md](../../../../docs/gameplay/game_manual.md), [docs/gameplay/inventory.md](../../../../docs/gameplay/inventory.md), [docs/gameplay/minimap.md](../../../../docs/gameplay/minimap.md)
