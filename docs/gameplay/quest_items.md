# The quest items' screen

The Prepper pad's gear ("MY GEAR"): the survivor's quest items (the pad, the keys, the tools), the mission items and documents, and the backpack. The application, `rabbids::APPQuestItems`, holds the entries ([inventory.md](inventory.md) 9.1, its entries, add, counts and the backpack's slots); this is its screen (`Rabbids/UserInterface/GamePad/app_quest_items_screen.cpp` and the events of `app_quest_items.cpp`). Conventions as [flow.md](flow.md); the GamePad's framework as [inventory.md](inventory.md) 9.

The Prepper pad's entry (item 520, its count the pad's level) and its upgrades are [pad_upgrades.md](pad_upgrades.md). What isn't mirrored is in T160 of [../deviations.md](../deviations.md); the check is 5.

## 1. On PC [V]

With the backpack open (Tab), V turns the carousel to "2 - MY GEAR" (HUD_COMMANDER, FIRe's player 2: the DRC manager's `dps_quest_items`): the backpack's line (its slots), a grid of 15 quest items (5 × 3, `dps_quest_slot_0`..`14`), the three mission items or documents (`15`..`17`) and the backpack (`18`). The stick (W A S D) moves the selection through the grid, a click on a slot holding an item selects it; the selected item's icon, title and description show beside it.

## 2. The events [V]

- **`initQuestItemEvent`** (`0x10211450`): the inventory application's line (`0x101F6F20`: "%ls %i" of its object's text file 0 entry `0x16`, "SLOTS", and its `m_NbSlot`), "", and the backpack's picture: 1 without a backpack or with the little one (`0x214`), 2 the medium (`0x215`), 3 the big (`0x216`), 3 more for a woman's survivor (the game player's `+0x3E8`). Sent at the readiness (before the entries are emptied and restored) and when a bigger backpack is added.
- **`setQuestItemEvent`** (`0x10211890`): "%d" of its first argument (1), the slot, the type's icon (`0x10210B60`: the bag item's icon rank `0x10125D40`, but for `0x1FB` `0x48` with a count and `0x49` without), and the count only for the counted types `0x1C3`, `0x1C4`, `0x1C7`, `0x1C8`, `0x200`, `0x208` and `0x218` (the Prepper pad's `0x208` its level less one from 2, at most 4), else "". Sent by the entry's add (`0x102109A0`) and the save's (`0x10211230`), a count taken (`0x10210A60`), and a removal (`0x10210F00`: the entry's new count, or each entry moved up, the pad's with 1, then the list's last slot emptied as below).
- **An emptied slot**: `setQuestItemEvent("0", slot, the empty icon 1 (0x10125D40(−1)), "")`: the readiness's emptying (`0x102110E0(1)`) sends the 19, the save's restore (`0x102110E0(0)`) those that held an item.
- **`displayQuestItemInfoEvent`** (every update while shown): "1", the selected slot's icon, and its title and description, the type's first `m_OasisItemInfos` entry (the inventory application's `0x101F6FC0`) in its object's text file 1; without one "1", "0", "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION<br>PLACEHOLDER TEXT".

## 3. The screen [V]

The constructor (`0x102105A0`) makes the 19 slots {index, a touch zone none, `dps_quest_slot_<n>` on player 2}; the readiness (`0x10210C10`) sends `initQuestItemEvent`, empties and restores the entries, lays the lost mission items' bags, clears `+0x17C`, applies the backpack's slots and makes the slots' elements; the reset (`0x102122A0`) forgets the zones.

**On** (`0x10211520`): the base's, the selection 0; turned on, the DRC manager's elements shown, the 18 first slots read and shown, and the 15 quest items' each given a touch zone, its element's rectangle around its place (its size halved off, on 1280 × 720). **Off**: the slots' zones and `+0x1A0` freed.

**The update** (`0x10211C50`): the key guide (the base's); ready once the readiness says so; while on or asked for by the carousel, the repeat clock blended toward 50 at three times the frame's time, the grid at the carousel's slide; without a press (or while asked for), the menus' stick past 0.8 with the clock past 20 moves the selection: right (x > 0.7) unless at the row's end, left (x < −0.7) unless at its start, up (y > 0.7) from the second row, down (y < −0.7) to the third, the clock 0 and the application's notice 8; with a press, a quest item's slot holding an item selects it, and a press on `+0x1A0` frees it. Then the selected slot's type kept (`+0x18C`), the 15 slots' frames (2 the selected, 1 the others) and updates, and the information.

## 4. Mirrored [V, 2026-10-16]

`Rabbids/UserInterface/GamePad/app_quest_items_screen.cpp` (the events, on, the update), the events of `app_quest_items.cpp`; the inventory application's `m_OasisItemInfos` ranks (`AppInventory::oasisRanks`).

## 5. Checks

`quest_items_screen` (`tools/check_quest_items.py`): the pad, the bag and a mission item given in the Safe House's room; the readiness's line and 19 emptied slots, the pad's (icon 80, its level) and the mission item's (slot 15) entries, the backpack's 14 slots; the screen: slot 0 with the pad's information, D to an empty slot (PLACEHOLDER), A back, S down to slot 5.
