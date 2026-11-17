#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <bit>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/APPNotebook.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/MsvcRuntime.h"

// AppInventoryItems (source): what happens to the items of the backpack screen (rabbids::AppInventory, the DRC
// manager's application 12), in three parts. Add: an item comes in (add 0x101F31E0), the slots and holsters it fills
// (place 0x101F77A0 with its stacks and new entries) and whether it fits (0x101F8620). Loot: a container's looting
// starts, ends and lists its entries (0x101FA320, 0x101FD4B0). Use: what E on a slot and the quick-slot keys do
// (use 0x101F8B30), the medicine's heal (0x101F61B0), a taken item (0x101F9580), the hotkey words and the cancel of a
// drag (0x101F9400). The screen itself (drag, keys, layout) is in the other AppInventory files.
// Was: app_inventory_add.cpp, app_inventory_loot.cpp, app_inventory_use.cpp.
// Specified in docs/gameplay/inventory.md 6.2, 6.3 and 9.4, and docs/gameplay/loot.md 4.

namespace Rabbids {

namespace {

// The item types the add, the use and the loot test (the DLL's numbers: docs/gameplay/inventory.md 2.2 and 4.1; the
// names are the scanner's and the weapons' files'). 0..0x55 and 0x12E / 0x12F are the weapons; the ammunition, the
// medicines and the quest items follow
constexpr i32 kWeaponTypeHandgun = 1;
constexpr i32 kWeaponTypeShotgun = 2;
constexpr i32 kWeaponTypeSniper = 3;
constexpr i32 kWeaponTypeCrossbow = 4;
constexpr i32 kWeaponTypeCricketBat = 6;

// [I] named by use: a weapon the use takes out, no pickup prefab (inventory.md 2.2)
constexpr i32 kWeaponTypeUnnamed7 = 7;
constexpr i32 kWeaponTypeUnnamed8 = 8;  // [I] named by use: 0x10053510 returns it unchanged, the data names no prefab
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
constexpr i32 kWeaponTypeNailedBat = 0x15;
constexpr i32 kWeaponTypeShovel = 0x16;
constexpr i32 kWeaponTypeGrenade = 0x51;  // a throwable
constexpr i32 kWeaponTypeMolotov = 0x52;  // a throwable
constexpr i32 kWeaponTypeUnnamed53 = 0x53;  // [I] named by use: its own ammunition type (0x10053510)
constexpr i32 kWeaponTypeSniperVariant54 = 0x54;  // [I] named by its ammunition: 103, the sniper's (inventory.md 4.1)
constexpr i32 kWeaponTypeFlare = 0x55;  // a throwable
constexpr i32 kWeaponTypeTrapA = 0x12E;  // [I] 302 in the inventory (no pickup prefab); planted like the mine
constexpr i32 kWeaponTypeMineTrap = 0x12F;  // 303 in the inventory, a throwable

// The weapons' range (0x100E0630): the types 0..kWeaponTypeLast (and the two traps); kWeaponTypeBeyond is one past it
constexpr i32 kWeaponTypeLast = 0x55;
constexpr i32 kWeaponTypeBeyond = 0x56;

// The ammunition (101..110; 105 has none) and the ranges the tests take: the HUD's refresh of the weapon in hand
// (100 up, 0xC types), the campaign's pickup stack size (100 up, 0xB types) and the fit's (101 up, ten types)
constexpr i32 kAmmunitionHandgun = 0x65;
constexpr i32 kAmmunitionShotgun = 0x66;
constexpr i32 kAmmunitionSniper = 0x67;
constexpr i32 kAmmunitionCrossbow = 0x68;
constexpr i32 kAmmunitionSubmachineGun = 0x6A;
constexpr i32 kAmmunitionAssaultRifle = 0x6B;
constexpr i32 kAmmunitionMagnum = 0x6C;
constexpr i32 kAmmunitionCarbine = 0x6D;
constexpr i32 kAmmunitionTurret = 0x6E;
constexpr i32 kAmmunitionRangeBase = 100;
constexpr u32 kHudAmmunitionSpan = 0xC;
constexpr u32 kCampaignAmmunitionSpan = 0xB;
constexpr u32 kFitAmmunitionSpan = 10;

// The medicines (0xC9..0xD0, 0xD3..0xD5; named by their decimal ids as the scanner's file does) and the power ups
constexpr i32 kItem201 = 0xC9;  // [I] untraced: the docs name 202 and 203 only
constexpr i32 kItemFirstAidKit = 0xCA;  // 202
constexpr i32 kItemSmallMedikit = 0xCB;  // 203
constexpr i32 kItemFood204 = 0xCC;
constexpr i32 kItemFood205 = 0xCD;
constexpr i32 kItemFood206 = 0xCE;
constexpr i32 kItemFood207 = 0xCF;
constexpr i32 kItemFood208 = 0xD0;
constexpr i32 kItemPowerUp209 = 0xD1;
constexpr i32 kItemPowerUp210 = 0xD2;
constexpr i32 kItemRavenRatFood211 = 0xD3;  // 211..213: the heals that add the random table's value
constexpr i32 kItemRavenRatFood212 = 0xD4;
constexpr i32 kItemRavenRatFood213 = 0xD5;
constexpr i32 kItemPowerUp214 = 0xD6;  // [I] a power up by its use (0x10108C30), named by its number

// The torch (the flare's pickup: 502 off, 503 on), the item application 10's and the first quest items
constexpr i32 kItemApplicationTen = 0x130;  // [I] named by use: one is taken to open the DRC manager's application 10
constexpr i32 kItemWeaponPerkFirst = 0x1C3;  // 451..456, the weapon perks
constexpr u32 kWeaponPerkCount = 6;
constexpr i32 kItemTorchOff = 0x1F6;  // 502
constexpr i32 kItemTorchOn = 0x1F7;  // 503
constexpr i32 kItemLockPickKit = 0x1F8;  // 504
constexpr i32 kItem507 = 0x1FB;  // [I] untraced
constexpr i32 kItem511 = 0x1FF;  // [I] untraced
constexpr i32 kItem512 = 0x200;  // [I] untraced
constexpr i32 kItemLostMissionItems = 0x204;  // 516, the bag of the lost mission items
constexpr i32 kItemPrepperPad = 0x208;  // 520
constexpr i32 kItemWorkbenchPrepperPad = 0x209;  // 521
constexpr i32 kItemUsbKey = 0x20A;  // 522
constexpr i32 kItemBadge = 0x20B;  // 523 (the scanner's file calls it a key card)
constexpr i32 kItemLittleBackpack = 0x214;  // 532..534: the backpacks
constexpr i32 kItemMediumBackpack = 0x215;
constexpr i32 kItemBigBackpack = 0x216;
constexpr i32 kItemLetterOfDee = 0x218;  // 536

// The map pieces, 601..614 (0x259..0x266): the first is ignored by the add, the last seven (0x260..0x266, the Queen's
// letters) go to the quest items' application
constexpr i32 kItemMapPieceFirst = 0x259;
constexpr i32 kItemMapPieceLast = 0x266;
constexpr i32 kItemQueenLetterFirst = 0x260;
constexpr u32 kQueenLetterCount = 7;

// The notices the application plays (0x101CF150): an item added, and no room for the item
constexpr i32 kNoticeItemAdded = 1;
constexpr i32 kNoticeFull = 0x1A;

// The slots: the first twelve entries are the only ones naked (nothing taken yet, holsters or not: 0x101F6030,
// 0x101F8620), the torch's full battery, a stack of the throwables and the loot's list (32 entries, 7 columns)
constexpr i32 kNakedSlotCount = 12;
constexpr i32 kTorchBatteryFull = 99;
constexpr i32 kLootEntryCount = 32;
constexpr i32 kLootColumnLast = 6;
constexpr i32 kHotkeyCount = 4;

// The signal list of the puppet that holds the weapon switch (0x177C): while live the take-out is not started again
constexpr i64 kSignalListWeaponSwitch = 0x177C;

// The weapon switch (behaviour 0x25) mode and the leftover item's turn: 30° (pi / 6 as the double the DLL holds)
constexpr i32 kWeaponSwitchModeTakeOut = 2;
constexpr double kLeftoverTurnRadians = 0.5235987901687622;

// The matrix: a row holds four floats, the first three rows are the axes (the leftover's turn is about the world's Z)
constexpr i32 kMatrixRowSize = 4;
constexpr i32 kMatrixAxisCount = 3;

// The medicine's sounds: the item the actor plays (vt+0x90) and the next the puppet plays after it (vt+0x9C)
constexpr i32 kHealSoundBandage = 0x82;
constexpr i32 kHealSoundFood = 0x83;
constexpr i32 kHealSoundDrink = 0x84;
constexpr i32 kHealNextBandage = 0x25;
constexpr i32 kHealNextFood = 0x3C;
constexpr i32 kHealNextHurt = 0x3B;  // after a negative heal (0xD3..0xD5)

// The game player's actor (the application's +0x98 → +0x44, vt+0x12C)
PlayableActor* playerActor() {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager ? playerManager->actor() : nullptr;
}

// 0x101FFDE0: the gear's types, whose add gives the score's event 6
bool gearType(i32 type) {
    switch (type) {
        case kItemLockPickKit:
        case kItem507:
        case kItem511:
        case kItem512:
        case kItemPrepperPad:
        case kItemWorkbenchPrepperPad:
        case kItemUsbKey:
        case kItemBadge:
        case kItemLittleBackpack:
        case kItemMediumBackpack:
        case kItemBigBackpack:
        case kItemLetterOfDee:
            return true;
        default:
            return false;
    }
}

}  // namespace

// rabbids::AppInventory's add: an item come in (0x101F31E0), the slots it fills (0x101F77A0 and its
// stacks and new slots) and the fit (0x101F8620). docs/gameplay/inventory.md 6.2, 6.3. The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
i32 AppInventory::add(i32 type, const Gear::Mat4& matrix, i32 count, i32 countMax) {
    // 0x101F31E0
    if (type == -1 || type == kItemMapPieceFirst) return 0;
    const i32 asked = count;
    bool countKept = false;  // local_5: a throwable's or an over-full item's count kept for the return
    if (countMax < count) {
        if (type != kItem512 && (kWeaponTypeBeyond < type || type == kWeaponTypeGrenade || type == kWeaponTypeMolotov ||
                                 type == kWeaponTypeFlare)) {
            if (0 < countMax) count = countMax;
            countKept = true;
        }
    }

    // 0x20B (the badge): the DRC manager's GamePad tutorial of slot 4 (+0x6D4) goes to the TV (5) unless
    // it already is or was (5, 6)
    if (type == kItemBadge && manager_ && !manager_->tutorialShown(4)) manager_->tutorialStateSet(4, 5);
    const bool quest = questItem(type);
    const bool mapPiece =
        type == kItemLetterOfDee || (kItemMapPieceFirst <= type && type <= kItemMapPieceLast);  // bVar1 (campaign)

    if (naked_ && quest && (type == kItemLittleBackpack || type == kItemMediumBackpack || type == kItemBigBackpack)) {
        // A backpack while naked: dressed again, with the bat and the torch (0x101F76A0, the
        // identity), and the specific rebirth rule cancelled (0x1019CB80)
        naked_ = false;
        const Gear::Mat4 identity = Gear::Mat4::identity();
        place(kWeaponTypeCricketBat, 1, -1, true, false, identity);
        place(kItemTorchOff, 1, kTorchBatteryFull, true, false, identity);
        if (GameFlow* flow = GameFlow::instance()) flow->specificRebirthCancel();
    }

    // A letter of Dee (0x218): the timer Test_LetterOfDee_JustPicked reads (+0x9FC = 1)
    if (type == kItemLetterOfDee) letterTimer_ = 1;

    // The loot log's line (the game manager's HUD, +0x508:
    // 0x1012D4C0 with no text, the kind 2, or 4 for a quest item, the type and the count as
    // clamped) unless a map piece (docs/gameplay/inventory.md 8)
    if (!mapPiece && type != kItemLetterOfDee) {
        if (Hud* hud = gameHud()) hud->lootAdd(std::string(), quest ? 4 : 2, type, count);
    }

    // A letter of Dee or a piece of the Queen's letters, not naked: its notebook page acquired (the
    // DRC manager's +0x310, 0x102AAF10: the notebook; 0x1021A0E0, 0x10219560; docs/gameplay/notebook.md)
    // and rabbids::TrackingGlobalManager's counter 0x1C (0x102E1280: the rendezvous tracking's,
    // [I] not mirrored, docs/gameplay/score.md 4); one of 0x260..0x266
    // (0x101F84C0) also goes to the quest items' application
    bool questPath = quest;
    if (mapPiece && !naked_) {
        const DRCManager* drcManager = DRCManager::instance();
        if (auto* notebook = drcManager ? dynamic_cast<APPNotebook*>(drcManager->applicationAt(25)) : nullptr) {
            i32 page = 0;
            u32 key = 0;
            APPNotebook::pageOfItem(type, &page, &key);
            notebook->pageAcquire(page, key);
        }

        if (u32(type - kItemQueenLetterFirst) < kQueenLetterCount) questPath = true;
    }

    i32 placed = count;  // (what's returned: the count, as clamped, unless the slots say otherwise)
    if (!questPath) {
        if (!mapPiece) {
            placed = place(type, count, countMax, false, true, matrix);
            if (0 < placed) notice(kNoticeItemAdded);  // 0x101CF150 (the campaign's)

            // A weapon with nothing equipped: behaviour 0x25 (mode 2, the type) started resumably,
            // unless the puppet's signal list 0x177C is live (0x100D8920, 0x10253DA0)
            if (((-1 < type && type < kWeaponTypeBeyond) || type == kWeaponTypeTrapA || type == kWeaponTypeMineTrap) &&
                equipped_ == -1) {  // 0x100E0630
                if (PlayableActor* actor = playerActor();
                    actor && actor->puppet() && !actor->puppet()->signalNow(kSignalListWeaponSwitch)) {
                    BehaviourHandle handle;
                    actor->startResumable(handle,
                                          std::make_unique<BehaviourWeaponSwitch>(kWeaponSwitchModeTakeOut, type));
                }
            }
        }
    } else if (!naked_) {
        // A quest item, not naked: the quest items' application's (0x102AAF70), when it fits
        // (0x10210D10), its add (0x10210870: 0x204 with the count asked at most, a map piece as
        // 0x218 with it, any other with the count); none or full: 0
        const DRCManager* drcManager = DRCManager::instance();

        APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr;
        if (!questItems || !questItems->fits()) {
            placed = 0;
        } else {
            i32 questType = type;
            i32 questCount = countMax;
            if (type != kItemLostMissionItems) {
                questCount = count;
                if (u32(type - kItemQueenLetterFirst) < kQueenLetterCount) {
                    questType = kItemLetterOfDee;
                    questCount = countMax;
                }
            }

            const bool added = questItems->add(questType, questCount);  // 0x10210870
            notice(kNoticeItemAdded);  // 0x101CF150 (the campaign's)

            // Added and gear (0x101FFDE0: 0x1F8, 0x1FB, 0x1FF, 0x200, 0x208, 0x209, 0x20A, 0x20B, the
            // backpacks, 0x218; the type as given, a letter's 0x260.. none): the score's event 6 for
            // the game player (+0x98's +0x1C, 0x10024280 -> 0x102A80E0). (On (+0xA4): FIRe vt+0x84(2,
            // +0x938, 1, 1), the screen's)
            if (added && gearType(type)) {
                if (ScoreManager* scoreManager = ScoreManager::instance(); scoreManager && player_)
                    scoreManager->award(player_->index, ScoreManager::kGear);
            }
        }
    }

    // A backpack, not naked: the players list's 0x102DCA50(0) ([I] its stats, not mirrored) and
    // the DRC manager's "has a backpack" (0x102AE950)
    if (!naked_ && (type == kItemLittleBackpack || type == kItemMediumBackpack || type == kItemBigBackpack)) {
        if (DRCManager* drcManager = DRCManager::instance()) drcManager->backpackUpdate();
    }

    emptyCount();  // 0x101F91E0

    // Ammunition of the weapon in hand's type: its HUD state (0x10053DB0)
    if (u32(type - kAmmunitionRangeBase) < kHudAmmunitionSpan) {
        if (PlayableActor* actor = playerActor()) {
            if (Weapon_Entity* weapon = actor->weaponInHand(); weapon && weapon->ammunitionType() == type)
                weapon->hudStateUpdate();
        }
    }

    // A weapon perk (0x1C3..0x1C8) outside the versus modes (the game flags' bit 6, [I] 0: T18),
    // whatever was placed: the score's event 5 for the game player (+0x98's +0x1C; the AI manager's
    // +0x64 inlined, 0x102A80E0)
    if (u32(type - kItemWeaponPerkFirst) < kWeaponPerkCount) {
        if (ScoreManager* scoreManager = ScoreManager::instance(); scoreManager && player_)
            scoreManager->award(player_->index, ScoreManager::kUpgrade);
    }

    return countKept ? asked : placed;
}

bool AppInventory::holsterStack(i32 type, i32* n) {
    // 0x101F4210
    i32 found = -1;
    for (i32 i = 0; i < m_NbHolster && found == -1; i++) {
        if (holsters_[size_t(i)].type == type && holsters_[size_t(i)].count != holsters_[size_t(i)].countMax) found = i;
    }

    if (found == -1) return false;
    Slot& holster = holsters_[size_t(found)];
    const i32 room = holster.countMax - holster.count;
    if (room < *n) {
        *n -= room;
        holster.count += room;
        return true;
    }

    holster.count += *n;
    *n = 0;
    return true;
}

bool AppInventory::slotStack(i32 type, i32* n) {
    // 0x101F42B0
    i32 found = -1;
    for (i32 i = 0; i < m_NbSlot && found == -1; i++) {
        if (slots_[size_t(i)].type == type && slots_[size_t(i)].count != slots_[size_t(i)].countMax) found = i;
    }

    if (found == -1) return false;
    Slot& slot = slots_[size_t(found)];
    const i32 room = slot.countMax - slot.count;
    if (room <= *n) {
        *n -= room;
        slot.count += room;
        return true;
    }

    slot.count += *n;
    *n = 0;
    return true;
}

bool AppInventory::newHolster(i32 type, i32* n, i32 countMax) {
    // 0x101F6030: without holsters, the first free slot among the first 12 (whatever nbSlot is)
    if (m_NbHolster < 1) {
        for (i32 i = 0; i < kNakedSlotCount; i++) {
            if (slots_[size_t(i)].type != -1) continue;
            slots_[size_t(i)] = {type, *n, countMax};
            *n = 0;
            return true;
        }

        return false;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type != -1) continue;
        holsters_[size_t(i)] = {type, *n, countMax};
        *n = 0;
        return true;
    }

    return false;
}

bool AppInventory::newSlot(i32 type, i32* n, i32 countMax) {
    // 0x101F6140
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type != -1) continue;
        slots_[size_t(i)] = {type, *n, countMax};
        *n = 0;
        return true;
    }

    return false;
}

i32 AppInventory::place(i32 type, i32 count, i32 countMax, bool holsterFirst, bool flag, const Gear::Mat4& matrix) {
    // 0x101F77A0
    if (count < 0) count = 1;
    if (type == kItemTorchOn || type == kItemTorchOff) {
        countMax = kTorchBatteryFull;
        holsterFirst = true;
    }

    i32 n = count;

    // Holster first unless a backpack and dressed (0x102AC010)
    if (naked_ || !backpack()) holsterFirst = true;

    // Campaign ammunition (100..110): the pickup's stack size (0x1024A450)
    if (u32(type - kAmmunitionRangeBase) < kCampaignAmmunitionSpan && inventory_)
        inventory_->pickableCapacity(type, nullptr, &countMax);
    bool taken = false;  // param_5's high byte: a new slot or holster taken
    bool any;  // cVar4 at the end
    auto isWeapon = [](i32 weaponType) { return u32(weaponType - 1) < u32(kWeaponTypeLast); };

    if (!holsterFirst) {
        // The holsters' stacks; dressed, the slots' stacks and a new slot (a weapon's even with
        // nothing left); then what's left (or a weapon's empty clip with no slot taken) a new holster
        while (0 < n && holsterStack(type, &n)) {}

        if (!naked_) {
            while (0 < n && slotStack(type, &n)) {}

            if (0 < n || isWeapon(type)) taken = newSlot(type, &n, countMax);
        }

        if (n != 0)
            any = newHolster(type, &n, countMax);
        else if (taken)
            any = true;
        else if (isWeapon(type))
            any = newHolster(type, &n, countMax);
        else
            any = false;
    } else {
        while (0 < n && holsterStack(type, &n)) {}

        if (0 < n || (count == 0 && isWeapon(type))) taken = newHolster(type, &n, countMax);
        if (!naked_) {
            while (0 < n && slotStack(type, &n)) {}

            if (n < 1 && (n != 0 || taken || !isWeapon(type)))
                any = taken;
            else
                any = newSlot(type, &n, countMax);
        } else {
            any = taken;
        }
    }

    // The item's instance when anything was placed or a slot taken (0x10249EC0(type, flag))
    if ((n < count || any) && inventory_) inventory_->itemInstance(type, flag);

    // Left over: the matrix's three axes turned 30° about the world's Z (the double 0.5235987901687622's
    // cosine and sine as floats, __libm_sse2_cos / _sin) and the actor's 0x100DEC20(type, left,
    // countMax, matrix): its pickup there (docs/gameplay/inventory.md 7.3)
    if (0 < n) {
#pragma clang fp contract(off)
        const f32 cosine = f32(std::cos(kLeftoverTurnRadians));
        const f32 sine = f32(std::sin(kLeftoverTurnRadians));
        Gear::Mat4 turned = matrix;

        for (i32 axis = 0; axis < kMatrixAxisCount; axis++) {
            const f32 x = turned.m[axis * kMatrixRowSize];
            const f32 y = turned.m[axis * kMatrixRowSize + 1];
            turned.m[axis * kMatrixRowSize + 1] = y * cosine + x * sine;
            turned.m[axis * kMatrixRowSize] = x * cosine - y * sine;
        }

        if (PlayableActor* actor = player_ ? player_->actor : nullptr) actor->itemLeftover(type, n, countMax, turned);
    }

    return count - n;
}

bool AppInventory::fits(i32 type, i32 count) const {
    // 0x101F8620 (the campaign's: a map piece is refused by its first test, which only the versus
    // modes pass). Full: the application's notice 0x1A (0x101CF150) and false
    (void)count;
    auto full = [this] {
        notice(kNoticeFull);  // 0x101CF150
        return false;
    };

    if (type == kItemLetterOfDee || (kItemMapPieceFirst <= type && type <= kItemMapPieceLast)) return true;
    if (questItem(type)) {
        // Not naked, or not a little or medium backpack: the quest items' application's fit
        // (0x10210D10: its count under 18); without the application, full
        if (!naked_ || (type != kItemLittleBackpack && type != kItemMediumBackpack)) {
            const DRCManager* drcManager = DRCManager::instance();
            const APPQuestItems* questItems = drcManager ? drcManager->questItems() : nullptr;
            return questItems && questItems->fits();
        }

        return true;
    }

    if (type == -1) return true;
    if (u32(type - kAmmunitionHandgun) < kFitAmmunitionSpan) {
        // Ammunition: a free entry, or a stack of the type with room left (the pickup's stack size,
        // 0x1024A450, less what it holds, summed over the stacks met)
        i32 room = 0;
        auto stackRoom = [&](const Slot& slot) {
            i32 capacity = 0;
            if (inventory_) inventory_->pickableCapacity(type, nullptr, &capacity);
            room += capacity - slot.count;
            return 0 < room;
        };

        if (!naked_) {
            for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++) {
                const Slot& slot = entry(i);
                if (slot.type == -1) return true;
                if (slot.type == type && stackRoom(slot)) return true;
            }

            return full();
        }

        if (m_NbHolster < 1) {
            for (i32 i = 0; i < kNakedSlotCount; i++) {
                const Slot& slot = slots_[size_t(i)];
                if (slot.type == -1) return true;
                if (slot.type == type && stackRoom(slot)) return true;
            }

            return full();
        }

        for (i32 i = 0; i < m_NbHolster; i++) {
            const Slot& slot = holsters_[size_t(i)];
            if (slot.type == -1) return true;
            if (slot.type == type && stackRoom(slot)) return true;
        }

        return full();
    }

    // Anything else: a free entry (dressed: among the slots in use and the holsters; naked: the
    // first 12 slots, or the holsters)
    if (!naked_) {
        for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++) {
            if (entry(i).type == -1) return true;
        }

        return full();
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < kNakedSlotCount; i++) {
            if (slots_[size_t(i)].type == -1) return true;
        }

        return full();
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type == -1) return true;
    }

    return full();
}

// rabbids::AppInventory: the looting of a container, its start and end and its entries
// (docs/gameplay/loot.md 4). The screen's loot parts (the keys' take, the side's switch, the loot
// entries' bag items) come with the loot screen.
namespace {

// 0x100E0630's range: a weapon
bool weaponType(i32 type) {
    return (0 <= type && type <= kWeaponTypeLast) || type == kWeaponTypeTrapA || type == kWeaponTypeMineTrap;
}

}  // namespace

void AppInventory::lootStart(AI_InteractiveObjectCallback* container) {
    // 0x101FA320 (with one)
    if (!container) {
        lootEnd();
        return;
    }

    loot_trace::line("inventory looting STARTS: container %08X (serial %u) app on %d", container->object->saveKeyGet(),
                     container->object->debugSerialGet(), on_ ? 1 : 0);
    lootRight_ = true;  // +0x9C5
    lootSelection_ = 0;  // +0x868
    lootColumnLast_ = kLootColumnLast;  // +0x864
    lootColumnFirst_ = 0;  // +0x860
    lootRef_ = container->object ? g_AIFunctionTable->OBJ_ObjRefGet(container->object) : nullptr;
    looting_ = true;  // +0x9C4
    for (Slot& slot : loot_) slot = Slot{-1, 0, 0};
}

bool AppInventory::lootStallGuard() {
    static const bool enabled = [] {
        const char* value = Gear::switchGet("ZD_LOOT_STALL_GUARD");
        return value && *value && std::string(value) != "0";
    }();

    return enabled;
}

void AppInventory::lootEnd() { lootEndAs(on_); }

void AppInventory::lootEndAs(bool appOn) {
    // 0x101FA320(0)
    loot_trace::line("inventory looting ENDS: reference %d app on %d -> %s", lootRef_ ? 1 : 0, appOn ? 1 : 0,
                     lootRef_ && appOn ? "the container is closed by the game player (the exit follows)"
                                       : "NO close of the container: the exit callback never starts");
    if (lootRef_ && appOn) {
        // 0x101F4690: with +0x9C6, the zones of the loot entries' bag items (+0x4A4, 0x1C apart, m_NbSlot
        // of them) freed (0x10125D20) and +0x9C6 cleared
        if (lootZonesMade_) {
            for (i32 i = 0; i < m_NbSlot; i++) lootScreen_[size_t(i)].element->zoneRemove();
            lootZonesMade_ = false;
        }

        if (AI_InteractiveObjectCallback* container = lootContainer()) container->closeByApp(player_);  // 0x10177710
    }

    lootRef_ = nullptr;
    looting_ = false;
}

AI_InteractiveObjectCallback* AppInventory::lootContainer() const {
    OBJ* object = lootRef_ ? g_AIFunctionTable->SCR_ObjRefResolve(lootRef_) : nullptr;
    return object ? instanceOf<AI_InteractiveObjectCallback>(object) : nullptr;  // 0x10093150
}

void AppInventory::lootList() {
    // 0x101FD4B0
    if (!looting_) return;
    DRCManager* drcManager = DRCManager::instance();
    AI_InteractiveObjectCallback* container = lootContainer();
    static bool announced = false;  // (ZD_LOOT_TRACE: once per looting)

    if (!container) {
        if (!announced)
            loot_trace::line("loot list: the container is GONE (reference unresolved or no loot callback): close");
        announced = true;
        if (drcManager) drcManager->lootClose(nullptr, false);  // 0x102ACC70(0, 0)

        return;
    }

    if (player_ && player_->actor && (player_->actor->grabber() || player_->actor->puncher())) {
        if (!announced) {
            loot_trace::line("loot list: the player is %s: close (the screen goes, the kneel stays until the attack "
                             "lands: no exit is started)",
                             player_->actor->grabber() ? "GRABBED" : "PUNCHED");
            if (drcManager) drcManager->lootTrace("the zombie that holds the attack slot");
        }

        announced = true;
        if (drcManager) drcManager->lootClose(nullptr, false);
        return;
    }

    announced = false;
    lootCount_ = container->slotCount();  // vt+0x60
    lootEntries_ = container->entryCount();  // vt+0x58

    // ([I] past 32 the DLL writes on past +0x490's entries; a chest has at most 30 typed: kept to 32)
    const i32 shown = std::min(lootCount_, kLootEntryCount);
    for (i32 i = 0; i < shown; i++) {
        Slot& slot = loot_[size_t(i)];
        if (i >= lootEntries_ || container->item(i).type == -1) {
            slot = Slot{-1, -1, -1};
            continue;
        }

        const AI_InteractiveObjectCallback::Item& item = container->item(i);
        slot.type = item.type;
        slot.count = item.count;
        slot.countMax = 1;

        // The type's template's pickup (0x1024A530, 0x100D9000): a weapon its item instance's clip
        // capacity (0x10169600, 0x100D9140, +0x4B0), another its m_Pickable_CapacityMax (+0x438)
        i32 maxCount = 0;
        i32 clipCapacity = -1;
        bool hasWeapon = false;

        if (inventory_ && inventory_->templatePickable(slot.type, nullptr, &maxCount, &hasWeapon, &clipCapacity)) {
            if (!weaponType(slot.type))
                slot.countMax = maxCount;
            else if (hasWeapon)
                slot.countMax = clipCapacity;
        }
    }
}

// rabbids::AppInventory's use of a slot (0x101F8B30): what E on the screen's selection and the
// game's quick-slot keys do (docs/gameplay/inventory.md 9.4). The game flags' bit 6 (the versus
// modes) is taken as 0, the campaign's (docs/deviations.md T18).
namespace {

// 0x101F8960: the medicines (0xC9..0xD0, 0xD3..0xD5)
bool medicine(i32 type) {
    return (kItem201 <= type && type <= kItemFood208) || (kItemRavenRatFood211 <= type && type <= kItemRavenRatFood213);
}

// 0x100537A0: the weapon type of an ammunition (101..104, 106..110), a melee weapon or a throwable
// its own; -1 others
i32 weaponOfAmmunition(i32 type) {
    switch (type) {
        case kWeaponTypeCricketBat:
        case kWeaponTypeUnnamed8:
        case kWeaponTypeNailedBat:
        case kWeaponTypeShovel:
        case kWeaponTypeGrenade:
        case kWeaponTypeMolotov:
        case kWeaponTypeUnnamed53:
        case kWeaponTypeFlare:
            return type;
        case kAmmunitionHandgun:
            return kWeaponTypeHandgun;
        case kAmmunitionShotgun:
            return kWeaponTypeShotgun;
        case kAmmunitionSniper:
            return kWeaponTypeSniper;
        case kAmmunitionCrossbow:
            return kWeaponTypeCrossbow;
        case kAmmunitionSubmachineGun:
            return kWeaponTypeUmp45;
        case kAmmunitionAssaultRifle:
            return kWeaponTypeAk47;
        case kAmmunitionMagnum:
            return kWeaponTypeDesertEagle;
        case kAmmunitionCarbine:
            return kWeaponTypeRemington;
        case kAmmunitionTurret:
            return kWeaponTypeTurret;
        default:
            return -1;
    }
}

}  // namespace

bool AppInventory::use(i32 slot, bool forced) {
    // 0x101F8B30
    Slot& usedSlot = slots_[size_t(slot)];
    const i32 type = usedSlot.type;
    PlayableActor* actor = player_ ? player_->actor : nullptr;

    if (!actor) return false;
    const Weapon_Entity* inHand = actor->weaponInHand();  // vt+0x12C, vt+0x1D4

    // A weapon or a throwable taken out: the tests (a weapon already in hand, the crouch area
    // vt+0x134, the ladder vt+0x138, deep water through the puppet's vt+0x94(0) and 0x10273F60),
    // then CanDo(0x25), forced unless behaviour 0x2B runs (0x1025DA10), skipped when `forced`;
    // handled from there; the puppet's (vt+0xA8(0)) signal list 0x177C live stops it; behaviour 0x25
    // (0x100D8920, mode 2 with the type) started resumably and its handle let go (0x10253DA0,
    // 0x10024360); the current slot and type (+0x8F4, +0x8F0) set
    auto takeOut = [&](bool throwable) {
        if (!throwable && inHand && inHand->weaponType() == type) return false;
        const bool pushRunning = actor->isRunning(kBehaviourPush);
        if (actor->inCrouchArea() || actor->ladder()) return false;
        HumanPuppet* puppet = actor->puppet();
        if (puppet && puppet->inDeepWater()) return false;
        if (throwable && (slot == equipped_ || slot == currentSlot_)) return false;
        if (!forced && !actor->canDo(kBehaviourWeaponSwitch, !pushRunning)) return false;
        if (puppet && puppet->signalNow(kSignalListWeaponSwitch)) return true;

        // The equipped slot's type: [I] with nothing equipped (−1) the DLL reads the word before the
        // slots (+0x128), taken as no match
        if (!throwable && 0 <= equipped_ && slots_[size_t(equipped_)].type == type) return true;
        BehaviourHandle handle;
        actor->startResumable(handle, std::make_unique<BehaviourWeaponSwitch>(kWeaponSwitchModeTakeOut, type));
        currentSlot_ = slot;
        currentType_ = type;

        return true;
    };

    switch (type) {
        case kWeaponTypeHandgun:
        case kWeaponTypeShotgun:
        case kWeaponTypeSniper:
        case kWeaponTypeCrossbow:
        case kWeaponTypeCricketBat:
        case kWeaponTypeUnnamed7:
        case kWeaponTypeUnnamed8:
        case kWeaponTypeUmp45:
        case kWeaponTypeMp5:
        case kWeaponTypeDesertEagle:
        case kWeaponTypeP226:
        case kWeaponTypeDoubleBarrelShotgun:
        case kWeaponTypeBenelli:
        case kWeaponTypeLeeEnfield:
        case kWeaponTypeRemington:
        case kWeaponTypeAk47:
        case kWeaponTypeSa80:
        case kWeaponTypeNailedBat:
        case kWeaponTypeShovel:
        case kWeaponTypeUnnamed53:
        case kWeaponTypeSniperVariant54:
        case kWeaponTypeTrapA:
            return takeOut(false);
        case kWeaponTypeGrenade:
        case kWeaponTypeMolotov:
        case kWeaponTypeFlare:
        case kWeaponTypeMineTrap:
            return takeOut(true);
        case kItemApplicationTen: {
            // Application 10 (0x102ABD10, 0x102AC5F0) unless it's current; one taken (the use isn't
            // counted as handled)
            DRCManager* drcManager = DRCManager::instance();
            if (drcManager && drcManager->current() == 10) return false;
            if (drcManager) drcManager->tenOpen();
            consume(usedSlot, 1);

            return false;
        }
        case kItemTorchOff:
        case kItemTorchOn:
            // The torch switched (0x100E2470(on, 0, 0)) and its type with it; not handled
            actor->flashLightSetOn(type == kItemTorchOff, false);
            usedSlot.type = type == kItemTorchOff ? kItemTorchOn : kItemTorchOff;
            return false;
        case kAmmunitionHandgun:
        case kAmmunitionShotgun:
        case kAmmunitionSniper:
        case kAmmunitionCrossbow:
        case kAmmunitionSubmachineGun:
        case kAmmunitionAssaultRifle:
        case kAmmunitionMagnum:
        case kAmmunitionCarbine:
            // Off only, with the weapon in hand of this ammunition (0x100537A0): the stack the
            // transfer takes from (+0x8E8), and the actor's inventory's reload pick set (+0x584 = 1,
            // 0x101F8D25: the weapon controller's reload request reads it)
            if (!inHand || on_) return false;
            if (inHand->weaponType() != weaponOfAmmunition(type)) return false;
            stack_ = slot;
            if (Inventory* inventory = actor->inventory()) inventory->reloadPickSet(true);

            return true;
        case kItem201:
        case kItemFirstAidKit:
        case kItemSmallMedikit:
        case kItemFood204:
        case kItemFood205:
        case kItemFood206:
        case kItemFood207:
        case kItemFood208:
        case kItemRavenRatFood211:
        case kItemRavenRatFood212:
        case kItemRavenRatFood213: {
            if (!medicineUse(type)) return false;
            consume(usedSlot, 1);

            // The hotkey moved to the next medicine without one: by the slot (0x101F69A0 returns the
            // slot, which the DLL then takes for the hotkey's index: docs/known-bugs.md #107)
            const i32 held = hotkeyHolding(slot);
            if (held == -1) return true;
            hotkeyClear(slot);
            for (i32 i = 0; i < m_NbSlot; i++) {
                if (hotkeyHolding(i) != -1 || !medicine(slots_[size_t(i)].type)) continue;
                hotkeyWordSet(held, i);
                break;
            }

            return true;
        }
        case kItemPowerUp209:
        case kItemPowerUp210:
        case kItemPowerUp214:
            // The power ups: with a game player whose state is 1 and has an actor (0x102DB5C0), its
            // 0x10108EF0 / 0x10108B30 / 0x10108C30, handled; else not. One taken either way. [I] The
            // power ups aren't mirrored: taken as no such player
            consume(usedSlot, 1);

            return false;
        default:
            return false;
    }
}

bool AppInventory::medicineUse(i32 type) {
    // 0x101F61B0
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor) return false;
    const f32 health = actor->healthOf(false);  // 0x10255200(0)
    const f32 maxHealth = actor->maxHealth();  // 0x10255240(0)
    if (health == maxHealth || actor->isRunning(kBehaviourPairedPlayer)) return false;

    // The template's pickup's values (0x1024A530, 0x100D9000): the heal set through the actor's
    // vt+0xE0 (not the head's, notified)
    bool lower = false;
    f32 ratio = 0;
    MathCurve* proba = nullptr;

    if (inventory_ && inventory_->templateHeal(type, &ratio, &proba)) {
        if (type == kItemRavenRatFood211 || type == kItemRavenRatFood212 || type == kItemRavenRatFood213) {
            // 0x101695C0: m_Pickable_HealProba at the random table's next value (MTH_FloatCurve)
            const f32 randomHeal = evalCurve(proba, g_zd_RandomTable.next(), 0.0f);
            lower = randomHeal < 0.0f;
            f32 healed = health + randomHeal;
            if (maxHealth - healed < 0.0f) healed = maxHealth;
            actor->healthSet(healed, false, true);
        } else {
            const f32 healed = health + maxHealth * ratio;
            actor->healthSet(maxHealth - healed < 0.0f ? maxHealth : healed, false, true);  // 0x10006C80: the lower
        }
    }

    // Its sounds: the puppet's next item (the actor's vt+0x9C) after the item played (vt+0x90),
    // which the puppet keeps; (0x102E1280(0x19 / 0x1A / 0x1B): the statistics, [I] not mirrored)
    i32 item = 0;
    i32 next = 0;

    switch (type) {
        case kItem201:
        case kItemFirstAidKit:
        case kItemSmallMedikit:
            item = kHealSoundBandage;
            next = kHealNextBandage;
            break;
        case kItemFood204:
        case kItemFood206:
            item = kHealSoundFood;
            next = kHealNextFood;
            break;
        case kItemFood205:
        case kItemFood207:
        case kItemFood208:
            item = kHealSoundDrink;
            next = kHealNextFood;
            break;
        case kItemRavenRatFood211:
        case kItemRavenRatFood212:
        case kItemRavenRatFood213:
            item = kHealSoundFood;
            next = lower ? kHealNextHurt : kHealNextFood;
            break;
        default:
            return true;
    }

    actor->playAfter(next, 1, item);
    actor->playItem(item, 0);
    return true;
}

void AppInventory::consume(Slot& slot, i32 n) {
    // 0x101F9580 (the entry within the application's arrays: always here)
    slot.count -= n;
    if (slot.count < 0) slot.count = 0;
    if (slot.count == 0) slot = Slot{};
}

i32 AppInventory::hotkeyHolding(i32 slot) const {
    // 0x101F69A0
    for (i32 i = 0; i < kHotkeyCount; i++) {
        if (hotkeys_[i] == slot) return hotkeys_[i];
    }

    return -1;
}

namespace {

// The words of the screen that the medicine's write reaches (docs/known-bugs.md #107): word i is at +0x894 + 4 i,
// named for the member it is. The four hotkeys, their types and their counts come first, then the screen's own
enum HotkeyWord : i32 {
    kWordHotkeys = 0,  // 0..3
    kWordHotkeyTypes = 4,  // 4..7
    kWordHotkeyCounts = 8,  // 8..11
    kWordQuickBlink = 12,
    kWordQuickBlinkTimer = 13,
    kWordTarget = 14,
    kWordLootTarget = 15,
    kWordIntoBag = 16,  // the low byte intoBag_, the next intoHolster_
    kWordPressTime = 17,
    kWordDragScale = 18,
    kWordElementsMade = 19,
    kWordElementsWait = 20,
    kWordStack = 21,
    kWordEquipped = 22,
    kWordCurrentType = 23,
    kWordCurrentSlot = 24,
    kWordForward = 25,
    kWordAlphaTarget = 26,
    kWordAlpha = 27,
    kWordUnused = 28,  // +0x904: nothing reads it
    kWordYOffset = 29,
};

// A word's low byte is a flag, the next byte a second flag
constexpr i32 kByteMask = 0xFF;
constexpr i32 kByteBits = 8;

}  // namespace

void AppInventory::hotkeyWordSet(i32 i, i32 value) {
    // 0x101F8B30's write at +0x894 + 4 i (docs/known-bugs.md #107). The words past the hotkeys' array
    // are the screen's own members (the offsets above; a float's bits, a flag's low byte)
    if (i < 0) return;
    const auto bits = [](i32 word) { return std::bit_cast<f32>(word); };

    switch (i) {
        case kWordHotkeys:
        case kWordHotkeys + 1:
        case kWordHotkeys + 2:
        case kWordHotkeys + 3:
            hotkeys_[i] = value;  // +0x894
            return;
        case kWordHotkeyTypes:
        case kWordHotkeyTypes + 1:
        case kWordHotkeyTypes + 2:
        case kWordHotkeyTypes + 3:
            hotkeyTypes_[i - kWordHotkeyTypes] = value;  // +0x8A4
            return;
        case kWordHotkeyCounts:
        case kWordHotkeyCounts + 1:
        case kWordHotkeyCounts + 2:
        case kWordHotkeyCounts + 3:
            hotkeyCounts_[i - kWordHotkeyCounts] = value;  // +0x8B4
            return;
        case kWordQuickBlink:
            quickBlink_ = value;  // +0x8C4
            return;
        case kWordQuickBlinkTimer:
            quickBlinkTimer_ = bits(value);  // +0x8C8
            return;
        case kWordTarget:
            target_ = value;  // +0x8CC
            return;
        case kWordLootTarget:
            lootTarget_ = value;  // +0x8D0
            return;
        case kWordIntoBag:  // +0x8D4
            intoBag_ = (value & kByteMask) != 0;
            intoHolster_ = ((value >> kByteBits) & kByteMask) != 0;
            return;
        case kWordPressTime:
            pressTime_ = bits(value);  // +0x8D8
            return;
        case kWordDragScale:
            dragScale_ = bits(value);  // +0x8DC
            return;
        case kWordElementsMade:
            elementsMade_ = (value & kByteMask) != 0;  // +0x8E0
            return;
        case kWordElementsWait:
            elementsWait_ = value;  // +0x8E4
            return;
        case kWordStack:
            stack_ = value;  // +0x8E8
            return;
        case kWordEquipped:
            equipped_ = value;  // +0x8EC
            return;
        case kWordCurrentType:
            currentType_ = value;  // +0x8F0
            return;
        case kWordCurrentSlot:
            currentSlot_ = value;  // +0x8F4
            return;
        case kWordForward:
            forward_ = (value & kByteMask) != 0;  // +0x8F8
            return;
        case kWordAlphaTarget:
            alphaTarget_ = bits(value);  // +0x8FC
            return;
        case kWordAlpha:
            alpha_ = bits(value);  // +0x900
            return;
        case kWordUnused:
            return;  // +0x904: nothing reads it
        case kWordYOffset:
            yOffset_ = bits(value);  // +0x908
            return;
        default:
            return;
    }
}

void AppInventory::dragCancel() {
    // 0x101F9400
    if (dragged_ == -1) return;
    draggedItem_ = Slot{};
    dragged_ = -1;
    dragEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x9AC
    dropEnded_ = false;  // +0x838
    dropEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x83C
}

}  // namespace Rabbids
