#include <algorithm>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/UserInterface/DialogManager.h"

// AppInventoryDrag: the backpack screen's drag and drop and its key guide (rabbids::AppInventory, the DRC manager's
// application 12). The drag and drop (0x101FD700, drag()) follows the GamePad's touch, on PC the mouse's left button:
// an item pressed and held is dragged and dropped on a slot, the trash, a chest or the bag. The touch zones
// (0x101F39A0), the stacking of an item onto another (0x101F3EA0) and the scroll bar's thumb belong to it. The key
// guide (vt+0x64, 0x101FD160, iconsUpdate()) shows the keys under the backpack's screen by the selected item.
// Was: app_inventory_drag.cpp, app_inventory_icons.cpp.
// Specified in docs/gameplay/inventory.md 9.4 (the drag and drop, the key guide).

namespace Rabbids {

// rabbids::AppInventory's drag and drop (0x101FD700) and its touch zones (0x101F39A0): the GamePad's
// touch, on PC the mouse's left button (the controller's touch, PlayerManagerInput.cpp). An item
// pressed and held is dragged; dropped on a slot it moves there, swaps or stacks (ammunition onto
// its weapon); on the trash it's dropped at the feet; elsewhere its quick slot is cleared; a press
// and a release on the same slot within 0.2 s select it; the scroll bar drags the slots.
// docs/gameplay/inventory.md 9.4. The game flags' bit 6 (the versus modes) is taken as 0 (T18);
// the holsters (m_NbHolster 0 in the campaign) are never pressed nor dropped on.
namespace {

// The item types this file tests, spelled as AppInventory.cpp and AppInventoryItems.cpp spell them
// (docs/gameplay/inventory.md 2.1, 2.2). A weapon's type is 0..0x55, 0x12E and 0x12F (0x100E0630).
constexpr i32 kItemHandgun = 1;                // the Browning
constexpr i32 kItemBaseballBat = 6;            // the cricket bat
constexpr i32 kItemAboveBaseballBat = 7;       // the types below it that may not be thrown away: the bat, the pistol
constexpr i32 kItemWeaponEnd = 0x56;           // one past the last weapon type (0x55)
constexpr i32 kItemWeaponNoPrefab = 0x12E;     // a weapon type without a prefab (302)
constexpr i32 kItemMineTrap = 0x12F;           // a weapon type, a throwable (303)
constexpr i32 kItemTorchOff = 0x1F6;           // 502: the torch off, its count the battery
constexpr i32 kItemTorchOn = 0x1F7;            // 503: the torch on
constexpr i32 kItemLetterOfDee = 0x218;        // 536: a letter of Dee
constexpr i32 kItemMapPieceFirst = 0x259;      // the map pieces are 0x259..0x266
constexpr i32 kItemMapPieceLast = 0x266;
constexpr i32 kItemMedicineFirst = 0xC9;       // 0x101F8960: the medicines, 0xC9..0xD0
constexpr i32 kItemMedicineLast = 0xD0;
constexpr i32 kItemMedicineProbaFirst = 0xD3;  // and 0xD3..0xD5
constexpr i32 kItemMedicineProbaLast = 0xD5;

// The weapons an ammunition loads (0x101F3870's and 0x101F3EA0's pairs; the names of AppInventoryItems.cpp)
constexpr i32 kWeaponTypeHandgun = 1;
constexpr i32 kWeaponTypeShotgun = 2;
constexpr i32 kWeaponTypeSniper = 3;
constexpr i32 kWeaponTypeCrossbow = 4;
constexpr i32 kWeaponTypeTurret = 10;
constexpr i32 kWeaponTypeUmp45 = 0xB;
constexpr i32 kWeaponTypeMp5 = 0xC;
constexpr i32 kWeaponTypeDesertEagle = 0xD;
constexpr i32 kWeaponTypeP226 = 0xE;
constexpr i32 kWeaponTypeDoubleBarrelShotgun = 0xF;
constexpr i32 kWeaponTypeBenelli = 0x10;
constexpr i32 kWeaponTypeLeeEnfield = 0x11;
constexpr i32 kWeaponTypeRemington = 0x12;
constexpr i32 kWeaponTypeAk47 = 0x13;
constexpr i32 kWeaponTypeSa80 = 0x14;
constexpr i32 kWeaponTypeSniperVariant54 = 0x54;  // [I] named by its ammunition: 103, the sniper's (inventory.md 4.1)

// The ammunition types, 101..110 (105 has none)
constexpr i32 kAmmunitionRangeBase = 100;  // the ammunition types are above it, below kAmmunitionEnd
constexpr i32 kAmmunitionHandgun = 0x65;
constexpr i32 kAmmunitionShotgun = 0x66;
constexpr i32 kAmmunitionSniper = 0x67;
constexpr i32 kAmmunitionCrossbow = 0x68;
constexpr i32 kAmmunitionSubmachineGun = 0x6A;
constexpr i32 kAmmunitionAssaultRifle = 0x6B;
constexpr i32 kAmmunitionMagnum = 0x6C;
constexpr i32 kAmmunitionCarbine = 0x6D;
constexpr i32 kAmmunitionTurret = 0x6E;
constexpr i32 kAmmunitionEnd = 0x6F;  // one past the last ammunition type (110)

// The entries: the last of the 30 slots, the first one counted as past the slots (the DLL's own tests, 0x1F), the four
// quick slots, and the sizes of the backpacks that the scroll bar's span depends on (m_NbSlotMediumBackpack and Big)
constexpr i32 kLastSlot = 0x1D;
constexpr i32 kHolsterIndexFirst = 0x1F;
constexpr i32 kHotkeyCount = 4;
constexpr i32 kMediumBackpackSlots = 0x10;
constexpr i32 kBigBackpackSlots = 0x14;

// The DRC manager's GamePad tutorial slots and the states the drag sets (docs/gameplay/inventory.md 9.4)
constexpr i32 kTutorialSlotInventory = 1;  // the inventory's (+0x6C8)
constexpr i32 kTutorialSlotBadge = 4;  // the badge's (+0x6D4)
constexpr i32 kTutorialStateNext = 4;  // an active badge tutorial goes on to this
constexpr i32 kTutorialStateOnTv = 5;  // an active inventory tutorial goes to the TV

// A touch zone not made (the reset's value; PlayerManager::kZones)
constexpr u32 kZoneNone = 0x80;

// The controller's touch flags (+0x33A8, PlayerManager.h): held, released, and the raw "touching"
constexpr u32 kTouchHeld = 0x10;
constexpr u32 kTouchReleased = 0x20;
constexpr u32 kTouchTouching = 0x10000;

// The notices the application plays (0x101CF150: the sound item): the grab and the drop's results; the entries past
// the slots play their own for a grab and a move
constexpr i32 kNoticeTrashed = 2;  // thrown at the feet
constexpr i32 kNoticeSlotGrabbed = 3;  // a slot or a loot entry picked up
constexpr i32 kNoticeMoved = 4;  // moved or swapped
constexpr i32 kNoticeStacked = 5;  // stacked onto an item of its type, or ammunition onto its weapon
constexpr i32 kNoticeRefused = 6;  // the drop was refused
constexpr i32 kNoticeHolsterGrabbed = 0xD;  // an entry past the slots picked up
constexpr i32 kNoticeHolsterMoved = 0xF;  // moved onto an entry past the slots
constexpr i32 kNoticeTaken = 0x2A;  // taken out of the container, or out of a holster
constexpr i32 kNoticePutIn = 0x2B;  // put into the container

// The loot container's type of a chest (m_lootType, 0x101F89A0)
constexpr i32 kLootTypeChest = 6;

// The zones, on the GamePad's screen read as fractions (0..1): the backpack's two (the upper one holds the bag and the
// holsters, the lower one the chest), the trash's, and where the slots are pressed
constexpr f32 kBagZoneLeft = 0.228f;
constexpr f32 kBagZoneRight = 0.3664f;
constexpr f32 kBagZoneTopTop = 0.41944444f;
constexpr f32 kBagZoneTopBottom = 0.55277777f;
constexpr f32 kBagZoneBottomTop = 0.56111109f;
constexpr f32 kBagZoneBottomBottom = 0.69444442f;
constexpr f32 kStageWidthInverse = 0.0014619883f;  // 1 / 684: the movie's stage the trash's place is given on
constexpr f32 kStageHeightInverse = 0.0026041667f;  // 1 / 384

// a press between these x (273 / 854 .. 752.5 / 854) is on the slots
constexpr f32 kSlotAreaLeft = 0.3196721f;
constexpr f32 kSlotAreaRight = 0.88117087f;

// The drag's times and distances: a press within kPressKeepSeconds of the release keeps the pressed entry, a move of
// kDragMoveDistance from the press (the scroll's) starts no drag, a last-move change under kMoveEpsilon is ignored, and
// a press and a release closer than kTapDistance within kTapSeconds select (0x101F8A10)
constexpr f32 kPressKeepSeconds = 0.05f;
constexpr f32 kDragMoveDistance = 0.05f;
constexpr f32 kMoveEpsilon = 0.002f;
constexpr f32 kTapDistance = 0.2f;
constexpr f32 kTapSeconds = 0.2f;

// The GamePad's screen in pixels (the scroll bar's thumb is read in them) and the thumb's place and size on it
constexpr f32 kScreenWidth = 854.0f;
constexpr f32 kScreenHeight = 480.0f;
constexpr f32 kThumbLeftBase = 273.0f;  // the thumb's left at the ratio 0
constexpr f32 kThumbWidth = 95.0f;
constexpr f32 kThumbTop = 331.0f;
constexpr f32 kThumbBottom = 368.0f;
constexpr f32 kScrollSpan = 384.51996f;  // DAT_1035A040
constexpr f32 kScrollEnd = 479.51996f;  // DAT_1035A044

// The scroll bar: it works past 14 slots (from 15 entries), the ratio's frames are 1..100, the offset is taken over the
// stage's width (684), and the span has a margin and additions for 16 slots, 20 slots and the loot's missing entries
constexpr i32 kSlotsWithoutScroll = 0xE;
constexpr i32 kEntriesWithScroll = 0xF;
constexpr i32 kLootSpanLimit = 0x1E;  // 30: the loot's span grows by the entries short of it
constexpr f32 kScrollFrameSpan = 99.0f;
constexpr f32 kScrollStage = 684.0f;
constexpr f32 kSpanMargin = 40.0f;
constexpr f32 kSpanMediumBackpack = 38.07997f;
constexpr f32 kSpanBigBackpack = 27.199978f;
constexpr f32 kSpanLootStep = 2.719998f;

// The key guide: the slots of the seven icons (DRCApplication's key guide) and the actions this application shows (the
// DLL's own numbers; the glyph and label tables of DRCApplication::iconGlyph / iconLabel are indexed by them)
constexpr i32 kIconSlotMain = 0;  // E: the take, the use, the equip or the put in
constexpr i32 kIconSlotSide = 1;  // T, while looting: the side's switch
constexpr i32 kIconSlotDrop = 2;  // R: the drop
constexpr i32 kIconSlotClose = 3;  // Q: the close
constexpr i32 kIconSlotCarouselC = 5;
constexpr i32 kIconSlotCarouselV = 6;
constexpr i32 kKeyActionNone = 0;
constexpr i32 kKeyActionTake = 3;
constexpr i32 kKeyActionDrop = 5;
constexpr i32 kKeyActionUse = 6;
constexpr i32 kKeyActionPutIn = 7;
constexpr i32 kKeyActionEquip = 8;
constexpr i32 kKeyActionSwitchSide = 9;
constexpr i32 kKeyActionSwitchSideSlots = 10;  // the side's switch shown from the slots' side

// The quick slots' helper of the GamePad's movie: its title is the menu bank's file 5 entry 0xE2 (0x101CECC0(0xE2))
constexpr i32 kMenuBankFileKeys = 5;
constexpr i32 kQuickslotsTitleEntry = 0xE2;

f32 now() { return g_AIFunctionTable->TIME_Get(); }

// MTH_VecDistance's
f32 distance(const Gear::Vec3& from, const Gear::Vec3& to) {
    const f32 dx = from.x - to.x;
    const f32 dy = from.y - to.y;
    const f32 dz = from.z - to.z;

    return std::sqrt(dx * dx + dy * dy + dz * dz);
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

}  // namespace

bool AppInventory::trashRefused(i32 type) {
    // 0x101F8A80 (the versus modes' bit 6 taken as 0)
    if (questItem(type)) return true;

    // The bat, the pistol and the torches
    if (type < kItemAboveBaseballBat ? (type == kItemBaseballBat || type == kItemHandgun)
                                     : u32(type - kItemTorchOff) < 2)
        return true;

    return type == kItemLetterOfDee || (kItemMapPieceFirst <= type && type <= kItemMapPieceLast);
}

bool AppInventory::goesOnto(i32 item, i32 onto) {
    // 0x101F3870: an ammunition onto a weapon it loads, or the same type (a weapon's only for 0)
    if (ammoOnto(item, onto)) return true;
    if (item != onto) return false;
    if (item == 0) return true;

    return !isWeapon(item);
}

bool AppInventory::ammoOnto(i32 ammo, i32 weapon) {
    // 0x101F3870's and 0x101F3EA0's pairs: 101 the pistols (1, 0xE), 102 the shotguns (2, 0x10,
    // 0xF), 103 the rifles (3, 0x54), 104 4, 106 0xB / 0xC, 107 0x13 / 0x14, 108 0xD, 109 0x11 /
    // 0x12, 110 10
    switch (ammo) {
        case kAmmunitionHandgun:
            return weapon == kWeaponTypeHandgun || weapon == kWeaponTypeP226;

        case kAmmunitionShotgun:
            return weapon == kWeaponTypeShotgun || weapon == kWeaponTypeBenelli ||
                   weapon == kWeaponTypeDoubleBarrelShotgun;

        case kAmmunitionSniper:
            return weapon == kWeaponTypeSniper || weapon == kWeaponTypeSniperVariant54;

        case kAmmunitionCrossbow:
            return weapon == kWeaponTypeCrossbow;

        case kAmmunitionSubmachineGun:
            return weapon == kWeaponTypeUmp45 || weapon == kWeaponTypeMp5;

        case kAmmunitionAssaultRifle:
            return weapon == kWeaponTypeAk47 || weapon == kWeaponTypeSa80;

        case kAmmunitionMagnum:
            return weapon == kWeaponTypeDesertEagle;

        case kAmmunitionCarbine:
            return weapon == kWeaponTypeLeeEnfield || weapon == kWeaponTypeRemington;

        case kAmmunitionTurret:
            return weapon == kWeaponTypeTurret;

        default:
            return false;
    }
}

void AppInventory::dragEnd() {
    // 0x101FA930
    draggedItem_ = Slot{};
    dragged_ = -1;
    dragEndTime_ = now();
    dropEnded_ = true;
    dropEndTime_ = now();
}

void AppInventory::touchZones() {
    // 0x101F39A0, each update, with a controller and ready
    PlayerManager* controller = controller_;
    if (!controller || !ready_) return;

    const bool slotsNew = on_ && !slotZonesMade_;
    const bool screenMade = screenZoneMade_;
    const bool lootNew = looting_ && on_ && !lootZonesMade_;

    // The scroll moved (+0x880) while on: the made zones made again at the elements' places
    if (scrolling_ && on_) {
        if (slotZonesMade_) {
            for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneRemove();  // 0x10125D20
            for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneAdd(controller);  // 0x10125C30
        }

        if (lootZonesMade_) {
            for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneRemove();
            for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneAdd(controller);
        }
    }

    // A zone freed when it was made, then made again over the rectangle (left, top, right, bottom)
    auto zoneRemade = [&](u32& zone, f32 left, f32 top, f32 right, f32 bottom) {
        if (zone != kZoneNone) controller->zoneRemove(zone);  // 0x10196BE0
        zone = controller->zoneAdd(left, top, right, bottom);  // 0x10196AF0
    };

    if (slotsNew) {
        // On: the slots' zones, the backpack's two (+0x9D4, +0x9D8) and the trash's (+0x924: its place
        // less half its size to its place plus its size, over the 684 x 384 stage)
        for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneAdd(controller);

        zoneRemade(bagZoneTop_, kBagZoneLeft, kBagZoneTopTop, kBagZoneRight, kBagZoneTopBottom);
        zoneRemade(bagZoneBottom_, kBagZoneLeft, kBagZoneBottomTop, kBagZoneRight, kBagZoneBottomBottom);
        zoneRemade(trashZone_, (trashX_ - trashW_ * 0.5f) * kStageWidthInverse,
                   (trashY_ - trashH_ * 0.5f) * kStageHeightInverse, (trashX_ + trashW_) * kStageWidthInverse,
                   (trashY_ + trashH_) * kStageHeightInverse);
        slotZonesMade_ = true;
    }

    if (!on_ && slotZonesMade_) {
        // Off: the slots' and the trash's freed (the backpack's two kept)
        for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneRemove();

        if (trashZone_ != kZoneNone) {
            controller->zoneRemove(trashZone_);
            trashZone_ = kZoneNone;
        }

        slotZonesMade_ = false;
    }

    if (lootNew) {
        for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneAdd(controller);
        lootZonesMade_ = true;
    }

    if (!on_ && lootZonesMade_) {
        for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneRemove();
        lootZonesMade_ = false;
    }

    // The whole window's zone (+0x82C), once: what the drag reads the press and the release from
    if (!screenMade) {
        zoneRemade(screenZone_, 0.0f, 0.0f, 1.0f, 1.0f);
        screenZoneMade_ = true;
    }
}

void AppInventory::drag() {
    // 0x101FD700, each update with a controller
    PlayerManager* controller = controller_;
    if (!controller || screenZone_ == kZoneNone) return;

    bool ended = false;  // (local_5: a drop ended this update)
    tapped_ = false;  // +0xA08

    // (+0x12C's +0xC set: nothing. [I] What sets it isn't traced; taken as 0)
    const bool asked = manager_ && manager_->askedIs(type_);  // 0x102ABF60(+0xC8)
    if (asked && dragged_ != -1) {
        dragEnd();
        return;
    }

    if (!controller->zonePressed(screenZone_)) {
        // The release (or the touch let go while dragging, +0x33A8 without 0x10): where it went
        if (controller->zoneReleased(screenZone_) || (dragged_ != -1 && !(controller->touchFlags() & kTouchHeld))) {
            dropTime_ = now();  // +0x830
            intoContainer_ = false;
            intoBag_ = intoHolster_ = false;
            dropAt_ = controller->touchScreen();  // +0x100 (0x10196D20)
            target_ = -1;

            // (The holsters' zones released first, 30 + i: m_NbHolster 0, none)
            if (!on_) return;
            if (dropAt(asked)) ended = true;
        }
    } else {
        // A press: the slot (+0xEC) or the loot entry (+0xF0) under it, its time (+0x8D8). (Kept
        // within 0.05 s of a release while dragging)
        if (dragged_ == -1 || kPressKeepSeconds < now() - dropTime_) {
            pressedLoot_ = -1;
            pressedSlot_ = -1;
        }

        touchAt_ = controller->touchScreen();  // +0xF4

        // (The holsters' zones held, 30 + i: none)
        if (kSlotAreaLeft < touchAt_.x && touchAt_.x < kSlotAreaRight && pressedSlot_ == -1) {
            if ((!looting_ || !lootRight_) && on_) {
                for (i32 i = 0; i < m_NbSlot && on_; i++) {
                    const u32 zone = slotScreen_[size_t(i)].element->zone();
                    if (zone < kZoneNone && controller->zoneHeld(zone)) {  // 0x10196F30
                        pressedSlot_ = i;
                        pressTime_ = now();
                    }
                }
            }

            if (pressedSlot_ == -1) {
                // Nothing pressed on the slots: the badge's GamePad tutorial (+0x6D4) active goes to 4
                if (manager_ && manager_->tutorialActive(kTutorialSlotBadge))
                    manager_->tutorialStateSet(kTutorialSlotBadge, kTutorialStateNext);

                if (looting_ && lootRight_) {
                    for (i32 i = 0; on_ && i < lootCount_ && pressedLoot_ == -1; i++) {
                        if (lootScreen_[size_t(i)].element->zonePressed()) {  // 0x101F7600
                            pressedLoot_ = i;
                            pressTime_ = now();
                        }
                    }
                }
            }
        }
    }

    // (LAB_101fecc6) A drop that ended without a place (+0x838): the dragged item cleared
    if (dropEnded_) {
        draggedItem_ = Slot{};
        dragged_ = -1;
        dragEndTime_ = now();
        dropEndTime_ = now();
        ended = true;
        dropEnded_ = false;
    }

    // Touching (+0x33A8's 0x10000): the last move's place (+0x10C, past 0.002); nothing dragged and
    // no move yet (+0x9B0): moved 0.05 from the press, the scroll's; else held a while (+0x3398 above
    // 0), the drag's start (+0x9A4) from the pressed slot (the notice 3, 0xD past the 30 slots) or
    // loot entry (3)
    if (!on_ || !(controller->touchFlags() & kTouchTouching)) {
        moved_ = false;
    } else {
        const Gear::Vec3 last = controller->touchScreenLast();  // 0x10196E00
        if (kMoveEpsilon < std::fabs(lastAt_.x - last.x) || kMoveEpsilon < std::fabs(lastAt_.y - last.y))
            lastAt_ = last;

        if (dragged_ == -1 && !moved_) {
            if (kDragMoveDistance <= distance(lastAt_, touchAt_)) {
                moved_ = true;
            } else if (0.0f < controller->touchTime()) {
                dragStartTime_ = now();

                if (pressedSlot_ == -1 || slots_[size_t(pressedSlot_)].type == -1) {
                    if (pressedLoot_ != -1 && loot_[size_t(pressedLoot_)].type != -1) {
                        notice(kNoticeSlotGrabbed);
                        dragStart(pressedLoot_, true);
                    }
                } else {
                    notice(pressedSlot_ < kHolsterIndexFirst ? kNoticeSlotGrabbed : kNoticeHolsterGrabbed);
                    dragStart(pressedSlot_, false);
                }
            }
        }

        if (dropEnded_) {
            dropEndTime_ = -1.0f;
            dropEnded_ = false;
        }
    }

    if (!on_ && !(manager_ && manager_->askedIs(type_))) return;
    scrollDrag(ended);
}

void AppInventory::dragStart(i32 index, bool loot) {
    // The entry dragged (+0x854, from the loot +0x85C), its frames (+0x858) 0, the dragged item its
    // copy (+0x810), its place the entry's (+0x81C, +0x820), its scale 1 (+0x8DC), the source's copy
    // (+0x840, +0x848, +0x84C), side (+0x844) and index (+0x850)
    const Slot& grabbed = loot ? loot_[size_t(index)] : slots_[size_t(index)];
    const SlotScreen& grabbedScreen = loot ? lootScreen_[size_t(index)] : slotScreen_[size_t(index)];

    dragged_ = index;
    draggedLoot_ = loot;
    dragFrames_ = 0;
    draggedItem_ = grabbed;
    dragX_ = grabbedScreen.x;
    dragY_ = grabbedScreen.y;
    dragScale_ = 1.0f;
    dragSource_ = grabbed;
    dragSourceIndex_ = index;
    dragSourceLoot_ = loot;
}

bool AppInventory::dropAt(bool asked) {
    // 0x101FD700's release while on: the slot (+0x8CC), the backpack's zones (into the chest +0x85D,
    // out of a holster +0x8D5), the loot entry (+0x8D0), the bag from the loot (+0x8D4), the trash;
    // true when a drop ended (local_5)
    PlayerManager* controller = controller_;

    if (!looting_ || !lootRight_) {
        for (i32 i = 0; i < m_NbSlot && target_ == -1; i++) {
            if (!slotScreen_[size_t(i)].element->zoneReleased()) continue;  // 0x101F7650

            target_ = i;
            dropAt_ = controller->touchScreen();

            // Dragging an entry onto a slot: the inventory's GamePad tutorial (+0x6C8) active goes to
            // the TV (5). (The holsters' zones before the slots', 0x101FDB74 and 0x101FDC37 in the
            // m_NbHolster loop, never run: no holster)
            if (dragged_ != -1 && manager_ && !manager_->tutorialShown(kTutorialSlotInventory) &&
                manager_->tutorialActive(kTutorialSlotInventory))
                manager_->tutorialStateSet(kTutorialSlotInventory, kTutorialStateOnTv);
        }

        if (target_ != -1 && target_ < m_NbSlot && dragged_ != -1 && dragged_ == equipped_) target_ = -1;
    }

    if (looting_) {
        const AI_InteractiveObjectCallback* container = lootContainer();

        if (controller->zoneReleased(bagZoneBottom_) && container && container->lootType() == kLootTypeChest &&
            !draggedLoot_)  // 0x101F89A0
            intoContainer_ = true;

        if (controller->zoneReleased(bagZoneTop_) && !draggedLoot_ && m_NbSlot <= dragged_ && dragged_ != equipped_)
            intoHolster_ = true;
    }

    lootTarget_ = -1;
    if (!intoHolster_ && !intoContainer_ && target_ == -1 && looting_ && lootRight_) {
        for (i32 i = 0; i < lootCount_ && lootTarget_ == -1; i++) {
            if (!lootScreen_[size_t(i)].element->zoneReleased()) continue;

            lootTarget_ = i;
            dropAt_ = controller->touchScreen();
        }

        if (controller->zoneReleased(bagZoneTop_) && dragged_ < lootCount_) intoBag_ = true;
    }

    if (lootTarget_ != -1 && dragged_ != -1 && dragged_ == equipped_) lootTarget_ = -1;

    // The trash (+0x924) while shown (+0x920): anything but the equipped slot
    bool onTrash = false;
    if (target_ == -1 && trashZone_ < kZoneNone && controller->zoneReleased(trashZone_) && trashShown_)
        onTrash = dragged_ == -1 || dragged_ != equipped_;

    if (dragged_ == -1) return false;

    if (onTrash) {
        dropInTrash();
    } else if (target_ == -1) {
        return dropElsewhere();
    } else {
        dropOnSlot(asked);
    }

    // (LAB_101fe739)
    dragged_ = -1;
    dragEndTime_ = now();  // +0x9AC

    return true;
}

bool AppInventory::dropElsewhere() {
    // No slot under it: the dragged slot's quick slot cleared (0x101F9470); out of a holster
    // (+0x8D5), into the chest (+0x85D), from the loot onto the bag (+0x8D4); then onto a chest's
    // loot entry (+0x8D0), its put-in
    if (!draggedLoot_ && dragged_ != equipped_) {
        for (i32 i = 0; i < kHotkeyCount; i++) {
            if (hotkeys_[i] == dragged_) {
                hotkeyClear(dragged_);
                break;
            }
        }
    }

    bool cleared = false;  // (LAB_101fea9d: +0x854 -1)
    if (intoBag_) {
        // Taken when it fits (0x101F8620): added (0x101F3720), its instance (0x10249EC0(type, 1)),
        // the container's entry out (0x10178060) with what didn't fit put back (vt+0x54), the notice
        // 0x2A; the loot's selection (+0x868) the entry before it, the last column back by one
        AI_InteractiveObjectCallback* container = lootContainer();  // 0x101F6CA0

        if (!fits(draggedItem_.type, draggedItem_.count)) {
            notice(kNoticeRefused);
        } else {
            const i32 placed =
                add(draggedItem_.type, Gear::Mat4::identity(), draggedItem_.count, draggedItem_.countMax);
            if (inventory_) inventory_->itemInstance(draggedItem_.type, true);

            if (container) {
                container->remove(dragged_);
                if (placed < draggedItem_.count) container->add(draggedItem_.type, draggedItem_.count - placed);
                CoopLink::containerItemTaken(*container, draggedItem_.type, placed);  // ours (co-op, coop.md 12.53)
                notice(kNoticeTaken);
            }

            lootSelection_ = dragged_;
            if (lootCount_ / 2 == lootColumnLast_ && lootCount_ % 2 == 1) {
                lootColumnLast_--;
                if (0 < lootColumnFirst_) lootColumnFirst_--;
            }

            lootSelection_ = dragged_ - 1;
            if (lootSelection_ < 0) lootSelection_ = 0;
        }

        intoBag_ = false;
        cleared = true;
    } else if (intoHolster_) {
        // Out of a holster into the first free slot in use (a torch on, off: 0x100E2470(0)), the
        // notice 0x2A; none free, the notice 6. (m_NbHolster 0: never)
        i32 freeSlot = 0;
        while (freeSlot < m_NbSlot && slots_[size_t(freeSlot)].type != -1) freeSlot++;

        if (freeSlot < m_NbSlot) {
            slots_[size_t(freeSlot)] = entry(dragged_);

            if (slots_[size_t(freeSlot)].type == kItemTorchOn) {
                slots_[size_t(freeSlot)].type = kItemTorchOff;
                if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
            }

            entry(dragged_) = Slot{};
            notice(kNoticeTaken);
        } else {
            notice(kNoticeRefused);
        }

        intoHolster_ = false;
        cleared = true;
    } else if (intoContainer_) {
        // Into the chest (0x101F3960: not the equipped slot, the bat, a torch or the pistol): its
        // put-in (0x10177100); all placed, the slot and the dragged item cleared, the notice 0x2B;
        // else the slot's count and the dragged one's what's left, the notice 6 (nothing placed) or
        // 0x2B
        AI_InteractiveObjectCallback* container = lootContainer();
        const i32 itemType = draggedItem_.type;

        if (dragged_ == equipped_ || itemType == kItemBaseballBat || itemType == kItemTorchOn ||
            itemType == kItemTorchOff || itemType == kItemHandgun || !container) {
            notice(kNoticeRefused);
            cleared = true;
        } else {
            Slot& draggedSlot = slots_[size_t(dragged_)];
            bool placed = false;
            const i32 rest = container->putIn(draggedSlot.type, draggedSlot.count, draggedSlot.countMax, &placed);

            if (placed) {
                draggedSlot = Slot{};
                draggedItem_ = Slot{};
                dragged_ = -1;
                notice(kNoticePutIn);
                intoContainer_ = false;
            } else {
                notice(draggedSlot.count == rest ? kNoticeRefused : kNoticePutIn);
                draggedSlot.count = rest;
                draggedItem_.count = rest;
                intoContainer_ = false;
                cleared = true;
            }
        }
    }

    if (cleared) dragged_ = -1;

    // (LAB_101feaa7) Not onto a loot entry: the drop ended (+0x838, its time +0x83C)
    if (lootTarget_ == -1 || !looting_) {
        dropEnded_ = true;
        dropEndTime_ = now();
        return false;
    }

    // Onto a chest's loot entry from the slots: the put-in (0x101F8A30: not the bat, the pistol or a
    // torch; the weapon in hand's slot, the next melee weapon selected first, 0x100E6B20)
    // ([I] With nothing dragged any more the DLL reads before the slots; not done)
    AI_InteractiveObjectCallback* container = lootContainer();
    if (!draggedLoot_ && 0 <= dragged_ && container && container->lootType() == kLootTypeChest) {
        Slot& draggedSlot = slots_[size_t(dragged_)];
        const i32 itemType = draggedSlot.type;

        if (!(itemType < kItemAboveBaseballBat ? (itemType == kItemBaseballBat || itemType == kItemHandgun)
                                               : u32(itemType - kItemTorchOff) < 2)) {
            if (isWeapon(itemType) && dragged_ == equipped_ && player_ && player_->actor)
                player_->actor->selectNextMelee();

            bool placed = false;
            const i32 rest = container->putIn(draggedSlot.type, draggedSlot.count, draggedSlot.countMax, &placed);

            if (!placed) {
                draggedSlot.count = rest;
                draggedItem_.count = rest;
            } else {
                draggedSlot = Slot{};
                draggedItem_ = Slot{};
            }

            dragged_ = -1;
            notice(kNoticePutIn);
            intoContainer_ = false;
        }
    }

    // A press and a release less than 0.2 apart within 0.2 s of the press, on and not asked: the
    // loot entry selected (+0x868)
    if (distance(touchAt_, dropAt_) < kTapDistance && now() - pressTime_ < kTapSeconds && on_ &&
        !(manager_ && manager_->askedIs(type_))) {
        tapped_ = true;
        lootSelection_ = dragged_;
    }

    dragEnd();  // 0x101FA930
    if (!tapped_) notice(kNoticeRefused);
    dropEnded_ = false;
    dragged_ = -1;

    return true;
}

void AppInventory::dropOnSlot(bool asked) {
    // Onto slot target_ (+0x8CC)
    Slot& targetSlot = slots_[size_t(target_)];

    if (targetSlot.type == -1) {
        // An empty slot: the quick slots holding the dragged entry follow it, the notice 4 (0xF past
        // the 30 slots)
        for (i32 i = 0; i < kHotkeyCount; i++) {
            if (hotkeys_[i] == dragged_) hotkeys_[i] = target_;
        }

        notice(target_ < kHolsterIndexFirst ? kNoticeMoved : kNoticeHolsterMoved);

        if (!draggedLoot_) {
            // A torch on, out of a holster into the slots: off (0x100E2470(0))
            if (draggedItem_.type == kItemTorchOn && target_ < m_NbSlot && kLastSlot < dragged_) {
                if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
                draggedItem_.type = kItemTorchOff;
            }

            // Moved from the pressed slot (+0xEC)
            if (-1 < pressedSlot_) {
                targetSlot = draggedItem_;
                slots_[size_t(pressedSlot_)] = Slot{};
            }

            draggedItem_ = Slot{};
        } else {
            // From the loot: a quest item to the quest items' application (0x102AAF70, 0x10210870 with
            // its maximum; on, FIRe vt+0x84(2, +0x938, 1, 1): [I] an element nothing traced sets, not
            // sent), else into the slot; the loot entry emptied, the slot's type's instance
            // (0x10249EC0), the container's entry out (0x10178060)
            if (!questItem(draggedItem_.type)) {
                targetSlot = draggedItem_;
            } else if (manager_) {
                if (APPQuestItems* questItems = manager_->questItems())
                    questItems->add(draggedItem_.type, draggedItem_.countMax);
            }

            loot_[size_t(dragged_)] = Slot{};
            if (inventory_) inventory_->itemInstance(targetSlot.type, true);
            if (AI_InteractiveObjectCallback* container = lootContainer()) {
                container->remove(dragged_);
                CoopLink::containerItemTaken(*container, draggedItem_.type,
                                             draggedItem_.count);  // ours (co-op, coop.md 12.53)
            }
        }

        if (dragged_ == equipped_) {
            equipped_ = target_;
            currentSlot_ = target_;
        }

        return;
    }

    i32 noticeId = kNoticeRefused;
    if (draggedLoot_) {
        // From the loot onto a stack of it (or its weapon): what fits (0x101F3EA0), the notice 5
        if (goesOnto(draggedItem_.type, targetSlot.type)) {
            stackOnto(draggedItem_, targetSlot);
            noticeId = kNoticeStacked;
        }

        notice(noticeId);
        lastDropped_ = dragged_;  // +0x9A8

        return;
    }

    bool selecting = target_ == dragged_;
    if (!selecting && target_ == equipped_ &&
        !(kAmmunitionRangeBase < slots_[size_t(dragged_)].type && slots_[size_t(dragged_)].type < kAmmunitionEnd))
        selecting = true;  // onto the weapon in hand: only ammunition (0x101F85D0)

    if (!selecting && dragged_ != equipped_) {
        if (draggedItem_.type == kItemTorchOn && target_ < m_NbSlot && kLastSlot < dragged_) {
            if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
            draggedItem_.type = kItemTorchOff;
        }

        if (!goesOnto(draggedItem_.type, targetSlot.type)) {
            if (dragged_ != equipped_ && target_ != equipped_) {
                // A swap: the items and the quick slots exchanged (a torch on brought back, off)
                slots_[size_t(dragged_)] = targetSlot;
                targetSlot = draggedItem_;
                draggedItem_ = Slot{};

                if (slots_[size_t(dragged_)].type == kItemTorchOn) {
                    if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
                    slots_[size_t(dragged_)].type = kItemTorchOff;
                }

                for (i32 i = 0; i < kHotkeyCount; i++) {
                    if (hotkeys_[i] == target_)
                        hotkeys_[i] = dragged_;
                    else if (hotkeys_[i] == dragged_)
                        hotkeys_[i] = target_;
                }

                noticeId = kNoticeMoved;
            }
        } else {
            // Onto a stack of it, or ammunition onto its weapon: back into its slot (0x101F8AF0), then
            // what fits moved (0x101F3EA0)
            slots_[size_t(dragged_)] = draggedItem_;
            draggedItem_ = Slot{};
            stackOnto(slots_[size_t(dragged_)], targetSlot);
            noticeId = kNoticeStacked;
        }

        notice(noticeId);
        lastDropped_ = dragged_;

        return;
    }

    // Onto itself (or not ammunition onto the weapon in hand, or the weapon in hand dragged): a press
    // and a release less than 0.2 apart within 0.2 s of the press, on and not asked (0x101F8A10),
    // select it (+0x878); else the notice 6
    if (distance(touchAt_, dropAt_) < kTapDistance && now() - pressTime_ < kTapSeconds && on_ && !asked) {
        tapped_ = true;
        selection_ = dragged_;
    }

    if (!tapped_) notice(kNoticeRefused);
    lastDropped_ = dragged_;
}

void AppInventory::stackOnto(Slot& from, Slot& onto) {
    // 0x101F3EA0
    const i32 type = from.type;
    const i32 ontoType = onto.type;

    if (!ammoOnto(type, ontoType)) {
        // The same type: as much as there's room for (0x101F3810, 0x101F9580); from the loot, the
        // type's instance and the container's entry lessened (0x101F9550) or out
        if (type != ontoType) return;

        const i32 room = onto.countMax - onto.count;
        if (room <= 0) return;

        AI_InteractiveObjectCallback* container = draggedLoot_ ? lootContainer() : nullptr;
        if (room < from.count) {
            onto.count = std::min(onto.count + room, onto.countMax);
            consume(from, room);

            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (container) container->countTake(dragged_, room);
            }
        } else {
            onto.count = std::min(onto.count + from.count, onto.countMax);
            from = Slot{};

            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (container) container->remove(dragged_);
            }
        }

        return;
    }

    // Ammunition onto its weapon's slot (its clip's rounds): as much as there's room for
    if (!isWeapon(ontoType)) return;

    const i32 room = onto.countMax - onto.count;
    const i32 had = from.count;
    if (0 < room) {
        AI_InteractiveObjectCallback* container = draggedLoot_ ? lootContainer() : nullptr;
        if (room < had) {
            onto.count = std::min(onto.count + room, onto.countMax);
            from.count = std::max(from.count - room, 0);
            if (from.count == 0) from = Slot{};

            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (container) container->countTake(dragged_, room);
            }
        } else {
            onto.count = std::min(onto.count + had, onto.countMax);
            from = Slot{};

            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (container) container->remove(dragged_);
            }
        }
    }

    // None of the ammunition left (0x101F6E30): its instance forgotten (0x1024A6C0); the weapon's
    // instance's entity (0x1024A360, its pickup's 0x100D9000 -> 0x10169600 -> 0x100D9140) loaded with
    // the lesser of the two (MTH_IntMin, 0x10051000)
    if (countOf(type) == 0 && inventory_) inventory_->forget(type);
    if (!inventory_) return;

    const i32 index = inventory_->indexOf(ontoType);
    if (index == -1) return;

    if (Weapon_Entity* weapon = inventory_->weaponOf(index)) weapon->roundsAdd(std::min(had, room));
}

void AppInventory::dropInTrash() {
    // Onto the trash. Not looting: unless the pressed slot is the equipped one or the item may not go
    // (0x101F8A80), the playable actor's 0x100DEA90(the dragged type, its count, −1) (its pickup put
    // on the ground, docs/gameplay/inventory.md 7.3), its instance forgotten when none is left
    // (counted before the slot empties, as the DLL), the slot emptied, the notice 2; else the drag
    // ended (0x101FA930) and the notice 6. Looting: the same without the tests, or from the loot the
    // pickup put down too and the container's entry out (0x10178060)
    const i32 type = draggedItem_.type;
    PlayableActor* actor = player_ ? player_->actor : nullptr;

    if (!looting_) {
        if ((pressedSlot_ == -1 || pressedSlot_ != equipped_) && !trashRefused(type)) {
            if (actor) actor->itemDrop(type, draggedItem_.count, -1);
            if (countOf(type) < 1 && inventory_) inventory_->forget(slots_[size_t(dragged_)].type);
            slots_[size_t(dragged_)] = Slot{};
            notice(kNoticeTrashed);

            return;
        }

        dragEnd();
        notice(kNoticeRefused);

        return;
    }

    if (!draggedLoot_) {
        if (actor) actor->itemDrop(type, draggedItem_.count, -1);
        if (countOf(type) < 1 && inventory_) inventory_->forget(slots_[size_t(dragged_)].type);
        slots_[size_t(dragged_)] = Slot{};
        notice(kNoticeTrashed);

        return;
    }

    if (AI_InteractiveObjectCallback* container = lootContainer()) {  // 0x101F6CA0
        if (actor) actor->itemDrop(type, draggedItem_.count, -1);
        container->remove(dragged_);
        notice(kNoticeTrashed);
    }
}

void AppInventory::scrollDrag(bool ended) {
    // 0x101FD700's end (on or asked): the scroll bar. Its ratio the loot's (+0x97C) looting with 15
    // entries or more on its side (or 15 slots or more on the slots' side), the slots' (+0x978) past
    // 14 slots on their side; none: the scroll bar hidden, no offset (+0x984)
    PlayerManager* controller = controller_;
    const bool lootSide = looting_ && lootRight_;
    f32* ratio = nullptr;
    bool lootRatio = false;

    if (looting_ &&
        ((!lootRight_ && kEntriesWithScroll <= m_NbSlot) || (lootRight_ && kEntriesWithScroll <= lootCount_))) {
        lootRatio = true;
        ratio = &lootScrollRatio_;
    }

    if (!lootSide && kSlotsWithoutScroll < m_NbSlot) {
        ratio = &scrollRatio_;
    } else if (!lootRatio) {
        if (scrollbar_) scrollbar_->visibleSet(false);  // (0x10098A80(0) inline)
        xOffset_ = 0;
        scrolling_ = true;
        return;
    }

    // The span: half the entries (rounded up) a drag size (+0x9E4), less 40; 16 slots + 38.08, 20
    // + 27.2; the loot's + 2.72 x the even part of 30 less its entries
    const i32 entryCount = lootSide ? lootCount_ : m_NbSlot;
    f32 span = f32(entryCount / 2) * dragSize_ + ((entryCount % 2 == 1) ? dragSize_ : 0.0f) - kSpanMargin;

    if (!lootSide) {
        if (entryCount == kMediumBackpackSlots) span += kSpanMediumBackpack;
        if (entryCount == kBigBackpackSlots) span += kSpanBigBackpack;
    } else if (kSlotsWithoutScroll < entryCount && entryCount < kLootSpanLimit) {
        span += f32((kLootSpanLimit - entryCount) & ~1) * kSpanLootStep;
    }

    if ((controller->touchFlags() & (kTouchHeld | kTouchReleased)) || controller->zonePressed(screenZone_)) {
        // The thumb pressed (from 273 + the ratio x 384.52 for 95, between y 331 and 368 of the
        // GamePad's 854 x 480): grabbed on its side (+0x9A0 the loot's, +0x9A1 the slots'), its time
        // (+0x9B4), the speeds 0
        const f32 thumbLeft = *ratio * kScrollSpan + kThumbLeftBase;
        const Gear::Vec3 start = controller->touchScreenStart();  // 0x10196D90
        const f32 startX = start.x * kScreenWidth;
        const f32 startY = start.y * kScreenHeight;

        if (controller->zonePressed(screenZone_) && kThumbTop < startY && startY < kThumbBottom && thumbLeft < startX &&
            startX < thumbLeft + kThumbWidth) {
            scrollGrabTime_ = now();
            scrollGrab_[0] = lootSide;
            scrollGrab_[1] = !lootSide;
            scrollSpeed_[0] = scrollSpeed_[1] = 0;
            scrolling_ = true;
        }

        if (dragged_ != -1 || ended) scrollSpeed_[0] = scrollSpeed_[1] = 0;

        if (scrollGrab_[0] || scrollGrab_[1]) {
            // Grabbed: the ratio the press's base (+0x980) plus the move along x over 384.52, 0..1
            lastAt_ = controller->touchScreenLast();

            if (controller->zonePressed(screenZone_)) {
                scrollBase_ = *ratio;
            } else {
                const f32 moved = (lastAt_.x * kScreenWidth - touchAt_.x * kScreenWidth) / kScrollSpan + scrollBase_;
                *ratio = std::max(std::min(moved, 1.0f), 0.0f);  // MTH_FloatMin, MTH_FloatMax
            }
        }

        if (controller->touchFlags() & kTouchReleased) {
            // Released: the move's speed (+0x9BC the slots', +0x9C0 the loot's from +0x9B8: [I] what
            // reads them isn't traced), not grabbed
            const Gear::Vec3 touchStart = controller->touchScreenStart();
            const Gear::Vec3 touchLast = controller->touchScreenLast();

            if (scrollGrab_[1])
                scrollSpeed_[0] = (touchLast.x - touchStart.x) / (now() - scrollGrabTime_) * -1.0f;
            else if (scrollGrab_[0])
                scrollSpeed_[1] = (touchLast.x - touchStart.x) / (now() - scrollLootTime_) * -1.0f;

            scrollGrab_[0] = scrollGrab_[1] = false;
        }
    }

    // (LAB_101ff5b9) The scroll bar shown at the ratio's frame (1..100), the entries' offset
    if (scrollbar_) {
        scrollbar_->visibleSet(true);  // (0x10098A80(1) inline)

        const i32 frame = i32(*ratio * kScrollFrameSpan + 1.0f);
        if (scrollbar_->frame() != frame || (scrollbar_->flags() & HudElement::kFlagFramePlays)) {
            scrollbar_->frameSet(frame);
            scrollbar_->flagsSet((scrollbar_->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
        }
    }

    scrolling_ = true;
    xOffset_ = (span - kScrollEnd) * *ratio / kScrollStage;
}

// rabbids::AppInventory's key guide (vt+0x64, 0x101FD160): the icons under the backpack's screen
// (E Equip, R Drop, Q Close, the carousel's C and V) by the selected item, and the
// quick slots' helper (HUD_COMMANDER's displayQuickslotsEvent). docs/gameplay/inventory.md 9.4,
// The key guide.
namespace {

void quickslotsShow(const char* show, const std::string& title, bool full) {
    // HUD_COMMANDER's displayQuickslotsEvent on FIRe's player 2: "0" alone, or the shown flag, the
    // menu bank's file 5 entry 0xE2 and the four quick slots' glyph codes (24 twice, 25, 35, 36)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    if (!full) {
        const char* argv[1] = {show};
        fire->eventCall(2, "displayQuickslotsEvent", 1, argv);
        return;
    }

    const char* argv[7] = {show, title.c_str(), "24", "24", "25", "35", "36"};
    fire->eventCall(2, "displayQuickslotsEvent", 7, argv);
}

}  // namespace

void AppInventory::iconsUpdate() {
    // 0x101FD160
    if (!on_) return;

    iconsClear();  // 0x101CE310

    if (looting_ && lootRight_) {
        // The loot's side: E takes the selected entry (action 3) when there's room for it: an empty
        // slot, or with none a stack of the type below its maximum (+0x148 below +0x14C), or a quest
        // item, letter or map piece (they go elsewhere); quick slots hidden; T switches the side
        // (action 9)
        i32 take = kKeyActionNone;
        const i32 type = loot_[size_t(lootSelection_)].type;  // +0x490 + 0x1C × +0x868

        if (type != -1) {
            if (emptySlots_ < 1) {  // +0x138
                for (i32 i = 0; i < m_NbSlot; i++) {
                    if (slots_[size_t(i)].count < slots_[size_t(i)].countMax && slots_[size_t(i)].type == type) {
                        take = kKeyActionTake;
                        break;
                    }
                }

                if (questItem(type) || letterOrMap(type)) take = kKeyActionTake;
            } else {
                take = kKeyActionTake;
            }
        }

        iconSet(kIconSlotMain, take);
        quickslotsShow("0", "", false);
        iconSet(kIconSlotSide, kKeyActionSwitchSide);
    } else {
        const i32 type = slots_[size_t(selection_)].type;  // +0x144 + 0x1C × +0x878
        const bool held = type != -1;

        // The bat (6), the pistol (1) and the torches (0x1F6, 0x1F7): never dropped nor put in (R's
        // refusal, 0x101FA990)
        const bool fixed =
            type == kItemBaseballBat || type == kItemHandgun || type == kItemTorchOff || type == kItemTorchOn;
        const bool weapon = isWeapon(type);
        const bool heals = medicine(type);
        i32 first = kKeyActionNone;

        if (!looting_) {
            // E: a medicine below full health (6, "Use"), else a weapon (8, "Equip")
            const PlayableActor* actor = player_ ? player_->actor : nullptr;
            const f32 health = actor ? actor->healthOf(false) : 0.0f;  // 0x10255200(0)
            const f32 maxHealth = actor ? actor->maxHealth() : 0.0f;  // 0x10255240(0)

            if (heals && health != maxHealth)
                first = kKeyActionUse;
            else if (weapon)
                first = kKeyActionEquip;
        } else {
            // Looting a chest (0x101F89A0) from the slots' side: E puts the held item in (7) when the
            // chest has room (its entries below its slots, +0x134 / +0x130) or a stack of the type
            // below its maximum
            const AI_InteractiveObjectCallback* container = lootContainer();

            if (container && container->lootType() == kLootTypeChest && held && !fixed) {
                if (lootEntries_ < lootCount_) {
                    first = kKeyActionPutIn;
                } else {
                    for (i32 i = 0; i < lootCount_ && i < i32(loot_.size()); i++) {
                        if (loot_[size_t(i)].count < loot_[size_t(i)].countMax && loot_[size_t(i)].type == type) {
                            first = kKeyActionPutIn;
                            break;
                        }
                    }
                }
            }
        }

        iconSet(kIconSlotMain, first);

        // (The keyboard input's key slot of action 0xB and its name, 0x10001460 / 0x10001780: read,
        // not used)
        const PlayerManager* playerManager = PlayerManager::instance();
        StringStruct title;
        title.owner = playerManager ? playerManager->localizationMenuBank() : 0;
        title.txtRank = kMenuBankFileKeys;
        title.txdRank = kQuickslotsTitleEntry;
        title.subRank = 0;
        quickslotsShow(weapon || heals ? "1" : "0", title.text(), true);  // (0x101CECC0(0xE2))

        // R, the drop (5), for a held slot that isn't fixed nor the equipped one (+0x8EC)
        iconSet(kIconSlotDrop, held && !fixed && equipped_ != selection_ ? kKeyActionDrop : kKeyActionNone);

        if (!looting_) {
            iconSet(kIconSlotCarouselC, kKeyGuideActionCarouselC);
            iconSet(kIconSlotCarouselV, kKeyGuideActionCarouselV);
        } else {
            iconSet(kIconSlotSide, kKeyActionSwitchSideSlots);
        }
    }

    iconSet(kIconSlotClose, kKeyGuideActionClose);  // Q, "Close"
    iconsShow(true);
}

}  // namespace Rabbids
