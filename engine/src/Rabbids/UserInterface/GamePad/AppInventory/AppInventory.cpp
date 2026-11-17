#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"

#include <algorithm>

#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/APPNotebook.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"

// rabbids::AppInventory, the GamePad's backpack screen and its inventory model (the DRC manager's application 12,
// vtables 0x1033C6A8 / 0x1033C754). This file holds the model's counts and searches (the slots, the holsters, the
// hotkeys, the ammunition and the quest items), the application's reset, update and on/off (vt+0x14, vt+0x1C,
// vt+0x70), the script methods the level scripts call (0x101FFF00), the load from the save (0x101F9610), the naked
// state (0x101F6480) and the removal and take of items (0x101F94C0, 0x101F4450, the throwables' replacement).
// Was: app_inventory.h, app_inventory.cpp, app_inventory_methods.cpp, app_inventory_load.cpp,
// app_inventory_naked.cpp, app_inventory_remove.cpp, app_inventory_throwables.cpp.
// Specified by docs/gameplay/inventory.md (2.2, 3.2, 4, 5, 13); the screen, the keys, the drag and the icons are in
// the other files of this folder.

namespace Rabbids {

// rabbids::AppInventory: the reset, and what the inventory reads and counts of the slots
// (docs/gameplay/inventory.md 2.2, 4, 5). The game flags' bit 6 (the versus modes) is taken as 0,
// the campaign's, everywhere (docs/deviations.md T18).
namespace {

// The item types (m_ItemType) that this file tests: docs/gameplay/inventory.md 2.1 "Item types" names them
// (0x100E0630, 0x101F8530). A weapon's type is 0..0x55 and 0x12E / 0x12F.
constexpr i32 kItemHandgun = 1;                  // the Browning
constexpr i32 kItemBaseballBat = 6;              // the cricket bat
constexpr i32 kItemNailedBat = 0x15;             // the nailed bat (a melee weapon)
constexpr i32 kItemShovel = 0x16;                // the shovel (a melee weapon)
constexpr i32 kItemBeforeFirstThrowable = 0x4F;  // the shot's hotkey test takes the types 0x50..0x55, 0x12E, 0x12F
constexpr i32 kItemGrenade = 0x51;               // a throwable, counted per stack
constexpr i32 kItemMolotov = 0x52;               // a throwable, counted per stack
constexpr i32 kItemFlare = 0x55;                 // a throwable, counted per stack
constexpr i32 kItemWeaponEnd = 0x56;             // one past the last weapon type of 0x100E0630's range (0x55)
constexpr i32 kItemWeaponSearchEnd = 0x57;       // one past the searches' own range (0..0x56)
constexpr i32 kItemWeaponNoPrefab = 0x12E;       // a weapon type without a prefab (302)
constexpr i32 kItemMineTrap = 0x12F;             // a weapon type, a throwable per stack (303)
constexpr i32 kItemTurretAmmunition = 110;       // the mounted gun's ammunition (0x101F4350)
constexpr i32 kItemTorchOff = 0x1F6;             // 502: the torch off, its count the battery
constexpr i32 kItemTorchOn = 0x1F7;              // 503: the torch on, its count the battery
constexpr i32 kItemAutoInjector = 0x1FB;         // 507: a quest item taken by count (0x10210A60)
constexpr i32 kItemBadge = 0x20B;                // 523: the badge (the tutorial of slot 4)
constexpr i32 kItemLittleBackpack = 0x214;       // 532: a backpack of m_NbSlotLittleBackpack slots
constexpr i32 kItemMediumBackpack = 0x215;       // 533: m_NbSlotMediumBackpack slots
constexpr i32 kItemBigBackpack = 0x216;          // 534: m_NbSlotBigBackpack slots
constexpr i32 kItemLetterOfDee = 0x218;          // 0x101F84F0: a letter of Dee
constexpr i32 kItemMapPieceFirst = 0x259;        // 0x101F84F0: the map pieces are 0x259..0x266
constexpr i32 kItemMapPieceLast = 0x266;
constexpr i32 kItemDeeLetterFirst = 0x260;       // 0x101F6E30: the letters of Dee are 0x260..0x266
constexpr u32 kItemDeeLetterCount = 7;
constexpr i32 kItemMedicineFirst = 0xC9;         // 0x101F8960: the medicines, 0xC9..0xD0
constexpr i32 kItemMedicineLast = 0xD0;
constexpr i32 kItemMedicineProbaFirst = 0xD3;    // and 0xD3..0xD5, whose heal is m_Pickable_HealProba
constexpr i32 kItemMedicineProbaLast = 0xD5;

// The ammunition types: 101..110 for the backpack-aware count (0x101F6CD0), 100..111 over every slot (0x101F68B0),
// 100..110 where the load clamps a pickup's count (0x101F9610)
constexpr i32 kAmmunitionFirst = 0x65;
constexpr u32 kAmmunitionCount = 10;
constexpr i32 kAmmunitionSpanFirst = 100;
constexpr u32 kAmmunitionTotalCount = 0xC;
constexpr u32 kAmmunitionLoadCount = 0xB;
constexpr u32 kWeaponRoundsCount = 0x55;    // 0x101F6DD0: the weapon types 1..0x55

// The inventory's counts and limits
constexpr i32 kSlotsWithoutBackpack = 12;  // the first slots that work without a backpack (0x101F6CD0, 0x101FF6A0)
constexpr i32 kHotkeyCount = 4;            // the four quick slots
constexpr i32 kStackLimit = 9999;          // 0x101F6710: a stack below this takes more
constexpr i32 kTorchBatteryMax = 99;       // 0x101F9610: the torch's countMax, and its count at most
constexpr u32 kHotkeyBitWidth = 5;         // the save's hotkey word: four hotkeys of 5 bits
constexpr i32 kHotkeyBitsNone = 0x1F;      // 31: no slot
constexpr u32 kZoneNone = 0x80;            // a touch zone not made (the reset's value)
constexpr f32 kPulseTarget = 1.2f;         // the drop targets' pulse toward (+0x960, +0x968)

// The DRC manager, the player and the script's stock
constexpr i32 kApplicationNotebook = 25;         // the notebook's application type (0x102AABF0)
constexpr i32 kTutorialSlotInventory = 1;        // the DRC manager's tutorial slot of the inventory (TV tutorial 11)
constexpr i32 kTutorialSlotBadge = 4;            // and of the badge (TV tutorial 14, +0x6D4)
constexpr i32 kTutorialStateActive = 2;          // a tutorial made active
constexpr i32 kTutorialStateNext = 4;            // an active tutorial goes on to this
constexpr u32 kTouchFlagTouching = 0x10;         // the controller's touch flags (+0xA0's +0x33A8): the touch held
constexpr i64 kWeaponBusySignalList = 0x177C;    // the puppet's signal list that stops a weapon switch (6012)
constexpr u32 kWeaponFlagInventoryOpen = 2;      // the actor's weapon flag set while the screen is on
constexpr i32 kWeaponSwitchTakeOut = 2;          // behaviour 0x25's mode 2: take the type out
constexpr size_t kNakedLootObjectOffset = 0x28;  // [I] the loot object in the raw stock of Exec_InventorySetNaked

bool melee(i32 type) { return type == kItemBaseballBat || type == kItemShovel || type == kItemNailedBat; }

// 0x100E0630's range: 0..0x55, 0x12E, 0x12F; the searches' own tests use 0..0x56
bool weaponSlot(i32 type) {
    return (-1 < type && type < kItemWeaponSearchEnd) || type == kItemWeaponNoPrefab || type == kItemMineTrap;
}

// 0x100E0630's range, which the first weapon slot's search, the load and the naked state test
bool weaponType(i32 type) {
    return (-1 < type && type < kItemWeaponEnd) || type == kItemWeaponNoPrefab || type == kItemMineTrap;
}

// 0x101F8960: the medicines (0xC9..0xD0, 0xD3..0xD5)
bool medicine(i32 type) {
    return (kItemMedicineFirst <= type && type <= kItemMedicineLast) ||
           (kItemMedicineProbaFirst <= type && type <= kItemMedicineProbaLast);
}

}  // namespace

AppInventory::AppInventory(const reflx::View& values) : DRCApplication(values) {
    // The registration's backpack sizes (m_NbSlotLittleBackpack +0xE0 14, Medium +0xE4 16, Big +0xE8
    // 20: 0x101F9E80 reads them). (m_NbSlot and m_NbHolster are reflected too, 0 in the data, and the
    // reset overwrites them; the touch fields are the GamePad's)
    m_NbSlotLittleBackpack[0] = values.i32Field("m_NbSlotLittleBackpack").value_or(0);
    m_NbSlotLittleBackpack[1] = values.i32Field("m_NbSlotMediumBackpack").value_or(0);
    m_NbSlotLittleBackpack[2] = values.i32Field("m_NbSlotBigBackpack").value_or(0);
    m_OasisEmptySlot = values.i32Field("m_OasisEmptySlot").value_or(0);  // (+0x128)

    // m_OasisItemInfos (+0x11C): the items' texts for the screen's information (84 in the data)
    for (size_t i = 0, count = values.arraySize("m_OasisItemInfos"); i < count; i++) {
        const reflx::View info = values.element("m_OasisItemInfos", i);
        oasis_.push_back({info.i32Field("m_Item").value_or(-1), info.i32Field("m_Title").value_or(-1),
                          info.i32Field("m_Description").value_or(-1)});
    }
}

void AppInventory::init() {
    // 0x101FF8C0 (the screen's fields aside): +0x90C 0, +0x8EC −1, nbSlot 30, nbHolster 0, the 30
    // slots and 32 holsters emptied, the hotkeys −1, +0x8F0 / +0x8F4 −1, +0x8F8 1, +0x138 −1, not
    // naked; the touch's: the zones none without being freed (+0x82C, +0x924, +0x9D4, +0x9D8, and
    // the slots' and loot entries' bag items' through 0x101262A0), not made (+0x96C, +0x96D), the
    // scroll bar not grabbed (+0x9A0), the drag's source none (+0x840)
    inventory_ = nullptr;
    equipped_ = -1;
    m_NbSlot = kSlots;
    m_NbHolster = 0;

    for (Slot& slot : slots_) slot = Slot{};

    for (Slot& holster : holsters_) holster = Slot{};

    for (Slot& lootEntry : loot_) lootEntry = Slot{};  // (+0x490: the holsters' place)

    for (SlotScreen& screen : slotScreen_) {
        screen.sounded = false;
        if (screen.element) screen.element->reset();  // 0x101262A0
    }

    for (SlotScreen& screen : lootScreen_) {
        screen.sounded = false;
        if (screen.element) screen.element->reset();
    }

    draggedItem_ = Slot{};  // (+0x810)
    if (drag_) drag_->reset();  // (+0x824)
    stack_ = -1;  // (+0x8E8: the constructor's 0x101F2C60, param_1[0x23A])
    currentType_ = -1;
    currentSlot_ = -1;
    forward_ = true;
    naked_ = false;
    on_ = false;  // (+0xA4)
    ready_ = false;  // (+0x910)
    emptySlots_ = -1;  // (+0x138)
    for (i32 i = 0; i < kHotkeyCount; i++) {
        hotkeys_[i] = hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;
    }

    quickBlink_ = -1;  // (+0x8C4)
    screenZoneMade_ = slotZonesMade_ = false;  // (+0x96C, +0x96D)
    trashZone_ = screenZone_ = bagZoneTop_ = bagZoneBottom_ = kZoneNone;

    // The drop targets' pulses (+0x95C 1, +0x960 1.2, +0x964 1, +0x968 1.2)
    bagPulse_ = chestPulse_ = 1.0f;
    bagPulseTarget_ = chestPulseTarget_ = kPulseTarget;
    scrollGrab_[0] = scrollGrab_[1] = false;  // (+0x9A0)
    dragSource_.type = -1;  // (+0x840)
    scrollRatio_ = lootScrollRatio_ = 0;  // (+0x978, +0x97C)
}

void AppInventory::update(f32 dt) {
    // 0x101FFB30
    if (!ready_) {
        ready_ = ready();
        if (!ready_) return;
    }

    iconsUpdate();  // vt+0x64 (0x101FD160)
    if (!inventory_ && player_ && player_->actor) inventory_ = player_->actor->inventory();
    tutorialStates();
    screenLayout(dt);  // 0x101FCC40
    if (controller_) {
        drag();  // 0x101FD700
        screenKeys();  // 0x101FA990
        if (scrollbar_) scrollbar_->update(g_AIFunctionTable->TIME_GetDT());
    }

    lootList();  // 0x101FD4B0
    touchZones();  // 0x101F39A0
    screenUpdate(dt);  // 0x101F4790
    letterTimer_ = std::max(letterTimer_ - dt, 0.0f);

    // 0x101FF6A0: without a backpack, medicines in the first twelve slots are used automatically.
    if (naked_) {
        for (i32 i = 0; i < kSlotsWithoutBackpack; ++i) {
            const i32 type = slots_[size_t(i)].type;
            if (medicine(type)) use(i, false);
        }
    }
}

void AppInventory::tutorialStates() {
    // 0x101FFB30's tutorial part (before the layout): the DRC manager's GamePad tutorials of the
    // inventory (slot 1, TV tutorial 11) and of the badge (slot 4, TV tutorial 14, +0x6D4)
    if (!manager_) return;
    DRCManager& drcManager = *manager_;
    const bool touching = controller_ && (controller_->touchFlags() & kTouchFlagTouching) != 0;  // +0xA0's +0x33A8
    bool skip = false;

    if (on_) {
        if (!drcManager.requestPending()) {  // 0x102ABF40
            if (!looting_) {
                // Open and not looting: the inventory's own tutorial active (2) unless shown or active
                if (!drcManager.tutorialShown(kTutorialSlotInventory) &&
                    !drcManager.tutorialActive(kTutorialSlotInventory)) {
                    drcManager.tutorialStateSet(kTutorialSlotInventory, kTutorialStateActive);
                }
            } else if (!drcManager.tutorialShown(kTutorialSlotBadge) &&
                       !drcManager.tutorialActive(kTutorialSlotBadge) && loot_[0].type == kItemBadge && !touching &&
                       lootRight_) {
                // Looting a container whose first entry is the badge (523), on the loot's side
                drcManager.tutorialStateSet(kTutorialSlotBadge, kTutorialStateActive);
            }
        }

        skip = !drcManager.requestPending();
    }

    if (!skip) {
        // Closed or a request pending: an active tutorial goes on to 4
        if (drcManager.tutorialActive(kTutorialSlotInventory)) {
            drcManager.tutorialStateSet(kTutorialSlotInventory, kTutorialStateNext);
        }

        if (drcManager.tutorialActive(kTutorialSlotBadge)) {
            drcManager.tutorialStateSet(kTutorialSlotBadge, kTutorialStateNext);
        }
    }

    // (LAB_101ffc97) Not on the loot's side, or the touch held: the badge's goes on to 4
    if (!lootRight_ || touching) {
        if (drcManager.tutorialActive(kTutorialSlotBadge)) {
            drcManager.tutorialStateSet(kTutorialSlotBadge, kTutorialStateNext);
        }
    }
}

bool AppInventory::ready() {
    // 0x101F7F80
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->puppet() || !actor->inventory()) return false;  // (+0xBC's vt+0x94(0))
    Hud* hud = gameHud();
    if (!hud) return false;

    // (0x102DB5C0: the first game player of state 1 with an actor, unused)
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    inventory_ = actor->inventory();

    return screenElementsMake();
}

void AppInventory::activeSet(bool on) {
    // 0x101F9ED0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!player_) {
        PlayerManager* playerManager = PlayerManager::instance();
        player_ = playerManager ? playerManager->slot(0) : nullptr;
        controller_ = player_ ? player_->controller : nullptr;
    }

    const bool changed = on_ != on;  // +0x974
    if (manager_) manager_->eventSet(on ? DRCManager::kInventoryEntering : DRCManager::kInventoryExiting);
    if (on && manager_) manager_->elementsShow(this);  // 0x102AF880
    on_ = on;
    if (!changed || !player_ || !player_->actor) return;
    PlayableActor* actor = player_->actor;
    if (!on) {
        if (equipped_ == -1 || slots_[size_t(equipped_)].type == -1) {
            if (actor->puppet() && !actor->puppet()->signalNow(kWeaponBusySignalList)) {
                BehaviourHandle handle;
                actor->startResumable(handle, std::make_unique<BehaviourWeaponSwitch>());  // 0x100D8920, 0x10253DA0
            }
        }

        // 0x101F9ED0 clears the looting here and nothing else: a screen that goes off while it is looting (a
        // zombie's attack slot, 0x101FD4B0 -> 0x102ACC70(0, 0)) never closes its container, so the exit callback
        // never starts and the player's use (behaviour 0x34) waits for it. ZD_LOOT_STALL_GUARD closes it now, as
        // 0x101FA320(0) does with the application on (docs/gameplay/loot.md 10)
        if (looting_ && lootRef_) {
            loot_trace::line("inventory goes off while looting: %s",
                             lootStallGuard()
                                 ? "ZD_LOOT_STALL_GUARD closes the container"
                                 : "the container stays "
                                   "open, the player's use waits for a close nobody makes (known bug 257)");
            if (lootStallGuard()) lootEndAs(true);
        }

        looting_ = false;
        actor->weaponFlagsClear(kWeaponFlagInventoryOpen);
    } else {
        actor->weaponFlagsSet(kWeaponFlagInventoryOpen);
    }
}

void AppInventory::slotsInUseSet(i32 type) {
    // 0x101F9E80
    if (type == kItemLittleBackpack) {
        m_NbSlot = m_NbSlotLittleBackpack[0];
    } else if (type == kItemMediumBackpack) {
        m_NbSlot = m_NbSlotLittleBackpack[1];
    } else if (type == kItemBigBackpack) {
        m_NbSlot = m_NbSlotLittleBackpack[2];
    }
}

bool AppInventory::backpack() {
    // 0x102AC010: the game flags' bit 6 ([I] 0), or the DRC manager's +0x6D9
    const DRCManager* drcManager = DRCManager::instance();
    return drcManager && drcManager->hasBackpack();
}

i32 AppInventory::ammunition(i32 type) const {
    // 0x101F6CD0
    if (u32(type - kAmmunitionFirst) >= kAmmunitionCount) return -1;
    i32 total = 0;
    if (!naked_ && backpack()) {
        for (i32 i = 0; i < m_NbSlot; i++) {
            if (slots_[size_t(i)].type == type) total += slots_[size_t(i)].count;
        }

        for (i32 i = 0; i < m_NbHolster; i++) {
            if (holsters_[size_t(i)].type == type) total += holsters_[size_t(i)].count;
        }

        return total;
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < kSlotsWithoutBackpack; i++) {
            if (slots_[size_t(i)].type == type) total += slots_[size_t(i)].count;
        }

        return total;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) total += holsters_[size_t(i)].count;
    }

    return total;
}

i32 AppInventory::ammunitionTotal(i32 type) const {
    // 0x101F68B0
    if (u32(type - kAmmunitionSpanFirst) >= kAmmunitionTotalCount) return 0;
    i32 total = 0;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == type) total += slots_[size_t(i)].count;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) total += holsters_[size_t(i)].count;
    }

    return total;
}

i32 AppInventory::weaponRounds(i32 type) const {
    // 0x101F6DD0
    if (u32(type - 1) >= kWeaponRoundsCount) return -1;
    i32 total = 0;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == type) total += slots_[size_t(i)].count;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) total += holsters_[size_t(i)].count;
    }

    return total;
}

bool AppInventory::holds(i32 type) const {
    // 0x101F7B80
    if (type == -1) return false;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == type) return true;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) return true;
    }

    return false;
}

void AppInventory::capacityRefresh(i32 type) {
    // 0x101FF700: the template's pickup's weapon's capacity ([I] its instance isn't made: read off
    // the model with the game player's perks, Inventory::templatePickable, T71 (3))
    i32 capacity = -1;
    bool weapon = false;
    if (!inventory_ || !inventory_->templatePickable(type, nullptr, nullptr, &weapon, &capacity) || !weapon) return;
    if (capacity < 0) return;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == type) slots_[size_t(i)].countMax = capacity;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) holsters_[size_t(i)].countMax = capacity;
    }
}

i32 AppInventory::countOf(i32 type) const {
    // 0x101F6E30: Dee letters (0x260..0x266) use the notebook's acquired page, even while naked.
    // Other quest items use APPQuestItems while dressed (0x102AAF70 -> 0x10210B30), else 0.
    if (u32(type - kItemDeeLetterFirst) < kItemDeeLetterCount) {
        const DRCManager* drcManager = DRCManager::instance();
        const auto* notebook =
            drcManager ? dynamic_cast<APPNotebook*>(drcManager->applicationAt(kApplicationNotebook)) : nullptr;

        return notebook && notebook->letterAcquired(type) ? 1 : 0;
    }

    // The quest items (0x101F8530's list: questItem(type) holds the same cases; calling it here compiled to other
    // instructions, so the list is repeated as the DLL has it). The types 0x1C3..0x218 are the DLL's, [V]
    switch (type) {
        case 0x1C3:  // 451..456: the weapon perks
        case 0x1C4:
        case 0x1C5:
        case 0x1C6:
        case 0x1C7:
        case 0x1C8:
        case 0x1F8:  // 504: the lock pick kit
        case 0x1F9:  // 505: the medicament
        case 0x1FA:
        case 0x1FB:  // 507: the auto-injector (kItemAutoInjector)
        case 0x1FD:
        case 0x1FF:  // 511: the hammer
        case 0x200:
        case 0x203:
        case 0x204:  // 516: the bag of lost mission items
        case 0x205:
        case 0x206:
        case 0x208:  // 520 and 521: the Prepper pad
        case 0x209:
        case 0x20A:  // 522: the USB key
        case 0x20B:  // 523: the badge (kItemBadge)
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x214:  // 532..534: the backpacks (kItemLittleBackpack...)
        case 0x215:
        case 0x216:
        case 0x217:
        case 0x218: {  // 536: the letter of Dee (kItemLetterOfDee)
            if (naked_) return 0;
            const DRCManager* drcManager = DRCManager::instance();
            const APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr;
            return questItems ? questItems->count(type) : 0;
        }
        default:
            break;
    }

    if (type == -1) return 0;
    i32 total = 0;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == type) total += slots_[size_t(i)].count;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == type) total += holsters_[size_t(i)].count;
    }

    return total;
}

i32 AppInventory::currentCount() {
    // 0x101F7030
    if (currentSlot_ != -1 && slots_[size_t(currentSlot_)].type == currentType_)
        return slots_[size_t(currentSlot_)].count;
    if (currentType_ != -1) {
        const i32 foundSlot = findSlot(currentType_, forward_);
        if (foundSlot != -1) {
            currentSlot_ = foundSlot;
            return slots_[size_t(foundSlot)].count;
        }
    }

    return -1;
}

void AppInventory::currentSet(i32 type, bool forward) {
    // 0x101FA470
    currentType_ = type;
    currentSlot_ = -1;
    forward_ = forward;
}

void AppInventory::equip(i32 type) {
    // 0x101FA450
    if (currentType_ == type) equipped_ = currentSlot_;
}

bool AppInventory::shotTaken() {
    // 0x1024A2E0's application part
    if (equipped_ == -1) return false;
    Slot& slot = slots_[size_t(equipped_)];
    if (slot.count == 0) return false;
    slot.count--;
    const i32 type = slot.type;
    if ((kItemBeforeFirstThrowable < type && type < kItemWeaponEnd) || type == kItemWeaponNoPrefab ||
        type == kItemMineTrap) {
        hotkeyClear(equipped_);  // 0x101F9470
    }

    return true;
}

void AppInventory::hotkeyClear(i32 slot) {
    // 0x101F9470
    for (i32 i = 0; i < kHotkeyCount; i++) {
        if (hotkeys_[i] != slot) continue;
        hotkeys_[i] = -1;
        hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;

        return;
    }
}

void AppInventory::firstStack(i32 type) {
    // 0x101F6710: the first matching entry (its count under 9999, true for the first) into +0x8E8;
    // with a backpack and not naked over the slots in use then the holsters (an index past the slots
    // a holster's, + 30 − nbSlot), else over the first 12 slots (or the holsters, + 30)
    if (stack_ != -1) return;
    if (!naked_ && backpack()) {
        for (i32 i = 0; i < m_NbSlot + m_NbHolster && stack_ == -1; i++) {
            if (entry(i).type == type && entry(i).count < kStackLimit) {
                stack_ = i < m_NbSlot ? i : kSlots - m_NbSlot + i;
            }
        }

        return;
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < kSlotsWithoutBackpack && stack_ == -1; i++) {
            if (slots_[size_t(i)].type == type && slots_[size_t(i)].count < kStackLimit) stack_ = i;
        }

        return;
    }

    for (i32 i = 0; i < m_NbHolster && stack_ == -1; i++) {
        if (holsters_[size_t(i)].type == type && holsters_[size_t(i)].count < kStackLimit) stack_ = i + kSlots;
    }
}

void AppInventory::transfer(i32 ammo, i32 rounds) {
    // 0x101F9240. [I] A holster's stack (an index of 30 or more) would be read past the slots, as the
    // DLL indexes the slots' array with it: none, nbHolster is 0 (inventory.md 2.2)
    while (0 < rounds) {
        if (-1 < stack_ && slots_[size_t(stack_)].type != ammo) stack_ = -1;
        firstStack(ammo);  // 0x101F6710
        const i32 sourceSlot = stack_;
        if (sourceSlot < 0 || sourceSlot >= kSlots || slots_[size_t(sourceSlot)].type != ammo) return;
        const i32 stackCount = slots_[size_t(sourceSlot)].count;
        if (rounds < stackCount) {
            slots_[size_t(sourceSlot)].count -= rounds;
            slots_[size_t(equipped_)].count += rounds;
            return;
        }

        rounds -= stackCount;
        slots_[size_t(equipped_)].count += stackCount;
        slots_[size_t(sourceSlot)] = Slot{};
        stack_ = -1;
    }
}

std::vector<i32> AppInventory::skipped() const {
    // 0x101F69E0: over nbSlot + nbHolster entries of the slots' array, each throwable stack's slot
    // after the first of its type (0x12F, 0x51, 0x52, 0x55)
    std::vector<i32> skippedSlots;
    bool seenMineTrap = false;
    bool seenGrenade = false;
    bool seenMolotov = false;
    bool seenFlare = false;

    for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++) {
        bool* seenType = nullptr;
        switch (slots_[size_t(i)].type) {
            case kItemMineTrap:
                seenType = &seenMineTrap;
                break;
            case kItemGrenade:
                seenType = &seenGrenade;
                break;
            case kItemMolotov:
                seenType = &seenMolotov;
                break;
            case kItemFlare:
                seenType = &seenFlare;
                break;
            default:
                break;
        }

        if (!seenType) continue;
        if (*seenType) {
            skippedSlots.push_back(i);
        } else {
            *seenType = true;
        }
    }

    return skippedSlots;
}

i32 AppInventory::mountedWeaponReload(i32 current, i32 capacity) {
    // 0x101F4350: stop on an empty matching stack; fully consumed stacks lose their type.
    for (;;) {
        const i32 index = findSlot(kItemTurretAmmunition, true);
        if (index == -1) return current;
        Slot& slot = slots_[size_t(index)];
        if (slot.count < 1) return current;

        const i32 needed = capacity - current;
        if (needed < slot.count) {
            slot.count -= needed;
            return current + needed;
        }

        current += slot.count;
        slot = Slot{};
    }
}

i32 AppInventory::findSlot(i32 type, bool forward) const {
    // 0x101F6B20
    const std::vector<i32> skippedSlots = skipped();
    auto isSkipped = [&](i32 slotIndex) {
        return std::find(skippedSlots.begin(), skippedSlots.end(), slotIndex) != skippedSlots.end();
    };

    if (equipped_ == -1) {
        for (i32 i = 0; i < m_NbHolster; i++) {
            if (holsters_[size_t(i)].type == type) return i + kSlots;
        }

        for (i32 i = 0; i < m_NbSlot; i++) {
            if (slots_[size_t(i)].type == type) return i;
        }

        return -1;
    }

    const i32 entryCount = m_NbHolster + m_NbSlot;
    if (!forward) {
        // From the equipped slot backward, one turn (a negative index wraps to n + it)
        for (i32 i = equipped_ - 1; equipped_ - entryCount < i; i--) {
            const i32 index = i < 0 ? entryCount + i : i;
            if (isSkipped(index)) continue;
            if (slots_[size_t(index)].type == type) return index;
        }

        return -1;
    }

    for (i32 i = equipped_ + 1; i < equipped_ + entryCount; i++) {
        const i32 index = i % entryCount;
        if (isSkipped(index)) continue;
        if (slots_[size_t(index)].type == type) return index;
    }

    return -1;
}

i32 AppInventory::nextMelee() const {
    // 0x101F70A0
    const i32 entryCount = m_NbHolster + m_NbSlot;
    if (equipped_ == -1) {
        for (i32 i = 0; i < entryCount; i++) {
            if (melee(slots_[size_t(i)].type)) return slots_[size_t(i)].type;
        }

        return -1;
    }

    const std::vector<i32> skippedSlots = skipped();
    for (i32 i = equipped_ + 1; i < equipped_ + entryCount; i++) {
        const i32 index = i % entryCount;
        if (std::find(skippedSlots.begin(), skippedSlots.end(), index) != skippedSlots.end()) continue;
        if (melee(slots_[size_t(index)].type)) return slots_[size_t(index)].type;
    }

    return -1;
}

i32 AppInventory::previousGun() const {
    // 0x101F74B0
    const i32 entryCount = m_NbHolster + m_NbSlot;
    auto gun = [](i32 type) { return !melee(type) && weaponSlot(type); };
    if (equipped_ == -1) {
        for (i32 i = 0; i < entryCount; i++) {
            if (gun(slots_[size_t(i)].type)) return slots_[size_t(i)].type;
        }

        return -1;
    }

    const std::vector<i32> skippedSlots = skipped();
    for (i32 i = equipped_ - 1; equipped_ - entryCount < i; i--) {
        const i32 index = i < 0 ? entryCount + i : i;
        if (std::find(skippedSlots.begin(), skippedSlots.end(), index) != skippedSlots.end()) continue;
        if (gun(slots_[size_t(index)].type)) return slots_[size_t(index)].type;
    }

    return -1;
}

i32 AppInventory::firstWeaponSlot() const {
    // 0x101F6910: the holsters' first weapon (+ 30), else the slots' (0..0x55, 0x12E, 0x12F)
    for (i32 i = 0; i < m_NbHolster; i++) {
        if (weaponType(holsters_[size_t(i)].type)) return i + kSlots;
    }

    for (i32 i = 0; i < m_NbSlot; i++) {
        if (weaponType(slots_[size_t(i)].type)) return i;
    }

    return -1;
}

bool AppInventory::questItem(i32 type) {
    // 0x101F8530
    switch (type) {
        case 0x1C3:  // 451..456: the weapon perks
        case 0x1C4:
        case 0x1C5:
        case 0x1C6:
        case 0x1C7:
        case 0x1C8:
        case 0x1F8:  // 504: the lock pick kit
        case 0x1F9:  // 505: the medicament
        case 0x1FA:
        case 0x1FB:  // 507: the auto-injector (kItemAutoInjector)
        case 0x1FD:
        case 0x1FF:  // 511: the hammer
        case 0x200:
        case 0x203:
        case 0x204:  // 516: the bag of lost mission items
        case 0x205:
        case 0x206:
        case 0x208:  // 520 and 521: the Prepper pad
        case 0x209:
        case 0x20A:  // 522: the USB key
        case 0x20B:  // 523: the badge (kItemBadge)
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x214:  // 532..534: the backpacks (kItemLittleBackpack...)
        case 0x215:
        case 0x216:
        case 0x217:
        case 0x218:  // 536: the letter of Dee (kItemLetterOfDee)
            return true;
        default:
            return false;
    }
}

bool AppInventory::letterOrMap(i32 type) {
    // 0x101F84F0
    return type == kItemLetterOfDee || (kItemMapPieceFirst <= type && type <= kItemMapPieceLast);
}

void AppInventory::emptyCount() {
    // 0x101F91E0: the empty slots in use (+0x138)
    emptySlots_ = 0;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type == -1) emptySlots_++;
    }
}

// rabbids::AppInventory's script methods (0x101FFF00 registers them after the class): what the
// level scripts ask of the inventory through DRC_AppInventory. docs/gameplay/inventory.md 13.
namespace {

// Each one is `function(instance, params)` (0x101F2B70...: the instance's body whatever the instance;
// [I] none: 0, the DLL's body would read through a null instance). Its parameters are the trigger's
// struct, decoded once (+0x78); the view stands in (Rabbids/Triggers/Trigger.h)

i32 isItemInInventory(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x101F2B70 → 0x101FA800 {ItemToCheck +0, QuantityAbove +4, inverse +8}
    // (rabbids::AppInventory::OneParamItemID, 0xD8912FA8, 0x10200670): the count (0x101F6E30) above
    // 0 when QuantityAbove is −1, else above QuantityAbove; inverse flips it. (The data's 48BDD0FE
    // isn't one of the struct's fields.)
    auto* inventoryApp = dynamic_cast<AppInventory*>(instance);
    const reflx::View* fields = methodParams(params);
    if (!inventoryApp || !fields) return 0;
    const i32 item = fields->i32Field("ItemToCheck").value_or(0);
    const i32 above = fields->i32Field("QuantityAbove").value_or(0);
    const bool inverse = fields->boolField("inverse").value_or(false);
    const i32 count = inventoryApp->countOf(item);
    bool result = above == -1 ? 0 < count : above < count;

    if (inverse) result = !result;
    return result ? 1 : 0;
}

i32 letterOfDeeJustPicked(ai::Model* instance, const reflx::MethodParams*) {
    // 0x101F2BA0 → 0x101FA910: +0x9FC > 0
    auto* inventoryApp = dynamic_cast<AppInventory*>(instance);
    return inventoryApp && 0.0f < inventoryApp->letterTimer() ? 1 : 0;
}

i32 hasWeaponInHand(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x101F2B40 → 0x101FA7A0 {m_Weapon} (0x647302A8, decoded by 0x101F2A60): the equipped slot's
    // type is m_Weapon. (The DLL reads the slots' array at the equipped index whatever it is; [I] an
    // index past the 30 slots, a holster's, is false here.)
    auto* inventoryApp = dynamic_cast<AppInventory*>(instance);
    const reflx::View* fields = methodParams(params);
    if (!inventoryApp || !fields) return 0;
    const i32 weapon = fields->i32Field("m_Weapon").value_or(0);
    const i32 equippedSlot = inventoryApp->equipped();

    const bool holdsWeapon =
        equippedSlot != -1 && equippedSlot < AppInventory::kSlots && inventoryApp->slot(equippedSlot).type == weapon;

    return holdsWeapon ? 1 : 0;
}

i32 hasObjectInHolsters(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x101F2B10 → 0x101FA730 {m_Object} (0x07B5EABD, decoded by 0x101F29E0): a holster holds
    // m_Object (none without holsters)
    auto* inventoryApp = dynamic_cast<AppInventory*>(instance);
    const reflx::View* fields = methodParams(params);
    if (!inventoryApp || !fields) return 0;
    const i32 object = fields->i32Field("m_Object").value_or(0);
    for (i32 i = 0; i < inventoryApp->holsterCount(); i++) {
        if (inventoryApp->holster(i).type == object) return 1;
    }

    return 0;
}

i32 inventorySetNaked(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x101F2AE0 -> 0x101F6480; NakedParam (0x22239986), or SCR's raw stock.
    auto* app = dynamic_cast<AppInventory*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        app->setNaked(stockWord(stock, 0) != 0, stockObject(stock, kNakedLootObjectOffset));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;
        app->setNaked(view->boolField("isNaked").value_or(false), paramObject(*view, "loot"));
    }

    return 1;
}

// The script methods' table (0x101FFF00's), one row each: {name, 0, 0, function}
// clang-format off
reflx::Method inventoryMethods[] = {
    {"Exec_InventorySetNaked", 0, 0, &inventorySetNaked},
    {"Test_IsItemInInventory", 0, 0, &isItemInInventory},
    {"Test_LetterOfDee_JustPicked", 0, 0, &letterOfDeeJustPicked},
    {"Test_HasWeaponInHand", 0, 0, &hasWeaponInHand},
    {"Test_HasObjectInHolsters", 0, 0, &hasObjectInHolsters},
};
// clang-format on

}  // namespace

void AppInventory::methodsRegister() { Rabbids::methodsRegister(kClassName, inventoryMethods); }

// rabbids::AppInventory's load (0x101F9610): the save's inventory layout into the slots, the
// torch's state from its item, the current item taken out (docs/gameplay/inventory.md 3.2). The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
namespace {

// Behaviour 0x25 (mode 2, `type`) started resumably on the player, unless its puppet's signal list
// 0x177C is live (0x100D8920 or the table's 0x1025D300, 0x10253DA0); false when not started
bool takeOut(PlayableActor* actor, i32 type) {
    if (!actor || !actor->puppet() || actor->puppet()->signalNow(kWeaponBusySignalList)) return false;
    BehaviourHandle handle;
    actor->startResumable(handle, std::make_unique<BehaviourWeaponSwitch>(kWeaponSwitchTakeOut, type));
    return true;
}
}  // namespace

void AppInventory::load(const InventoryLayout& layout) {
    // 0x101F9610. (+0x98, +0xA0, +0x90C: the game player, its pad and the Inventory, set once: the
    // Inventory's here, Inventory::playerSet)
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    slotsLoad(layout);

    // The current item: currentItem when it's a weapon slot, else the first weapon slot (0x101F6910)
    i32 current = layout.currentItem;
    if (current < 0 || !weaponType(slots_[size_t(current)].type)) current = firstWeaponSlot();
    if (u32(current) < u32(kSlots)) {
        takeOut(actor, slots_[size_t(current)].type);
    } else {
        // (none, or a holster's): the first weapon slot's (0..0x56), once
        for (i32 i = 0; i < kSlots; i++) {
            const i32 type = slots_[size_t(i)].type;
            if (-1 < type && type < kItemWeaponSearchEnd) {
                takeOut(actor, type);
                break;
            }
        }
    }

    emptyCount();  // 0x101F91E0
}

void AppInventory::slotsLoad(const InventoryLayout& layout) {
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    if (layout.items.empty()) {
        // 0x101F7BF0: the Inventory's instances' counts back into the slots. [I] Not mirrored: a
        // level's start has none (the Inventory is new)
    } else {
        m_NbSlot = layout.nbSlot < kSlots ? layout.nbSlot : kSlots;  // MTH_IntMin(nb_slot, 30)
        for (i32 k = 0; k < kHotkeyCount; k++) {
            const i32 hotkeyBits = i32(layout.hotkeys >> (kHotkeyBitWidth * k)) & kHotkeyBitsNone;
            hotkeys_[k] = hotkeyBits == kHotkeyBitsNone ? -1 : hotkeyBits;
        }

        for (size_t i = 0; i < layout.items.size() && i < size_t(kSlots); i++) {
            slotLoad(i32(i), layout.items[i], actor);
        }
    }
}

void AppInventory::slotLoad(i32 i, const InventoryLayout::Item& item, PlayableActor* actor) {
    // 0x101F9610's loop, slot i
    Slot& slot = slots_[size_t(i)];
    slot.type = item.type;
    if (item.type == kItemTorchOn || item.type == kItemTorchOff) {
        // The torch: countMax 99, the count at most 99; the actor's torch on (503) or off (502,
        // 0x100E2470 without the drain), its battery the count; (the GamePad's battery item,
        // 0x100E2650: the screen's)
        slot.countMax = kTorchBatteryMax;
        slot.count = item.count < kTorchBatteryMax ? item.count : kTorchBatteryMax;
        if (actor) actor->flashLightLoad(item.type == kItemTorchOn, f32(slot.count));
    } else {
        // The type's template's PickableObject (0x1024A530, 0x100D9000): without one, the count
        // at most the slot's countMax; with one, a weapon (0..0x55, 0x12E, 0x12F) takes its
        // template's item instance's clip capacity (0x10169600, 0x100D9140, WE+0x4B0) when it
        // has one, anything else the pickup's m_Pickable_CapacityMax
        slot.count = item.count;
        const i32 type = slot.type;
        i32 pickupMax = 0;
        i32 capacity = -1;
        bool hasWeapon = false;

        if (!inventory_ || !inventory_->templatePickable(type, nullptr, &pickupMax, &hasWeapon, &capacity)) {
            slot.count = slot.count < slot.countMax ? slot.count : slot.countMax;
        } else if (!weaponType(type)) {
            if (u32(type - kAmmunitionSpanFirst) < kAmmunitionLoadCount || slot.countMax < 1 ||
                pickupMax < slot.countMax) {
                slot.countMax = pickupMax;
            }

            if (slot.count < 0 || slot.countMax < slot.count) slot.count = pickupMax;
        } else if (hasWeapon) {
            slot.countMax = capacity;
            if (slot.count < 0 || capacity < slot.count) slot.count = capacity;
        }
    }

    if (inventory_) inventory_->itemInstance(slot.type, false);  // 0x10249EC0(type, 0)
}

bool AppInventory::slotPut(i32 type, i32 count) {
    // Tools only (docs/deviations.md 7): the first free slot in use loaded with {type, count} as the
    // load loads a slot
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type != -1) continue;
        slotLoad(i, {type, count, 0}, actor);
        emptyCount();
        return true;
    }

    return false;
}

void AppInventory::setNaked(bool naked, OBJ* lootObject) {
    // 0x101F6480: a missing loot callback cancels the request without touching the inventory.
    naked_ = naked;
    if (!naked_) return;
    auto* loot = instanceOf<AI_InteractiveObjectCallback>(lootObject);
    if (!loot) {
        naked_ = false;
        return;
    }

    hotkeysReset();  // 0x101F3E20
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    for (i32 index = 0; index < m_NbSlot + m_NbHolster; ++index) {
        Slot& slot = entry(index);
        const i32 type = slot.type;
        if (type == -1) continue;
        const i32 count = std::max(slot.count, 1);
        if (weaponType(type)) {
            if (actor) actor->weaponRemove(index);
        }

        const bool basic =
            type == kItemBaseballBat || type == kItemHandgun || type == kItemTorchOff || type == kItemTorchOn;
        if (basic || loot->add(type, count)) slot = Slot{};  // 0x101F6450
    }

    // 0x101BFBD0 -> 0x10178310: save the recipient's contents even when m_Save is false.
    if (Universe* universe = Universe::instance()) {
        std::vector<SaveManager::LootItem> saved;
        for (i32 i = 0; i < loot->entryCount(); ++i) {
            const auto& item = loot->item(i);
            saved.push_back({item.type, item.count});
        }

        universe->saves().lootWrite(lootObject->saveKeyGet(), saved);
    }

    equipped_ = -1;
    if (actor) {
        BehaviourHandle handle;
        actor->startResumable(handle, std::make_unique<BehaviourWeaponClear>());
    }
}

// rabbids::AppInventory's removal of an item used up (0x101F94C0): a key card's use; and the take
// of n of a type (0x101F4450): a plank nailed on a barricade (docs/gpe/doors.md 11.1).
void AppInventory::itemRemove(i32 type) {
    // 0x101F94C0: a quest item off the quest items' application's list (0x102AAF70 -> 0x10210F00)
    if (questItem(type)) {
        const DRCManager* drcManager = DRCManager::instance();
        if (APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr) questItems->remove(type);
        return;
    }

    // Else its slot from the equipped one forward (0x101F6B20(type, 1)) emptied: the count 0 and,
    // with it, the slot {−1, 0, 0} (the slots and the holsters after them, 0x1C each from +0x144)
    const i32 slotIndex = findSlot(type, true);
    if (slotIndex == -1) return;
    Slot& slot = slotIndex < kSlots ? slots_[size_t(slotIndex)] : holsters_[size_t(slotIndex - kSlots)];
    slot.count = 0;
    slot.type = -1;
    slot.countMax = 0;
}

bool AppInventory::take(i32 type, i32 count) {
    // 0x101F4450
    if (questItem(type)) {
        const DRCManager* drcManager = DRCManager::instance();
        if (APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr) {
            if (type == kItemAutoInjector) {
                questItems->countTake(kItemAutoInjector, count);  // 0x102AAF70 -> 0x10210A60
            } else {
                questItems->remove(type);  // 0x10210F00
            }
        }

        return true;
    }

    if (type == -1) return false;
    bool done = false;
    auto takeFrom = [&](Slot& slot) {
        if (done || slot.type != type) return;
        if (slot.count < count) {
            count -= slot.count;
            slot = Slot{};
        } else {
            slot.count -= count;
            if (slot.count <= 0) slot = Slot{};
            count = 0;
            done = true;
        }
    };

    for (i32 i = 0; i < m_NbSlot && !done; i++) takeFrom(slots_[size_t(i)]);
    for (i32 i = 0; i < m_NbHolster && !done; i++) takeFrom(holsters_[size_t(i)]);
    return done;
}

bool AppInventory::replaceSpentThrowable(i32 type, bool forced) {
    // 0x100E5060 first calls 0x101F9350(1): clear the spent equipped stack.
    if (equipped_ >= 0 && equipped_ < kSlots) {
        Slot& equippedSlot = slots_[size_t(equipped_)];
        if (equippedSlot.type == kItemGrenade || equippedSlot.type == kItemMolotov || equippedSlot.type == kItemFlare ||
            equippedSlot.type == kItemMineTrap) {
            equippedSlot.type = -1;
            equippedSlot.count = equippedSlot.countMax = 0;
        }
    }

    // 0x101FA6B0: same type among the bag slots, use(...,0) even when forced.
    for (i32 i = 0; i < m_NbSlot; i++) {
        const Slot& slot = slots_[size_t(i)];
        if (slot.type == type && (slot.count > 0 || ammunition(Inventory::ammunitionTypeOf(type)) > 0)) {
            use(i, false);
            return true;
        }
    }

    selectFallbackWeapon(forced);
    return false;
}

void AppInventory::selectFallbackWeapon(bool forced) {
    // 0x101FA530 / 0x101FA4A0 first search the holsters. m_NbHolster stays 0 in
    // campaign (inventory.md 2.2), so both return false; the versus paths remain
    // outside the campaign implementation (deviations.md T18).
    // 0x101FA630, then 0x101FA670: bat, then Browning, whether loaded or empty.
    for (i32 fallback : {kItemBaseballBat, kItemHandgun}) {
        for (i32 i = 0; i < m_NbSlot; i++) {
            if (slots_[size_t(i)].type == fallback) {
                use(i, forced);
                return;
            }
        }
    }
}

}  // namespace Rabbids
