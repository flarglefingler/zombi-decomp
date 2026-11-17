// The backpack screen of rabbids::AppInventory (the GamePad's inventory application, the DRC manager's
// application 12): its elements on FIRe's player 2 (HUD_COMMANDER) and what they show. Four methods:
//   screenElementsMake    makes the slots' bag items, the loot entries', the dragged item's and the movie's elements,
//   screenLayout          (0x101FCC40) places the slots and the loot entries and blends the alpha and the drag scale,
//   screenUpdate          (0x101F4790) sends every element's state each update (the biggest function of the file),
//   screenBackpackUpdate  (0x10200800) the backpack's frame and type, the loot type, the two tabs and the sides' zones;
// with torchCounts (0x101FCFD0, a torch slot's battery as its count) and slotFrameSet (0x101FA190).
// The drag and drop itself is AppInventoryDrag.cpp's. docs/gameplay/inventory.md 9.4.
// Was: app_inventory_screen.cpp.
#include <cstdio>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

namespace Rabbids {

// rabbids::AppInventory's screen: HUD_COMMANDER (FIRe's player 2), its elements, their places and
// what they show, the dragged item and the trash among them. docs/gameplay/inventory.md 9.4. The
// drag and drop itself is AppInventoryDrag.cpp's.
namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

// The loot entries' bag items (the DLL's +0x490 list, 32) and the room of the names' buffer
constexpr i32 kLootEntries = 32;
constexpr size_t kNameSize = 16;

// The elements are made once, then the screen waits this many calls before it asks the movie for its own (+0x8E4)
constexpr i32 kElementsWait = 10;

// The slot's and the loot entry's frame (0x101FA190: 1 the equipped slot, 2 another, 3 the dragged item's own slot
// or, while dragging, a loot entry; [I] 3 is named by its use), and the scroll bar's frame
constexpr i32 kSlotFrameEquipped = 1;
constexpr i32 kSlotFrameNormal = 2;
constexpr i32 kSlotFrameDragged = 3;
constexpr i32 kScrollbarFrame = 1;

// The loot columns shown by default (the last of them; the first is 0; two entries a column: +0x860..+0x874)
constexpr i32 kColumnLastDefault = 6;

// The slots' and the loot entries' places (0x101FCC40): the rows' spacing (0.825 slot sizes, twice) and the
// columns' (0.92), the little shift of a short list (fewer than 0xF entries)
constexpr f32 kRowSpacing = 0.825f;
constexpr f32 kColumnSpacing = 0.92f;
constexpr f32 kShortListShift = 0.065f;
constexpr i32 kShortListEntries = 0xF;

// The dragged item (0x101FCC40): its scale blends toward 1.2 at 8 a second, its place stays within the part of
// the GamePad's 854 x 480 screen from (126, 227) to (731, 332)
constexpr f32 kGamePadWidth = 854.0f;
constexpr f32 kGamePadHeight = 480.0f;
constexpr f32 kDragScaleTarget = 1.2f;
constexpr f32 kDragScaleRate = 8.0f;
constexpr f32 kDragLeft = 126.0f;
constexpr f32 kDragRight = 731.0f;
constexpr f32 kDragTop = 227.0f;
constexpr f32 kDragBottom = 332.0f;

// The screen's constants (0x101F4790 sets them each update; +0x904 is 0): the y offset of the slots, the dragged
// item's size, the loot entries' size and the slots' (0x3DCB9A33)
constexpr f32 kScreenYOffset = 0.4f;
constexpr f32 kScreenDragSize = 68.0f;
constexpr f32 kScreenLootSize = 0.1f;
constexpr f32 kScreenSlotSize = 0.0995f;

// A bag item's place and size on the movie's stage (684 x 384): the slot size times the width, and the place from
// the slot's x and y, the stage's offset and the small inset of the bag item's frame
constexpr f32 kStageWidth = 684.0f;
constexpr f32 kStageHeight = 384.0f;
constexpr f32 kSlotBaseX = 0.32894737f;
constexpr f32 kSlotInset = 0.00877193f;

// The dragged item's place (0x101F4790): less half its scaled size and the bag item's own pivot (6, 3.368421) scaled
constexpr f32 kDragPivotX = 6.0f;
constexpr f32 kDragPivotY = 3.368421f;

// The notices the screen plays (DRCApplication::notice, 0x101CF150): a slot selected, a side's switch, the trash
// grown and a drop target entered
constexpr i32 kNoticeSlotSelected = 8;
constexpr i32 kNoticeSideSwitch = 3;
constexpr i32 kNoticeTrashGrown = 0xE;
constexpr i32 kNoticeDropTarget = 0xF;

// The room of the empty slots' text (+0x93C)
constexpr size_t kEmptySlotsTextSize = 0x80;

// The loot container's type that is a chest (0x101F89A0), and the previous survivor's (the loot text of picto 6)
constexpr i32 kLootTypeChest = 6;
constexpr i32 kLootTypePreviousSurvivor = 9;

// A touch zone not made yet (the reset's value, PlayerManager::kZones: 0x80 none)
constexpr u32 kZoneNone = 0x80;

// The count's modes of a bag item (HudBagItem::countsSet(count, max, countMode, maxMode)): 0 normal, 1 full, 2 the
// blink (a weapon with no round, a torch at its blink level), 3 hidden (the max's mode, and both for no count), 4 the
// torch's orange warning ([I] named by use; the actor's batteryMinToBlink and batteryMinToOrange)
constexpr i32 kCountModeNormal = 0;
constexpr i32 kCountModeFull = 1;
constexpr i32 kCountModeBlink = 2;
constexpr i32 kCountModeHidden = 3;
constexpr i32 kCountModeOrange = 4;

// The item types (docs/gameplay/inventory.md): the pistol, the shotgun and the crossbow (1, 2, 4), the bat (6), the
// weapons 0..0x55 (0x100E0630) and the two single ones 0x12E and 0x12F, the ammunition 100..110, the torches off and
// on, the backpacks (big 0x216, medium 0x215)
constexpr i32 kItemHandgun = 1;
constexpr i32 kItemShotgun = 2;
constexpr i32 kItemCrossbow = 4;
constexpr i32 kItemBat = 6;
constexpr i32 kItemWeaponLast = 0x55;
constexpr i32 kItemWeaponEnd = 0x56;
constexpr i32 kItemWeaponNoPrefab = 0x12E;
constexpr i32 kItemMineTrap = 0x12F;
constexpr i32 kAmmunitionFirst = 100;
constexpr u32 kAmmunitionOffsetLast = 10;
constexpr u32 kAmmunitionTypes = 0xB;
constexpr i32 kItemTorchOff = 0x1F6;
constexpr i32 kItemTorchOn = 0x1F7;
constexpr i32 kItemBigBackpack = 0x216;
constexpr i32 kItemMediumBackpack = 0x215;

// A count is shown for a type that is not always counted (countAlwaysShown) only from this maximum up (0x101F4790)
constexpr i32 kCountMaxShownFrom = 2;

// The torch's count at its fullest (0x101FCFD0: its countMax, and the maximum its bag item shows)
constexpr i32 kTorchCountMax = 99;

// The four hotkeys' icons on the movie (setQuickSlotEvent: 24, 25, 35, 36, [I] by their order)
constexpr i32 kHotkeys = 4;
constexpr i32 kQuickIconFirst = 24;
constexpr i32 kQuickIconSecond = 25;
constexpr i32 kQuickIconThird = 35;
constexpr i32 kQuickIconFourth = 36;

// The trash (0x101F4790): shown after a drag of this many seconds, and the held size's factor (DAT_1035A028)
constexpr f32 kTrashDelay = 0.2f;
constexpr f32 kTrashHeldScale = 1.18f;

// The menu bank's files the screen reads (the players list's menu bank): the loot texts (file 0) and the
// titles' (file 5: the backpack's title entry 0xE6, the quest items' 0x10C)
constexpr i32 kMenuFileLootTexts = 0;
constexpr i32 kMenuFileTitles = 5;
constexpr i32 kTitleBackpack = 0xE6;
constexpr i32 kTitleQuestItems = 0x10C;

// The loot type's picto of no container (2) and the text entry then (0x31); the previous survivor's entry (0x33)
constexpr i32 kLootPictoNone = 2;
constexpr i32 kLootEntryNone = 0x31;
constexpr i32 kLootEntryPreviousSurvivor = 0x33;

// The backpack type's frames (0x10200800): a dragged quest item's 7, a letter or map piece's 0x10, the backpack's
// size (0xB big, 10 medium, 1 small)
constexpr i32 kBackpackFrameQuestItem = 7;
constexpr i32 kBackpackFrameLetterOrMap = 0x10;
constexpr i32 kBackpackFrameBig = 0xB;
constexpr i32 kBackpackFrameMedium = 10;
constexpr i32 kBackpackFrameSmall = 1;

// The backpack element's frames (0x10200800): 1 on the loot side, 2 on the slots' side, 3 not looting
constexpr i32 kBackpackElementLootSide = 1;
constexpr i32 kBackpackElementSlotsSide = 2;
constexpr i32 kBackpackElementNotLooting = 3;

// The chest holds 30 entries at most (full at 30 typed); the full side's dimmed alpha (0x10200800)
constexpr i32 kChestEntries = 0x1E;
constexpr f32 kFullAlpha = 0.8f;

// The drop targets' pulses (0x10200800): toward their target at 10 a second, back to 1 at 20 a second
constexpr f32 kPulseRate = 10.0f;
constexpr f32 kPulseBackRate = 20.0f;

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());

    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

// The element's frame without playing (0x10096440(frame, 0), the DLL's inline form)
void frameSet(HudElement& element, i32 frame) {
    if (element.frame() != frame || (element.flags() & HudElement::kFlagFramePlays)) {
        element.frameSet(frame);
        element.flagsSet((element.flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
    }
}

// 0x10098A80(0) / (1), the DLL's inline forms: hidden, shown
void hide(HudElement& element) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool visible = fire && fire->isMovieElementVisible(element.player(), element.element());
    if (visible || (element.flags() & (HudElement::kFlagVisible | HudElement::kFlagVisibilityToSend)))
        element.flagsSet((element.flags() & ~HudElement::kFlagVisible) | HudElement::kFlagVisibilityToSend);
}

// 0x101F46D0: the types whose count is shown whatever their maximum: the ammunition (100..110),
// the guns (1..4, 0xB..0x14, 0x54) and the torches (0x1F6, 0x1F7)
bool countAlwaysShown(i32 type) {
    if (u32(type - kAmmunitionFirst) <= kAmmunitionOffsetLast) return true;

    if ((0 <= type && type <= kItemWeaponLast) || type == kItemWeaponNoPrefab || type == kItemMineTrap) {
        // The guns' types, a table of the DLL's (each case is the type itself)
        switch (type) {
            case 1:
            case 2:
            case 3:
            case 4:
            case 0xB:
            case 0xC:
            case 0xD:
            case 0xE:
            case 0xF:
            case 0x10:
            case 0x11:
            case 0x12:
            case 0x13:
            case 0x14:
            case 0x54:
                return true;
            default:
                return false;
        }
    }

    return type == kItemTorchOn || type == kItemTorchOff;
}

bool isWeapon(i32 type) {  // 0x100E0630
    return (0 <= type && type < kItemWeaponEnd) || type == kItemWeaponNoPrefab || type == kItemMineTrap;
}

// A dragged item's place clamped to the part of the screen it may reach (the high edge first, as the DLL does)
f32 dragPlace(f32 value, f32 low, f32 high) {
    if (high - value < 0.0f) return high;

    return 0.0f <= value - low ? value : low;
}

}  // namespace

bool AppInventory::screenElementsMake() {
    // 0x101F7F80's part after its tests
    if (!elementsMade_) {
        char name[kNameSize];
        for (i32 i = 0; i < kSlots; i++) {
            std::snprintf(name, sizeof name, "%d", i);

            // 0x10129C90: AddBagItemEvent(bag_<n>, bagContent_<n>, bagCount_<n>, bagMax_<n>,
            // bagSelection_<n>, "0"), then the bag item
            const std::string suffix(name);
            event("AddBagItemEvent", {"bag_" + suffix, "bagContent_" + suffix, "bagCount_" + suffix, "bagMax_" + suffix,
                                      "bagSelection_" + suffix, "0"});
            slotScreen_[size_t(i)].element =
                std::make_unique<HudBagItem>("bag_" + suffix, "bagContent_" + suffix, "bagCount_" + suffix,
                                             "bagMax_" + suffix, "bagSelection_" + suffix, kPlayer);
            slotScreen_[size_t(i)].element->elementCreate();
            frameSet(*slotScreen_[size_t(i)].element, kSlotFrameNormal);
        }

        for (i32 i = 0; i < kLootEntries; i++) {
            std::snprintf(name, sizeof name, "Loot%d", i);

            const std::string suffix(name);
            event("AddBagItemEvent", {"bag_" + suffix, "bagContent_" + suffix, "bagCount_" + suffix, "bagMax_" + suffix,
                                      "bagSelection_" + suffix, "0"});
            SlotScreen& lootEntry = lootScreen_[size_t(i)];
            lootEntry.element =
                std::make_unique<HudBagItem>("bag_" + suffix, "bagContent_" + suffix, "bagCount_" + suffix,
                                             "bagMax_" + suffix, "bagSelection_" + suffix, kPlayer);
            lootEntry.element->elementCreate();
            frameSet(*lootEntry.element, kSlotFrameNormal);
            hide(*lootEntry.element);
        }

        dragged_ = -1;
        selection_ = 0;
        lootSelection_ = 0;
        lootColumnLast_ = columnLast_ = kColumnLastDefault;  // +0x864, +0x874
        lootColumnFirst_ = columnFirst_ = 0;  // +0x860, +0x870
        drag_ = std::make_unique<HudBagItem>("dps_dragNdrop", "dps_dragNdrop_Icon", "dps_dragNdrop_Count",
                                             "dps_dragNdrop_Max", "dps_dragNdrop_Selection", kPlayer);
        drag_->elementCreate();
        elementsMade_ = true;
        elementsWait_ = kElementsWait;

        return false;
    }

    if (0 < elementsWait_) {
        elementsWait_--;
        return false;
    }

    for (SlotScreen& slotPart : slotScreen_)
        if (slotPart.element) slotPart.element->partsVisibleSet(false);
    for (SlotScreen& lootPart : lootScreen_)
        if (lootPart.element) lootPart.element->visibleSet(false);

    dragged_ = -1;
    dragEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x9AC
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire) {
        background_ = fire->movieElementCreate(kPlayer, "dps_background_inventory");
        trash_ = fire->movieElementCreate(kPlayer, "dps_trash");
        emptySlotsText_ = fire->movieElementCreate(kPlayer, "dps_inventory_empty_slots_number");
        lootableText_ = fire->movieElementCreate(kPlayer, "dps_inventory_lootable_obj_txt");
        lootableTitle_ = fire->movieElementCreate(kPlayer, "dps_lootable_backpack_title");
    }

    auto makeElement = [](std::unique_ptr<HudElement>& element, const char* elementId) {
        if (!element) element = std::make_unique<HudElement>(elementId, kPlayer);
        element->elementCreate();
    };

    makeElement(lootType_, "dps_inv_loot_type");
    makeElement(backpackType_, "dps_inventory_backpack_type");
    makeElement(scrollbar_, "dps_scrollbar");
    makeElement(bottomTab_, "dps_loot_bottom_tab");
    makeElement(topTab_, "dps_loot_top_tab");

    // The trash's place and size (FIRe vt+0x9C, vt+0x94: its _x, _y, _width, _height; +0x990..+0x99C)
    if (fire) {
        fire->movieElementPosGet(kPlayer, trash_, &trashX_, &trashY_);
        fire->movieElementSizeGet(kPlayer, trash_, &trashW_, &trashH_);
    }

    // (In the versus modes, 0x1010A540: [I] the campaign's)
    frameSet(*scrollbar_, kScrollbarFrame);

    // (0x10201320: true)
    letterTimer_ = 0;
    return true;
}

void AppInventory::screenLayout(f32 dt) {
    // 0x101FCC40
    auto place = [&](SlotScreen* entries, i32 count) {
        for (i32 i = 0; i < count; i++) {
            const i32 column = i % 2;
            f32 y = slotSize_ * kRowSpacing * 2.0f * f32(column);
            if (count < kShortListEntries) y += kShortListShift;

            entries[i].x = slotSize_ * kColumnSpacing * f32(i / 2);
            entries[i].y = y;
            alphaTarget_ = dragged_ == -1 ? 1.0f : 0.5f;
            if (g_AIFunctionTable->MTH_FloatNullEpsilon(alpha_ - alphaTarget_) == 0)
                alpha_ = g_AIFunctionTable->MTH_FloatBlend(alpha_, alphaTarget_, dt);
        }
    };

    place(slotScreen_.data(), m_NbSlot);
    place(lootScreen_.data(), lootCount_);

    // Dragging: the dragged item's scale toward 1.2 (blended by 8 dt) and its place (+0x81C,
    // +0x820), the last move's on the GamePad's 854 x 480 within (126, 227)..(731, 332)
    if (dragged_ != -1) {
        const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
        if (aiTable.MTH_FloatNullEpsilon(dragScale_ - kDragScaleTarget) == 0)
            dragScale_ = aiTable.MTH_FloatBlend(dragScale_, kDragScaleTarget, aiTable.TIME_GetDT() * kDragScaleRate);

        const f32 x = lastAt_.x * kGamePadWidth;
        dragX_ = dragPlace(x, kDragLeft, kDragRight);

        const f32 y = lastAt_.y * kGamePadHeight;
        dragY_ = dragPlace(y, kDragTop, kDragBottom);
    }
}

void AppInventory::torchCounts(Slot& slot, i32* countMode, i32* maxMode) const {
    // 0x101FCFD0
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor) return;

    f32 blinkLevel = actor->batteryMinToBlink();  // +0xA70
    blinkLevel = blinkLevel <= 0.0f ? blinkLevel - 0.5f : blinkLevel + 0.5f;

    f32 orangeLevel = actor->batteryMinToOrange();  // +0xA74
    orangeLevel = orangeLevel <= 0.0f ? orangeLevel - 0.5f : orangeLevel + 0.5f;

    slot.countMax = kTorchCountMax;
    const f32 battery = actor->flashLightBattery();  // +0xEC0
    f32 roundedUp = f32(i32(battery));
    if (roundedUp != battery && 0.0f <= battery) roundedUp += 1.0f;

    slot.count = i32(roundedUp);
    const bool lightOn = actor->flashLightOn();  // +0x950
    if (slot.type == kItemTorchOn && !lightOn)
        slot.type = kItemTorchOff;
    else if (slot.type == kItemTorchOff && lightOn)
        slot.type = kItemTorchOn;

    *maxMode = kCountModeHidden;
    if (slot.countMax != slot.count) {
        if (i32(blinkLevel) < slot.count)
            *countMode = slot.count <= i32(orangeLevel) ? kCountModeOrange : kCountModeNormal;
        else
            *countMode = kCountModeBlink;

        return;
    }

    *countMode = kCountModeFull;
}

void AppInventory::slotFrameSet(i32 slot) {
    // 0x101FA190 (nothing dragged: 1 the equipped slot, 2 another)
    HudBagItem* bagItem = slot < kSlots ? slotScreen_[size_t(slot)].element.get() : nullptr;
    if (!bagItem) return;

    frameSet(*bagItem, slot != equipped_ ? kSlotFrameNormal : kSlotFrameEquipped);
}

void AppInventory::screenUpdate(f32 dt) {
    // 0x101F4790
    yOffset_ = kScreenYOffset;  // (+0x904 0)
    dragSize_ = kScreenDragSize;
    lootSize_ = kScreenLootSize;
    slotSize_ = kScreenSlotSize;  // (0x3DCB9A33)
    if (!controller_) return;

    // The slots' position: "0", looting "1" on the loot side and "2" on the slots' side with a chest
    // (0x101F89A0); with them the empty slots' text (+0x93C): "%ls %i", the application's object's
    // file 0 entry m_OasisEmptySlot (+0x128) and on the loot side the bag's empty slots (counted
    // again, 0x101F91E0; +0x138), on the slots' side the chest's free entries (+0x130 − +0x134);
    // none for −1
    const char* position = "0";
    if (looting_) {
        const AI_InteractiveObjectCallback* container = lootContainer();
        i32 freeSlots = -1;
        bool countShown = true;

        if (lootRight_) {
            position = "1";
            emptyCount();  // 0x101F91E0
            freeSlots = emptySlots_;
        } else if (container && container->lootType() == kLootTypeChest) {
            position = "2";
            freeSlots = lootCount_ - lootEntries_;
        } else {
            countShown = false;
        }

        if (countShown && freeSlots != -1) {
            char text[kEmptySlotsTextSize];
            std::snprintf(text, sizeof text, "%s %i", StringStruct::textOf(object, 0, m_OasisEmptySlot, 0).c_str(),
                          freeSlots);
            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                fire->movieElementSetText(kPlayer, emptySlotsText_, text);  // vt+0x80
        }
    }

    event("setSlotPositionEvent", {position});

    // The drop notices' latches cleared once their zones aren't held (the second tests the bag's
    // zone's 0x80 with the chest's held, as the DLL does)
    // +0xA00
    if (bagZoneTop_ == kZoneNone || !(controller_ && controller_->zoneHeld(bagZoneTop_))) bagDropNoticed_ = false;

    // +0xA04
    if (bagZoneTop_ == kZoneNone || !(controller_ && controller_->zoneHeld(bagZoneBottom_))) chestDropNoticed_ = false;

    // The holsters' (m_NbHolster: 0 in the data, so none)
    DRCManager* drcManager = manager_;
    const bool asked = drcManager && drcManager->askedIs(type_);  // 0x102ABF60(+0xC8)
    const bool showSlots = (on_ || asked) && !(looting_ && lootRight_);
    const f32 size = slotSize_ * kStageWidth;

    // The slots' bag items
    for (i32 i = 0; i < m_NbSlot; i++) {
        Slot& item = slots_[size_t(i)];
        SlotScreen& screen = slotScreen_[size_t(i)];
        HudBagItem* bagItem = screen.element.get();

        if (!bagItem) continue;
        if (!showSlots) {
            hide(*bagItem);
            bagItem->contentFrameSet(-1);
            frameSet(*bagItem, kSlotFrameNormal);
            bagItem->update(dt);

            continue;
        }

        bagItem->visibleSet(true);
        bagItem->typeSet(item.type);

        // (An unknown icon, 2: the debug text "/S0.7/UNKNOWN" at its place, STR_DisplayViewport_W: [I]
        // not drawn)
        bagItem->partsVisibleSet(item.type != -1);
        frameSet(*bagItem, dragged_ == equipped_ && equipped_ != -1 ? kSlotFrameDragged : kSlotFrameNormal);

        // Selected: the selection's slot, or while dragging the slot the touch is held in (0x10196F30;
        // 0x101254E0's size read, the size set already) (the notice 8 once)
        const bool held = dragged_ != -1 && controller_->zoneHeld(bagItem->zone());
        bool selected = false;
        if (held || i == selection_) {
            if (!screen.sounded) {
                notice(kNoticeSlotSelected);  // 0x101CF150
                screen.sounded = true;
            }

            selected = true;
        } else {
            screen.sounded = false;
        }

        bagItem->positionSet((((screen.x + kSlotBaseX) - xOffset_) - kSlotInset) * kStageWidth,
                             ((yOffset_ + screen.y) - kSlotInset) * kStageHeight);
        bagItem->sizeSet(size, size);
        bagItem->selectionSet(selected);

        const i32 countMax = item.countMax;
        if (!countAlwaysShown(item.type) && countMax < kCountMaxShownFrom) {
            bagItem->countShownSet(false);
            bagItem->countsSet(0, 0, kCountModeHidden, kCountModeHidden);
        } else {
            bagItem->countShownSet(true);
            i32 shownCount = item.count;
            i32 shownMax = countMax;
            i32 countMode = kCountModeNormal;
            i32 maxMode = kCountModeNormal;

            if (isWeapon(item.type)) {
                shownMax = ammunition(Inventory::ammunitionTypeOf(item.type));  // 0x10053670, 0x101F6CD0

                // (A weapon's count mode: the blink with no round, full at its maximum, else normal; nested
                // ternaries kept, a helper or an if chain compiles to other instructions here)
                countMode = item.count < 1 ? kCountModeBlink
                                           : (item.count == item.countMax ? kCountModeFull : kCountModeNormal);
            } else if (u32(item.type - kAmmunitionFirst) < kAmmunitionTypes) {
                shownMax = 0;
                maxMode = kCountModeHidden;
                countMode = item.countMax == item.count ? kCountModeFull : kCountModeNormal;
            } else if (item.type == kItemTorchOn || item.type == kItemTorchOff) {
                torchCounts(item, &countMode, &maxMode);
                shownCount = item.count;
                shownMax = kTorchCountMax;
            }

            bagItem->countsSet(shownCount, shownMax, countMode, maxMode);
        }

        // The alpha (flag 0x80): 1, while dragging the blended one (+0x900) unless the dragged item
        // goes onto it (0x101F3870)
        bagItem->alphaSetIfChanged(dragged_ == -1 || goesOnto(draggedItem_.type, item.type) ? 1.0f : alpha_);
        bagItem->update(dt);
    }

    for (i32 i = m_NbSlot; i < kSlots; i++) {
        HudBagItem* bagItem = slotScreen_[size_t(i)].element.get();
        if (!bagItem) continue;

        hide(*bagItem);
        bagItem->update(dt);
    }

    // The quick slots: the hotkeys' slots sent when they change (setQuickSlotEvent: the slot's old
    // icon cleared with "10" unless another hotkey still holds it or it blinks, its new icon 24, 25,
    // 35 or 36)
    if (showSlots) {
        for (i32 i = 0; i < kHotkeys; i++) {
            if (hotkeys_[i] == quickSent_[i]) continue;

            const i32 oldSlot = quickSent_[i];
            if (oldSlot != -1 && oldSlot != quickBlink_) {
                bool held = false;
                for (i32 k = 0; k < kHotkeys; k++) held = held || hotkeys_[k] == oldSlot;
                if (!held) event("setQuickSlotEvent", {"bag_" + std::to_string(oldSlot), "10"});
            }

            if (hotkeys_[i] != -1) {
                // (A nested ternary kept: a helper or an if chain compiles to other instructions here)
                const i32 icon = i == 0   ? kQuickIconFirst
                                 : i == 1 ? kQuickIconSecond
                                 : i == 2 ? kQuickIconThird
                                          : kQuickIconFourth;

                event("setQuickSlotEvent", {"bag_" + std::to_string(hotkeys_[i]), std::to_string(icon)});
            }

            quickSent_[i] = hotkeys_[i];
        }
    }

    // The loot entries: while looting on the loot side and on or asked, those within the loot's
    // entries (+0x130) shown: an empty one at frame 2 with no content, a held one at frame 2 (3
    // while dragging) with its type; placed as the slots (the selected one with the notice 8 once),
    // the slot size; the count shown for the counted types (0x101F46D0) or a maximum of 2 or more:
    // a weapon's count alone (mode 2 at 0, 1 full), ammunition's alone (1 full), a torch's battery
    // (0x101FCFD0), another's count and maximum; the others hidden at frame 2
    const bool showLoot = looting_ && (on_ || asked) && lootRight_;
    for (i32 i = 0; i < i32(lootScreen_.size()); i++) {
        SlotScreen& screen = lootScreen_[size_t(i)];
        HudBagItem* bagItem = screen.element.get();
        if (!bagItem) continue;
        if (!showLoot || lootCount_ <= i) {
            hide(*bagItem);
            frameSet(*bagItem, kSlotFrameNormal);
            bagItem->update(dt);
            continue;
        }

        Slot& lootItem = loot_[size_t(i)];
        bagItem->visibleSet(true);
        if (lootItem.type == -1) {
            frameSet(*bagItem, kSlotFrameNormal);
            bagItem->contentFrameSet(-1);  // 0x101262E0(-1)
            bagItem->partsVisibleSet(false);
        } else {
            frameSet(*bagItem, dragged_ != -1 ? kSlotFrameDragged : kSlotFrameNormal);
            bagItem->typeSet(lootItem.type);  // 0x10126350
            bagItem->partsVisibleSet(true);
        }

        const bool held = dragged_ != -1 && controller_->zoneHeld(bagItem->zone());
        bool selected = false;
        if (held || i == lootSelection_) {
            if (!screen.sounded) {
                notice(kNoticeSlotSelected);
                screen.sounded = true;
            }

            selected = true;
        } else {
            screen.sounded = false;
        }

        bagItem->positionSet((((screen.x + kSlotBaseX) - xOffset_) - kSlotInset) * kStageWidth,
                             ((screen.y + yOffset_) - kSlotInset) * kStageHeight);
        bagItem->sizeSet(size, size);
        bagItem->selectionSet(selected);  // 0x10126710
        if (!countAlwaysShown(lootItem.type) && lootItem.countMax < kCountMaxShownFrom) {
            bagItem->countShownSet(false);
            bagItem->countsSet(0, 0, kCountModeHidden, kCountModeHidden);
        } else {
            bagItem->countShownSet(true);
            i32 shownMax = lootItem.countMax;
            i32 countMode = kCountModeNormal;
            i32 maxMode = kCountModeNormal;

            if (isWeapon(lootItem.type)) {
                shownMax = 0;
                maxMode = kCountModeHidden;
                countMode = lootItem.count < 1
                                ? kCountModeBlink
                                : (lootItem.countMax == lootItem.count ? kCountModeFull : kCountModeNormal);
            } else if (u32(lootItem.type - kAmmunitionFirst) < kAmmunitionTypes) {
                shownMax = 0;
                maxMode = kCountModeHidden;
                countMode = lootItem.countMax == lootItem.count ? kCountModeFull : kCountModeNormal;
            } else if (lootItem.type == kItemTorchOn || lootItem.type == kItemTorchOff) {
                torchCounts(lootItem, &countMode, &maxMode);
                shownMax = kTorchCountMax;
            }

            bagItem->countsSet(lootItem.count, shownMax, countMode, maxMode);  // 0x10126450
        }

        bagItem->alphaSetIfChanged(dragged_ == -1 ? 1.0f : alpha_);
        bagItem->update(dt);
    }

    // The dragged item (dps_dragNdrop, +0x824): nothing dragged, its content none and hidden; else at
    // the drag's place (+0x81C, +0x820) less half its scaled size and (3, 1.68) scaled, its scale
    // (+0x8DC), frame 1 for the equipped slot's (2 else), its type and counts as a slot's (the count
    // hidden when its entry's maximum is under 2, but for the types 2 and 4), shown from its second
    // frame (+0x858)
    if (drag_) {
        if (dragged_ == -1) {
            drag_->contentFrameSet(-1);
            hide(*drag_);
        } else {
            const Slot& source = draggedLoot_ ? loot_[size_t(dragged_)] : slots_[size_t(dragged_)];
            const f32 scale = dragScale_;
            const f32 half = scale * dragSize_ * 0.5f;

            drag_->positionSet((dragX_ - half) - scale * kDragPivotX * 0.5f,
                               (dragY_ - half) - scale * kDragPivotY * 0.5f);
            drag_->scaleSet(dragScale_, dragScale_);

            // The equipped slot's frame (1) when it is the dragged one, else 2 (kSlotFrameEquipped, kSlotFrameNormal)
            frameSet(*drag_, (dragged_ != equipped_) + 1);
            drag_->typeSet(draggedItem_.type);
            if (source.countMax < kCountMaxShownFrom && source.type != kItemCrossbow && source.type != kItemShotgun) {
                drag_->countShownSet(false);
                drag_->countsSet(0, 0, kCountModeHidden, kCountModeHidden);
            } else {
                drag_->countShownSet(true);
                const i32 draggedType = draggedItem_.type;
                i32 shownMax = draggedItem_.countMax;
                i32 countMode = kCountModeNormal;
                i32 maxMode = kCountModeNormal;

                if (isWeapon(draggedType)) {
                    if (!draggedLoot_) {
                        shownMax = ammunition(Inventory::ammunitionTypeOf(draggedType));  // 0x10053670, 0x101F6CD0
                    } else {
                        shownMax = 0;
                        maxMode = kCountModeHidden;
                    }

                    countMode = draggedItem_.count < 1
                                    ? kCountModeBlink
                                    : (draggedItem_.countMax == draggedItem_.count ? kCountModeFull : kCountModeNormal);
                } else if (u32(draggedType - kAmmunitionFirst) < kAmmunitionTypes) {
                    shownMax = 0;
                    maxMode = kCountModeHidden;
                    countMode = draggedItem_.countMax == draggedItem_.count ? kCountModeFull : kCountModeNormal;
                } else if (draggedType == kItemTorchOn || draggedType == kItemTorchOff) {
                    torchCounts(draggedItem_, &countMode, &maxMode);
                }

                drag_->countsSet(draggedItem_.count, shownMax, countMode, maxMode);
            }

            if (0 < dragFrames_) drag_->visibleSet(true);
            dragFrames_++;
        }

        drag_->update(dt);
    }

    // The trash (+0x920): shown while on or asked, dragging from another slot than the equipped one
    // an item that may go (not 0x101F8A80's) for more than 0.2 s (+0x9A4); held in its zone, 1.18 its
    // size (DAT_1035A028; the notice 0xE as it grows), else its own
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    trashShown_ = false;
    if ((on_ || asked) && dragged_ != -1 && pressedSlot_ != equipped_) {
        trashShown_ = !trashRefused(draggedItem_.type) && kTrashDelay < g_AIFunctionTable->TIME_Get() - dragStartTime_;
    }

    if (fire) {
        fire->movieElementSetVisible(kPlayer, trash_, trashShown_);  // vt+0x74
        if (trashShown_) {
            f32 width = trashW_;
            f32 height = trashH_;
            if (controller_->zoneHeld(trashZone_)) {
                f32 nowWidth = 0;
                f32 nowHeight = 0;
                fire->movieElementSizeGet(kPlayer, trash_, &nowWidth, &nowHeight);  // vt+0x94
                const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
                if (aiTable.MTH_FloatNullEpsilon(nowWidth - trashW_) != 0 &&
                    aiTable.MTH_FloatNullEpsilon(nowHeight - trashH_) != 0)
                    notice(kNoticeTrashGrown);

                width = trashW_ * kTrashHeldScale;
                height = trashH_ * kTrashHeldScale;
            }

            fire->movieElementSetSize(kPlayer, trash_, width, height);  // vt+0x6C
        }
    }

    // The application's backpack element shown while on or asked (+0x92C stays 0)
    if ((on_ || asked) && drcManager)
        if (FIRe::FIRe_Interface* movie = g_FIRe_FIRe_Interface)
            movie->movieElementSetVisible(kPlayer, drcManager->backpackElement(), true);

    screenBackpackUpdate();  // 0x10200800
    if (!fire) return;

    if (!asked && !on_) {
        if (fire->isMovieElementValid(kPlayer, background_)) fire->movieElementSetVisible(kPlayer, background_, false);
        return;
    }

    if (drcManager && fire->isMovieElementValid(kPlayer, drcManager->backpackElement())) {
        fire->movieElementSetVisible(kPlayer, background_, true);

        // (0x102AAF80: 1, so y 1 × 384 − 384)
        fire->movieElementSetPosXY(kPlayer, drcManager->backpackElement(), 0.0f, 0.0f);
    }
}

void AppInventory::screenBackpackUpdate() {
    // 0x10200800
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const f32 dt = aiTable.TIME_GetDT();

    if (looting_) {
        // The application's backpack element at frame 1 on the loot side, 2 on the slots' (on a
        // change, +0x9D0)
        const i32 frame = lootRight_ ? kBackpackElementLootSide : kBackpackElementSlotsSide;
        if (backpackFrame_ != frame) {
            if (fire && manager_) fire->movieElementGotoFrame(kPlayer, manager_->backpackElement(), frame, false);
            backpackFrame_ = frame;
        }

        // The loot type (+0x948) shown at the container's m_lootPicto (2 without), and the container's
        // text (+0x940): the players list's menu bank (+0x1000), file 0, by the picto: 1, 10, 11
        // 0x2F; 3 9; 4 0xF; 5 0xD; 6 0xB (0x33 for the previous survivor's, type 9); 8 0xC; 9 10;
        // 0xC..0xF 0x7A..0x7D; else (and without a container) 0x31
        const AI_InteractiveObjectCallback* container = lootContainer();  // 0x101F6CA0
        i32 picto = kLootPictoNone;
        i32 entry = kLootEntryNone;

        if (container) {
            picto = container->lootPicto();

            // picto -> the loot text's entry of the menu bank's file 0, a table of the DLL's
            switch (picto) {
                case 1:
                case 10:
                case 0xB:
                    entry = 0x2F;
                    break;
                case 3:
                    entry = 9;
                    break;
                case 4:
                    entry = 0xF;
                    break;
                case 5:
                    entry = 0xD;
                    break;
                case 6:
                    entry = container->lootType() == kLootTypePreviousSurvivor ? kLootEntryPreviousSurvivor : 0xB;
                    break;
                case 8:
                    entry = 0xC;
                    break;
                case 9:
                    entry = 10;
                    break;
                case 0xC:
                    entry = 0x7A;
                    break;
                case 0xD:
                    entry = 0x7B;
                    break;
                case 0xE:
                    entry = 0x7C;
                    break;
                case 0xF:
                    entry = 0x7D;
                    break;
                default:
                    break;
            }
        }

        lootType_->visibleSet(true);
        frameSet(*lootType_, picto);
        lootType_->update(dt);

        const PlayerManager* playerManager = PlayerManager::instance();
        const auto bankText = [&](i32 file, i32 rank) {
            StringStruct text;  // (+4: DAT_10382E40, 0)
            text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
            text.txtRank = file;
            text.txdRank = rank;
            text.subRank = 0;

            return text.text();
        };

        // vt+0x80
        if (fire) fire->movieElementSetText(kPlayer, lootableText_, bankText(kMenuFileLootTexts, entry).c_str());

        // The backpack type (+0x94C): a dragged quest item's frame 7 (and the title 0x10C), a letter
        // or map piece's 0x10; else the backpack's size (0xB big, 10 medium, 1); the title (+0x944):
        // the menu bank's file 5 entry 0xE6 (0x10C)
        i32 title = kTitleBackpack;
        const APPQuestItems* questItems = manager_ ? manager_->questItems() : nullptr;
        if (dragged_ != -1 && questItem(draggedItem_.type)) {  // 0x101F8530 (+0x810)
            frameSet(*backpackType_, kBackpackFrameQuestItem);
            title = kTitleQuestItems;
        } else if (dragged_ != -1 && letterOrMap(draggedItem_.type)) {  // 0x101F84F0
            frameSet(*backpackType_, kBackpackFrameLetterOrMap);
        } else {
            // (A nested ternary: an if chain compiles to other registers, so the DLL's shape stays)
            frameSet(*backpackType_, questItems && questItems->has(kItemBigBackpack)      ? kBackpackFrameBig
                                     : questItems && questItems->has(kItemMediumBackpack) ? kBackpackFrameMedium
                                                                                          : kBackpackFrameSmall);
        }

        if (fire) fire->movieElementSetText(kPlayer, lootableTitle_, bankText(kMenuFileTitles, title).c_str());

        HudElement* dimmed = nullptr;  // the side's other element, at 0.8 when full
        bool full = false;
        if (!lootRight_) {
            // The slots' side: the backpack type at alpha 1, the tabs hidden; a chest with room (fewer
            // than 30 typed) and a dragged slot that may go in (0x101F3960: not the equipped one,
            // the bat, a torch or the pistol): the chest's pulse (+0x964) toward its target at 10 a
            // second while a drag is held over the chest's zone (+0x9D8: the bottom tab shown, the
            // notice 0xF once, +0xA04), else back to 1 at 20 a second; otherwise the loot type at 0.8
            // when the container's typed entries are 30
            backpackType_->alphaSetIfChanged(1.0f);
            hide(*topTab_);
            hide(*bottomTab_);

            const i32 typed = container ? container->typedCount() : 0;  // vt+0x6C
            const bool mayPut = dragged_ != equipped_ && draggedItem_.type != kItemBat &&
                                draggedItem_.type != kItemTorchOn && draggedItem_.type != kItemTorchOff &&
                                draggedItem_.type != kItemHandgun;

            if (!container || container->lootType() != kLootTypeChest || kChestEntries - 1 < typed || !mayPut) {
                full = typed == kChestEntries;
                dimmed = lootType_.get();
            } else if (dragged_ == -1) {
                if (aiTable.MTH_FloatNullEpsilon(chestPulse_ - 1.0f) == 0)
                    chestPulse_ = aiTable.MTH_FloatBlend(chestPulse_, 1.0f, dt * kPulseBackRate);
                else
                    chestPulse_ = 1.0f;
            } else {
                if (controller_ && controller_->zoneHeld(bagZoneBottom_)) {  // 0x10196F30
                    bottomTab_->visibleSet(true);  // 0x10098A80(1)
                    if (!chestDropNoticed_) {
                        chestDropNoticed_ = true;
                        notice(kNoticeDropTarget);  // 0x101CF150
                    }
                }

                chestPulse_ = aiTable.MTH_FloatBlend(chestPulse_, chestPulseTarget_, dt * kPulseRate);
            }
        } else {
            // The loot side: the loot type at alpha 1, the tabs hidden; with a drag and an empty slot,
            // the bag's pulse (+0x95C) toward its target at 10 a second (at most it) while held over
            // the bag's zone (+0x9D4: the top tab shown, the notice 0xF once, +0xA00), else back to 1
            // at 20 a second; the backpack type at 0.8 with no empty slot
            lootType_->alphaSetIfChanged(1.0f);
            hide(*topTab_);
            hide(*bottomTab_);
            if (dragged_ == -1 || emptySlots_ == 0) {
                if (aiTable.MTH_FloatNullEpsilon(bagPulse_ - 1.0f) == 0)
                    bagPulse_ = aiTable.MTH_FloatBlend(bagPulse_, 1.0f, dt * kPulseBackRate);
                else
                    bagPulse_ = 1.0f;
            } else {
                if (controller_ && controller_->zoneHeld(bagZoneTop_)) {
                    topTab_->visibleSet(true);
                    if (!bagDropNoticed_) {
                        bagDropNoticed_ = true;
                        notice(kNoticeDropTarget);
                    }
                }

                if (bagPulse_ <= bagPulseTarget_)
                    bagPulse_ = aiTable.MTH_FloatBlend(bagPulse_, bagPulseTarget_, dt * kPulseRate);
                else
                    bagPulse_ = bagPulseTarget_;
            }

            full = emptySlots_ == 0;
            dimmed = backpackType_.get();
        }

        if (dimmed) dimmed->alphaSetIfChanged(full ? kFullAlpha : 1.0f);

        backpackType_->visibleSet(true);
        backpackType_->update(dt);

        // The sides' zones: the bag's pressed on the loot side goes to the slots' side, else the
        // chest's (the loot type's) pressed on the slots' side to the loot side (the notice 3 each)
        if (bagZoneTop_ != kZoneNone && controller_) {
            if (controller_->zonePressed(bagZoneTop_) && lootRight_) {
                notice(kNoticeSideSwitch);
                lootRight_ = false;
            } else if (controller_->zonePressed(bagZoneBottom_) && !lootRight_) {  // 0x101CEFE0
                notice(kNoticeSideSwitch);
                lootRight_ = true;
            }
        }

        topTab_->update(dt);
        bottomTab_->update(dt);
        return;
    }

    if (backpackFrame_ != kBackpackElementNotLooting) {
        if (fire && manager_)
            fire->movieElementGotoFrame(kPlayer, manager_->backpackElement(), kBackpackElementNotLooting, false);

        backpackFrame_ = kBackpackElementNotLooting;
        backpackType_->alphaSetIfChanged(1.0f);
        backpackType_->visibleSet(true);
        hide(*topTab_);
        hide(*bottomTab_);
    }

    const APPQuestItems* questItems = manager_ ? manager_->questItems() : nullptr;
    if (questItems && questItems->has(kItemBigBackpack))
        frameSet(*backpackType_, kBackpackFrameBig);
    else if (questItems && questItems->has(kItemMediumBackpack))
        frameSet(*backpackType_, kBackpackFrameMedium);
    else
        frameSet(*backpackType_, kBackpackFrameSmall);

    backpackType_->update(g_AIFunctionTable->TIME_GetDT());
    topTab_->update(g_AIFunctionTable->TIME_GetDT());
    bottomTab_->update(g_AIFunctionTable->TIME_GetDT());
}

}  // namespace Rabbids
