#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Weapons/WeaponUpgrades.h"

// AppInventoryKeys: the backpack screen's keys (rabbids::AppInventory, the DRC manager's application 12), run by
// screenKeys() (0x101FA990) each update with a controller: the selection moved by the stick, the quick slots' keys
// and their blink, R's drop (drop()), E's use (use() in AppInventoryItems.cpp) or the put-in of a chest (chestPut()),
// T's side switch while looting, the loot list's selection and take (lootKeys()), and the selected item's
// information sent to the GamePad's screen (itemInfoSend(): the weapons' statistics formatted into their
// description). The game's own quick-slot keys use their slots too.
// Was: app_inventory_keys.cpp.
// Specified in docs/gameplay/inventory.md 9.4 (the keys) and docs/gameplay/loot.md 4 (the loot's side).

namespace Rabbids {

// rabbids::AppInventory's keys (0x101FA990): the screen's selection, quick slots, drop, use and
// item information while on, and the game's quick-slot keys (docs/gameplay/inventory.md 9.4). The
// controller's tests inline in the DLL (the pad's slot +4, the game flow's sequence check
// 0x10288D60, the set's mask, the group being the set, the binding's held vt+0x1C and changed
// vt+0x20) are the player manager's (menuPressed, held, changed, menuStick); [I] the pad's slot and
// the sequence check pass, as for the other keys. On PC the keys' and the pad's bindings of
// 0x115..0x118 answer false at vt+0x8 / vt+0x10 (0x100051A0, 0x1006DA10), so each quick slot key's
// first test never passes and its second (held and changed) is the one that runs. While looting
// (+0x9C4) the loot side takes from the container and T switches the sides (docs/gameplay/loot.md 4).
namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

// The item types this file tests, spelled as AppInventory.cpp and AppInventoryItems.cpp spell them
// (docs/gameplay/inventory.md 2.1, 2.2). A weapon's type is 0..0x55, 0x12E and 0x12F (0x100E0630).
constexpr i32 kItemHandgun = 1;                // the Browning
constexpr i32 kItemBaseballBat = 6;            // the cricket bat
constexpr i32 kItemAboveBaseballBat = 7;       // the types below it that may not be dropped: the bat and the pistol
constexpr i32 kItemWeaponEnd = 0x56;           // one past the last weapon type (0x55)
constexpr i32 kItemWeaponNoPrefab = 0x12E;     // a weapon type without a prefab (302)
constexpr i32 kItemMineTrap = 0x12F;           // a weapon type, a throwable (303)
constexpr i32 kItemTorchOff = 0x1F6;           // 502: the torch off, its count the battery
constexpr i32 kItemLetterOfDee = 0x218;        // 536: a letter of Dee
constexpr i32 kItemMapPieceFirst = 0x259;      // the map pieces are 0x259..0x266
constexpr i32 kItemMapPieceLast = 0x266;
constexpr i32 kItemMedicineFirst = 0xC9;       // 0x101F8960: the medicines, 0xC9..0xD0
constexpr i32 kItemMedicineLast = 0xD0;
constexpr i32 kItemMedicineProbaFirst = 0xD3;  // and 0xD3..0xD5
constexpr i32 kItemMedicineProbaLast = 0xD5;

// The menus' action ids of the controller (menuPressed, group 1 from 0x100): R, E, T and the four quick slots' keys
// (1..4, 0x115..0x118); the game's own quick-slot actions (11..14: 1..4 in set 0) and what the stick moves the
// selection by
constexpr u32 kMenuActionDrop = 0x101;  // R
constexpr u32 kMenuActionUse = 0x103;   // E
constexpr u32 kMenuActionSide = 0x106;  // T: the side's switch
constexpr u32 kMenuActionQuickSlotFirst = 0x115;
constexpr u32 kGameActionQuickSlotFirst = 11;

// The selection by the stick: it counts past kStickLength, a column move past kStickAxis on x or y, the timer (toward
// kSelectTimerTarget, kSelectTimerRate a second) past kSelectTimerMove before the next move
constexpr f32 kStickLength = 0.8f;
constexpr f32 kStickAxis = 0.7f;
constexpr f32 kSelectTimerTarget = 50.0f;
constexpr f32 kSelectTimerRate = 3.0f;
constexpr f32 kSelectTimerMove = 20.0f;

// The entries: the four quick slots, the loot's 32 entries, the columns shown at once (the last column is six past the
// first: 7 columns of two entries) and the slots from which the scroll bar works (past 14 slots, 15 loot entries)
constexpr i32 kHotkeyCount = 4;
constexpr i32 kLootEntryCount = 32;
constexpr i32 kColumnsSpan = 6;
constexpr f64 kColumnsSpanReal = 6.0;
constexpr i32 kSlotsWithoutScroll = 14;
constexpr i32 kLootEntriesWithScroll = 15;

// The scroll bar's frame from the ratio (1..100) and the entries' offset: the drag size times 0.92 per column over the
// 684 wide stage
constexpr f64 kScrollFrameSpan = 99.0;
constexpr f64 kScrollOffsetFactor = 0.92;
constexpr f64 kScrollStage = 684.0;

// The notices the application plays (0x101CF150: the sound item)
constexpr i32 kNoticeDropped = 2;      // an item thrown at the feet
constexpr i32 kNoticeSideSwitched = 3;  // the loot's side switched
constexpr i32 kNoticeRefused = 6;      // the take, the drop or the put-in was refused
constexpr i32 kNoticeTaken = 0x2A;     // taken out of the container
constexpr i32 kNoticePutIn = 0x2B;     // put into the container

// The loot container's type of a chest (m_lootType, 0x101F89A0)
constexpr i32 kLootTypeChest = 6;

// displayItemInfoEvent's two last numbers (0x101F5F60): [I] what the movie does with them isn't traced; the pairs
// are the DLL's, one for an item without statistics, one for a weapon's
constexpr i32 kInfoItemParamA = 0xB;
constexpr i32 kInfoItemParamB = 0x21;
constexpr i32 kInfoWeaponParamA = 4;
constexpr i32 kInfoWeaponParamB = 0x4D;

// A weapon's statistics each kept to 7 characters (wcsncpy_s(buffer, 8, text, 7)), the formatted description to 0xFF
constexpr size_t kStatisticCharacters = 7;
constexpr size_t kDescriptionCharacters = 0xFF;

// The UTF-8 continuation bytes' mask and tag
constexpr i32 kUtf8ContinuationMask = 0xC0;
constexpr i32 kUtf8ContinuationTag = 0x80;

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());

    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

// 0x100E0630
bool isWeapon(i32 type) {
    return (0 <= type && type < kItemWeaponEnd) || type == kItemWeaponNoPrefab || type == kItemMineTrap;
}

// 0x101F8960: the medicines (0xC9..0xD0, 0xD3..0xD5)
bool medicine(i32 type) {
    return (kItemMedicineFirst <= type && type <= kItemMedicineLast) ||
           (kItemMedicineProbaFirst <= type && type <= kItemMedicineProbaLast);
}

// The controller's vt+0xA8 (0x10005740): the quick slot's blink, 0.35 s ([0x10319684])
constexpr f32 kBlink = 0.35f;

// The first `n` characters of a UTF-8 text (wcsncpy_s(buffer, 8, text, 7): a statistic's text kept to
// 7 characters)
std::string firstCharacters(const std::string& text, size_t n) {
    size_t at = 0;
    for (size_t count = 0; at < text.size() && count < n; count++) {
        at++;
        while (at < text.size() && (u8(text[at]) & kUtf8ContinuationMask) == kUtf8ContinuationTag) at++;
    }

    return text.substr(0, at);
}

// The weapon's description formatted with its statistics' texts (0x102FDC20: _snwprintf_s into 0x100
// characters, 0xFF at most): each string conversion (%s, %ls with its flags and width) takes the next
// text, %% a percent; the texts are the fire power's, the firing speed's, the precision's and the
// clip capacity's, in that order
std::string formatStatistics(const std::string& format, const std::array<std::string, 4>& texts) {
    std::string out;
    size_t next = 0;

    for (size_t i = 0; i < format.size(); i++) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }

        if (i + 1 < format.size() && format[i + 1] == '%') {
            out += '%';
            i++;
            continue;
        }

        size_t cursor = i + 1;
        bool left = false;
        while (cursor < format.size() && std::strchr("-+ #0", format[cursor])) left |= format[cursor++] == '-';

        size_t width = 0;
        while (cursor < format.size() && std::isdigit(u8(format[cursor])))
            width = width * 10 + size_t(format[cursor++] - '0');

        while (cursor < format.size() && std::strchr("lhL", format[cursor])) cursor++;

        const bool text =
            cursor < format.size() && (format[cursor] == 's' || format[cursor] == 'S') && next < texts.size();
        std::string arg = text ? texts[next++] : std::string();

        if (arg.size() < width)
            arg = left ? arg + std::string(width - arg.size(), ' ') : std::string(width - arg.size(), ' ') + arg;

        out += arg;
        i = cursor;
    }

    return firstCharacters(out, kDescriptionCharacters);
}

// The stick's length (the menus' stick, 0x110)
f32 stickLength(const Gear::Vec3& stick) {
    return std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z);
}

}  // namespace

void AppInventory::screenKeys() {
    // 0x101FA990
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* controller = controller_;
    Gear::Vec3 stick{};  // DAT_1039A3B0: (0, 0, 0)

    // (0x101F89A0: a loot container of type 6 (+0x9C8): the looting's)
    if (!inventory_ && player_ && player_->actor) inventory_ = player_->actor->inventory();  // +0x90C

    if (on_) {
        selectTimer_ = ai.MTH_FloatBlend(selectTimer_, kSelectTimerTarget, ai.TIME_GetDT() * kSelectTimerRate);
        lootSelectTimer_ = ai.MTH_FloatBlend(lootSelectTimer_, kSelectTimerTarget, ai.TIME_GetDT() * kSelectTimerRate);

        if (!looting_ || !lootRight_) {
            // The selection: the stick (0x110) past 0.8 long with the timer past 20: a column right
            // or left (x past ±0.7), else up to the top row from the bottom one (odd) or down
            // (even) (y past ±0.7); kept within the slots in use, the timer restarted
            if (controller && controller->menuStick(&stick) && kStickLength < stickLength(stick) &&
                kSelectTimerMove < selectTimer_) {
                i32 to = selection_;
                if (kStickAxis < stick.x) {
                    to = selection_ + 2;
                } else if (stick.x < -kStickAxis) {
                    to = selection_ - 2;
                } else if (kStickAxis < stick.y && selection_ % 2 == 1) {
                    to = selection_ - 1;
                } else if (stick.y < -kStickAxis && selection_ % 2 == 0) {
                    to = selection_ + 1;
                }

                if (m_NbSlot <= to) to -= 2;
                if (to < 0) to += 2;

                if (to != selection_) {
                    selectTimer_ = 0;
                    selection_ = to;
                }
            }

            // A quick slot's old icon cleared once its blink is over ("10")
            if (quickBlink_ != -1) {
                const f32 left = quickBlinkTimer_ - ai.TIME_GetDT();
                quickBlinkTimer_ = left;

                if (left < 0.0f) {
                    quickBlinkTimer_ = 0;
                    event("setQuickSlotEvent", {"bag_" + std::to_string(quickBlink_), "10"});
                    quickBlink_ = -1;
                }
            }

            // The quick slots' keys, for a weapon or a medicine: 1 and 2 (0x115, 0x116) make the
            // selection quick slot 1 / 2 (no other quick slot keeps it), the slot they held
            // blinking for 0.35 s; 3 and 4 (0x117, 0x118) make it quick slot 3 / 4 and give a
            // blinking slot back to quick slot 1 / 2 (the GamePad's double presses: the first
            // press is a single one)
            const i32 selectedType = slots_[size_t(selection_)].type;
            if (isWeapon(selectedType) || medicine(selectedType)) {
                auto unique = [&]() {
                    for (i32& hotkey : hotkeys_)
                        if (hotkey == selection_) hotkey = -1;
                };

                for (i32 k = 0; k < kHotkeyCount; k++) {
                    if (!controller || !controller->menuPressed(kMenuActionQuickSlotFirst + u32(k))) continue;

                    unique();

                    if (k < 2) {
                        if (hotkeys_[k] != -1) {
                            quickBlink_ = hotkeys_[k];
                            quickBlinkTimer_ = kBlink;
                        }
                    } else if (quickBlink_ != -1) {
                        hotkeys_[k - 2] = quickBlink_;
                        quickBlink_ = -1;
                    }

                    hotkeys_[k] = selection_;
                }
            }

            // R: the selected item dropped
            if (slots_[size_t(selection_)].type != -1 && controller && controller->menuPressed(kMenuActionDrop)) drop();

            // E (0x103), not looting: a weapon taken out (forced), a medicine taken below full
            // health; the drag ended for anything else
            if (!looting_ && controller && controller->menuPressed(kMenuActionUse)) {
                const i32 itemType = slots_[size_t(selection_)].type;

                if (!isWeapon(itemType)) {
                    dragCancel();

                    PlayableActor* actor = player_ ? player_->actor : nullptr;
                    if (actor && actor->healthOf(false) < actor->maxHealth() && medicine(itemType))
                        use(selection_, false);
                } else {
                    use(selection_, true);
                }
            } else if (looting_) {
                chestPut();  // E into a chest (type 6)
            }
        } else {
            lootKeys(stick);  // the loot list's side
        }

        itemInfoSend();

        // Looting: T (0x106) switches the side (+0x9C5), the drag ended (0x101F9400), the notice 3
        if (looting_ && controller && controller->menuPressed(kMenuActionSide)) {
            dragCancel();
            lootRight_ = !lootRight_;
            notice(kNoticeSideSwitched);  // 0x101CF150
        }

        // The scrolling, with the stick past 0.8: the columns shown follow the selection's (7 of
        // them), the scroll bar's ratio past 14 slots (its frame 1..100), the slots' offset
        if (kStickLength < stickLength(stick)) {
            i32 first = 0;

            if (!looting_ || !lootRight_) {
                const i32 column = selection_ / 2;

                if (columnLast_ < column) {
                    columnLast_ = column;
                    columnFirst_ = column - kColumnsSpan;
                }

                if (column < columnFirst_) {
                    columnLast_ = column + kColumnsSpan;
                    columnFirst_ = column;
                }

                first = columnFirst_;
            } else {
                const i32 column = lootSelection_ / 2;

                if (lootColumnLast_ < column) {
                    lootColumnLast_ = column;
                    lootColumnFirst_ = column - kColumnsSpan;
                }

                if (column < lootColumnFirst_) {
                    lootColumnLast_ = column + kColumnsSpan;
                    lootColumnFirst_ = column;
                }

                first = lootColumnFirst_;
            }

            const f32 size = dragSize_;  // +0x9E4
            f32* ratio = nullptr;
            const bool lootBar = looting_ && lootRight_ && kLootEntriesWithScroll <= lootCount_;

            if (lootBar) {
                ratio = &lootScrollRatio_;
                *ratio = f32((f64(lootColumnLast_) - kColumnsSpanReal) /
                             (f64(lootCount_ / 2 - 1 + lootCount_ % 2) - kColumnsSpanReal));
            }

            if ((!looting_ || !lootRight_) && kSlotsWithoutScroll < m_NbSlot) {
                ratio = &scrollRatio_;
                *ratio = f32((f64(columnLast_) - kColumnsSpanReal) /
                             (f64(m_NbSlot / 2 - 1 + m_NbSlot % 2) - kColumnsSpanReal));
            } else if (!lootBar) {
                ratio = nullptr;
            }

            if (!ratio) {
                scrolling_ = false;
            } else {
                if (scrollbar_) {
                    const i32 frame = i32(f64(*ratio) * kScrollFrameSpan + 1.0);

                    if (scrollbar_->frame() != frame || (scrollbar_->flags() & HudElement::kFlagFramePlays)) {
                        scrollbar_->frameSet(frame);
                        scrollbar_->flagsSet((scrollbar_->flags() & ~HudElement::kFlagFramePlays) |
                                             HudElement::kFlagFrameToSend);
                    }
                }

                scrolling_ = true;
                xOffset_ = f32((f64(size) * kScrollOffsetFactor * f64(first)) / kScrollStage);
            }
        }
    }

    // The game's quick-slot keys (11..14: 1..4 in set 0, the first pressed): its slot used, forced
    if (!controller) return;

    for (i32 k = 0; k < kHotkeyCount; k++) {
        const u32 action = kGameActionQuickSlotFirst + u32(k);
        if (!(controller->held(action) && controller->changed(action))) continue;

        if (hotkeys_[k] != -1) use(hotkeys_[k], true);

        return;
    }
}

void AppInventory::drop() {
    // 0x101FA990's R (0x101F9400 inline first)
    dragCancel();

    Slot& selected = slots_[size_t(selection_)];
    const i32 type = selected.type;
    bool droppable = false;

    if (!questItem(type)) {
        if (type < kItemAboveBaseballBat)
            droppable = type != kItemBaseballBat && type != kItemHandgun;  // not the bat or the pistol
        else
            droppable = u32(type - kItemTorchOff) > 1;  // not a torch

        // (the versus modes' bit 6 aside: not a letter of Dee, 0x218, nor a map piece 0x259..0x266)
        droppable = droppable && type != kItemLetterOfDee && (type < kItemMapPieceFirst || kItemMapPieceLast < type) &&
                    equipped_ != selection_;
    }

    if (!droppable) {
        notice(kNoticeRefused);  // 0x101CF150
        return;
    }

    // The playable actor's 0x100DEA90(type, the slot's count, −1): its pickup put on the ground
    // (docs/gameplay/inventory.md 7.3)
    if (PlayableActor* actor = player_ ? player_->actor : nullptr) actor->itemDrop(type, selected.count, -1);

    // None left (0x101F6E30): its instance forgotten (the instances' entry of 0x1024A360's index:
    // [I] without one the DLL writes -1 before the array, not reproduced)
    if (countOf(type) < 1 && inventory_) inventory_->forget(type);

    selected = Slot{};
    notice(kNoticeDropped);

    for (i32 i = 0; i < kHotkeyCount; i++) {
        if (hotkeys_[i] != selection_) continue;

        hotkeys_[i] = -1;
        hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;

        break;
    }
}

void AppInventory::lootKeys(Gear::Vec3& stick) {
    // 0x101FA990's loot side (looting, +0x9C5): with entries (+0x130), the stick (0x110) moves the
    // selection (+0x868) as the slots' does with the loot's timer (+0x86C), within the entries, onto
    // a held entry (any in a chest, 0x101F89A0); E (0x103) takes the selected entry: refused (the
    // notice 6) unless it fits (0x101F8620), else added (0x101F3720: 0x101F31E0 at the identity),
    // its instance made (0x10249EC0(type, 1)), the drag ended, the container's entry taken out
    // (0x10178060) with what didn't fit put back (vt+0x54), the notice 0x2A; the loot entry cleared
    // (0x101F6450), the last column back by one when the entries are odd and it was the last, the
    // selection back by one
    PlayerManager* controller = controller_;
    if (lootCount_ <= 0) return;

    AI_InteractiveObjectCallback* container = lootContainer();  // 0x101F6CA0
    const bool chest = container && container->lootType() == kLootTypeChest;  // 0x101F89A0

    if (controller && controller->menuStick(&stick) && kStickLength < stickLength(stick) &&
        kSelectTimerMove < lootSelectTimer_) {
        i32 to = lootSelection_;
        if (kStickAxis < stick.x) {
            to = lootSelection_ + 2;
        } else if (stick.x < -kStickAxis) {
            to = lootSelection_ - 2;
        } else if (kStickAxis < stick.y && lootSelection_ % 2 == 1) {
            to = lootSelection_ - 1;
        } else if (stick.y < -kStickAxis && lootSelection_ % 2 == 0) {
            to = lootSelection_ + 1;
        }

        if (lootCount_ <= to) to -= 2;
        if (to < 0) to += 2;

        if (0 <= to && to < kLootEntryCount && (chest || loot_[size_t(to)].type != -1) && to != lootSelection_) {
            lootSelectTimer_ = 0;
            lootSelection_ = to;
        }
    }

    if (lootSelection_ < 0 || kLootEntryCount <= lootSelection_) return;

    const Slot entryTaken = loot_[size_t(lootSelection_)];
    if (entryTaken.type == -1 || !controller || !controller->menuPressed(kMenuActionUse)) return;

    if (!fits(entryTaken.type, entryTaken.count)) {
        notice(kNoticeRefused);
        return;
    }

    // 0x101F3720
    const i32 placed = add(entryTaken.type, Gear::Mat4::identity(), entryTaken.count, entryTaken.countMax);
    if (inventory_) inventory_->itemInstance(entryTaken.type, true);  // 0x10249EC0(type, 1)

    dragCancel();

    if (container) {
        container->remove(lootSelection_);  // 0x10178060
        if (placed < entryTaken.count) container->add(entryTaken.type, entryTaken.count - placed);  // vt+0x54
        CoopLink::containerItemTaken(*container, entryTaken.type, placed);  // ours (co-op, coop.md 12.53)
        notice(kNoticeTaken);
    }

    loot_[size_t(lootSelection_)] = Slot{-1, 0, 0};  // 0x101F6450

    if (lootCount_ / 2 == lootColumnLast_ && lootCount_ % 2 == 1) {
        lootColumnLast_--;
        if (0 < lootColumnFirst_) lootColumnFirst_--;
    }

    if (--lootSelection_ < 0) lootSelection_ = 0;
}

void AppInventory::chestPut() {
    // 0x101FA990's E while looting from the slots' side: into a chest (type 6, 0x101F6CA0) the
    // selected slot's item (not the bat, the pistol or a torch): the drag ended, the chest's put-in
    // (0x10177100); all placed: the slot cleared (0x101F6450), the notice 0x2B; else the slot's count
    // what's left and the notice 6 (nothing placed) or 0x2B; its hotkey cleared (0x101F9470)
    PlayerManager* controller = controller_;
    AI_InteractiveObjectCallback* container = lootContainer();
    if (!container || container->lootType() != kLootTypeChest) return;

    Slot& selected = slots_[size_t(selection_)];
    const i32 type = selected.type;
    if (type == -1) return;

    if (type < kItemAboveBaseballBat ? (type == kItemBaseballBat || type == kItemHandgun)
                                     : u32(type - kItemTorchOff) <= 1)
        return;

    if (!controller || !controller->menuPressed(kMenuActionUse)) return;

    dragCancel();

    bool placed = false;
    const i32 rest = container->putIn(type, selected.count, selected.countMax, &placed);

    if (!placed) {
        notice(selected.count == rest ? kNoticeRefused : kNoticePutIn);
        selected.count = rest;
    } else {
        selected = Slot{};
        notice(kNoticePutIn);
    }

    hotkeyClear(selection_);
}

void AppInventory::itemInfoSend() {
    // 0x101FA990's end: the selected entry's (the loot's while looting on its side) title and
    // description (0x101F6FC0: the first m_OasisItemInfos of its type, -1 / -1 without), its icon
    // (0x10125D40), the texts of the application's own object (0x10010D10 with file 1, sub-entry 0)
    const bool loot = looting_ && lootRight_ && 0 <= lootSelection_ && lootSelection_ < kLootEntryCount;
    const i32 type = loot ? loot_[size_t(lootSelection_)].type : slots_[size_t(selection_)].type;
    i32 title = -1;
    i32 description = -1;

    for (const Oasis& oasisEntry : oasis_) {
        if (oasisEntry.item != type) continue;

        title = oasisEntry.title;
        description = oasisEntry.description;
        break;
    }

    const i32 icon = HudBagItem::iconRank(type);
    const std::string titleText = StringStruct::textOf(object, 1, title, 0);
    const std::string descriptionText = StringStruct::textOf(object, 1, description, 0);

    // 0x101F5F60: displayItemInfoEvent("1", icon, title, description, a, b, "PLACEHOLDER EXTRA")
    auto send = [](i32 iconRank, const std::string& titleToSend, const std::string& descriptionToSend, i32 paramA,
                   i32 paramB) {
        event("displayItemInfoEvent", {"1", std::to_string(iconRank), titleToSend, descriptionToSend,
                                       std::to_string(paramA), std::to_string(paramB), "PLACEHOLDER EXTRA"});
    };

    if (title == -1) {
        send(0, "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION", 0, 0);
        return;
    }

    // A weapon's (its template's pickup's item instance has a weapon, 0x1024A530 → 0x100D9000 →
    // 0x10169600 → 0x100D9140): its description formatted with its statistics' texts (0x10054750,
    // 0x10054950, 0x10054E40, 0x10054630, each kept to 7 characters), 4 and 0x4D; another item's
    // 0xB and 0x21
    WeaponStats stats;
    if (!inventory_ || !inventory_->templateWeaponStats(type, &stats)) {
        send(icon, titleText, descriptionText, kInfoItemParamA, kInfoItemParamB);
        return;
    }

    const std::array<std::string, 4> texts = {firstCharacters(stats.firePowerText(), kStatisticCharacters),
                                              firstCharacters(stats.firingSpeedText(), kStatisticCharacters),
                                              firstCharacters(stats.precisionText(), kStatisticCharacters),
                                              firstCharacters(stats.capacityText(), kStatisticCharacters)};
    send(icon, titleText, formatStatistics(descriptionText, texts), kInfoWeaponParamA, kInfoWeaponParamB);
}

}  // namespace Rabbids
