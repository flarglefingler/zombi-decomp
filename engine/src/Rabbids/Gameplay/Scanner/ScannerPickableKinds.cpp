#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"

#include <bit>

#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Doors/DoorBlocker.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Missions/Mission.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"

// ScannerPickableKinds (source): the rest of rabbids::ScannerPickable (hash 0x6BCC1851) that depends on what the
// pickable is, and the minimap objective, rabbids::MiniMap_Objective (hash 0x299AA557, registration 0x101F03C0,
// factory 0x101F0380 -> 0x101DED40, a ScannerPickable of type 0x56). In this file, in this order: the scan's result
// (0x101DFB80, the CCTV hubs' 0x101DF500 and 0x101E04B0, the door hack 0x101E05D0), the pickable's type from the
// object's other AI instances (0x101E08D0 with the item table, the loot table 0x101D5B10, the key cards 0x101E0520)
// and MiniMap_Objective (its callbacks ApplyOn_CB 0x101F00E0 / ApplyOff_CB 0x101F00B0, start 0x101F01E0).
// Was: scanner_pickable_result.cpp (the result), scanner_pickable_type.cpp (the item types), MiniMap_Objective.cpp
// (the minimap objective), in that order; the header is the old MiniMap_Objective.h.
// Docs: docs/gameplay/scanner.md 2 and 4, docs/gameplay/minimap.md.

namespace Rabbids {

namespace {

// The marker icon of a CCTV camera's arrow, pointing at its hub (0x101DEE20, 0x102889A0)
constexpr i32 kIconCctvArrow = 9;

// The scanner's tools event: a zombie lit green by the analysis (scannerLog's first argument)
constexpr i32 kLogVirucideLit = 7;

// The scan's highlight: the target's visuals' material animation group, switched off by a scan that is not
// persistent (0x10010E20(target, -1, 0x33, 0, 0))
constexpr i64 kScanHighlightGroup = 0x33;

// A zombie carrier lit green: its Shape_Manager's channels 0x20 (the Virucide layer) and 0x21 (the head's),
// on in every region (0x1027B550(..., 1, 0x7F); docs/gameplay/scanner.md 4.1)
constexpr i32 kVirucideLayerChannel = 0x20;
constexpr i32 kVirucideHeadChannel = 0x21;
constexpr u32 kAllRegions = 0x7F;

// The Prepper pad's level that Dee's cypher raises it to when below (0x1019A820(4))
constexpr i32 kPadLevelDeeCypher = 4;

}  // namespace

// rabbids::ScannerPickable's analysis results (0x101DFB80, 0x101E05D0; docs/gameplay/scanner.md 4).
void ScannerPickable::relatedMiniMapAdd(OBJ* ghost) {
    // 0x101E0380
    if (ghost) m_CCTVHubRelatedMiniMaps.push_back(ghost->saveKeyGet());
}

void ScannerPickable::relatedMiniMapsReveal() {
    // 0x101E04B0
    for (u32 key : m_CCTVHubRelatedMiniMaps)
        if (OBJ* levelObject = g_ai_EngineInterface->levelObjectGet(key))
            if (NavGeometryGhost* ghost = instanceOf<NavGeometryGhost>(levelObject))
                ghost->visibleSet(true);  // 0x1001B050, 0x1010BFE0
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapFloorReveal(!revealWithoutBlink_);  // 0x102DC030
        playerManager->minimapFloorsChangedSet(true);
    }
}

bool ScannerPickable::result(OBJ* target) {
    // 0x101DFB80
    DRCManager* drcManager = DRCManager::instance();
    auto* scanner = drcManager ? dynamic_cast<APPAim*>(drcManager->applicationAt(DRCManager::kAim)) : nullptr;
    if (!scanner) return false;
    scanner->levelsUpdate();  // 0x101DCFF0
    if (!GameManager::instance()) return false;
    const i32 type = m_type;

    // Not persistent: the target's visuals' material animation group 0x33 off (0x10010E20(target,
    // −1, 0x33, 0, 0): the scan's highlight)
    if (!m_persistant) matAnimGroupEnable(target, -1, kScanHighlightGroup, false, false);
    Door* door = target ? instanceOf<Door>(target) : nullptr;  // 0x100A6800
    if (scanner->doorHackingDevice(this)) {
        // The door hacking device (0x101DB2D0): a door (0x1A), its locks off (0x10155F40)
        m_type = kDoor;
        if (door) door->locksOff();
        return true;
    }

    if (!APPAim::blockerType(type)) {
        switch (type) {
            case kZombie: {
                // The target's rabbids::Puppet (0x10140E70; the target is the body puppet's object) whose
                // actor (+0xBC) carries the virucide (0x100974D0): its object's Shape_Manager (0x100717C0)
                // channels 0x20 and 0x21 on (0x1027B550(…, 1, 0x7F)), the carrier lit green
                Puppet* body = target ? instanceOf<Puppet>(target) : nullptr;
                const BunnyActor* carrier = body ? dynamic_cast<const BunnyActor*>(body->entity()) : nullptr;
                if (carrier && carrier->virucide())
                    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
                        shapes->channelSet(kVirucideLayerChannel, true, kAllRegions);
                        shapes->channelSet(kVirucideHeadChannel, true, kAllRegions);
                        scannerLog(kLogVirucideLit, carrier->object, 1);  // (tools)
                    }

                break;
            }
            case kLoot:
                // A loot's (0x101D4860, 0x1017FBF0): [I] the containers aren't mirrored
                break;
            case kCctvHub: {
                // A CCTV camera: with the scanner's m_Display_CCTV_Camera_Arrow and its hub (m_CCTVCameraHub,
                // 0x10093A60) a scanner pickable not analysed, the target's marker 9 (0x101DEE20, 0x102889A0)
                // pointing at m_FakeCCTVCameraHub when that resolves (0x1001E210), else at the hub, with
                // their specific floors (+0x80 with +0x7C); then the hub's check (0x101DF500)
                const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                OBJ* hub = m_CCTVCameraHub ? g_ai_EngineInterface->levelObjectGet(m_CCTVCameraHub) : nullptr;
                const ScannerPickable* hubPickable = hub ? instanceOf<ScannerPickable>(hub) : nullptr;  // 0x1001B0F0

                if (scanner->displayCctvArrow() && hubPickable && !hubPickable->analysed()) {
                    OBJ* fake =
                        m_FakeCCTVCameraHub ? g_ai_EngineInterface->levelObjectGet(m_FakeCCTVCameraHub) : nullptr;
                    GameManager::Marker marker;

                    marker.object = target ? ai.OBJ_ObjRefGet(target) : nullptr;
                    marker.kind = kIconCctvArrow;
                    marker.target = ai.OBJ_ObjRefGet(fake ? fake : hub);
                    if (m_Use_Specific_MiniMap_Floor) marker.floor = m_Specific_MiniMap_Floor_ID;
                    if (hubPickable->useSpecificFloor()) marker.targetFloor = hubPickable->specificFloor();
                    GameManager::instance()->markerAdd(marker);
                }

                hubCheck();  // 0x101DF500
                return true;
            }
            case kCctvHubAnalysed: {
                // A CCTV hub: with the players list (DAT_103952F4) whose time (+0x1110) isn't above 1,
                // nothing (false); else the hub off its objectives (0x101E11E0); the game manager's
                // CCTV cameras' marker pointing at it removed (0x10289280); its floors revealed on the
                // minimap (0x101E04B0)
                if (PlayerManager* playerManager = PlayerManager::instance()) {
                    if (playerManager->minimapTime() <= 1.0f) return false;
                    playerManager->minimapObjectiveRemove(target);
                }

                GameManager::instance()->markerRemoveTarget(target);
                relatedMiniMapsReveal();
                return true;
            }
            case kDeeCypher:
                // With the players list and the game player 0 (0x10024240(0)), its Prepper pad level
                // raised to 4 when below (0x1019A070, 0x1019A820(4))
                if (PlayerManager* playerManager = PlayerManager::instance())
                    if (Player* player = playerManager->player(0); player && player->drcLevel < kPadLevelDeeCypher) {
                        player->drcLevelSet(kPadLevelDeeCypher);
                        return true;
                    }

                break;
            default:
                break;
        }
    } else if (type == kDoorHack) {
        // A door's hack (0x101E05D0): its locks armed for the Prepper (the DoorBlocker's 0x1016D120)
        if (door) {
            doorHackArm(*door);
            return true;
        }
    } else if (door && type == kDoor && state_ == kAnalysed && door->openOrHidden()) {
        // An open door analysed: no longer persistent (0x100A7580)
        m_persistant = false;
        return true;
    }

    return true;
}

void ScannerPickable::hubCheck() {
    // 0x101DF500
    OBJ* hub = m_CCTVCameraHub ? g_ai_EngineInterface->levelObjectGet(m_CCTVCameraHub) : nullptr;
    ScannerPickable* hubPickable = hub ? instanceOf<ScannerPickable>(hub) : nullptr;  // 0x1001B0F0
    if (!hubPickable || hubPickable->scanKnown()) return;

    // 0x101E0440: its related cameras known
    u32 known = 0;
    for (u32 key : hubPickable->m_CCTVHubRelatedCameras)
        if (OBJ* levelObject = g_ai_EngineInterface->levelObjectGet(key))
            if (const ScannerPickable* camera = instanceOf<ScannerPickable>(levelObject); camera && camera->scanKnown())
                known++;
    if (known != hubPickable->m_CCTVHubRelatedCameras.size()) return;
    if (MiniMap_Objective* objective = instanceOf<MiniMap_Objective>(hub))  // 0x1001AFB0
        if (PlayerManager* playerManager = PlayerManager::instance())
            playerManager->minimapObjectiveAdd(hub, objective);  // 0x101E0630
}

void ScannerPickable::doorHackArm(Door& door) {
    // 0x101E05D0: each active lock (0x1016CFE0) armed (0x1016D120: a hack lock's only)
    door.locksHackArm();
}

// rabbids::ScannerPickable's type, from the object's other AI instances (0x101E08D0;
// docs/gameplay/scanner.md 2).
namespace {

constexpr f32 bits(u32 bitPattern) { return std::bit_cast<f32>(bitPattern); }

// The inventory item types (docs/gameplay/inventory.md 2.1; a pickup's m_Pickable_InventoryType), the ones the
// scanner's table (0x101E08D0) and the key cards (0x101E0520) name. Decimal numbers are the docs' for them.
constexpr i32 kItemHandgun = 1;                  // PFB_Pick_Weapon_Handgun
constexpr i32 kItemShotgun = 2;
constexpr i32 kItemCrossbow = 4;
constexpr i32 kItemUmp45 = 0xB;
constexpr i32 kItemMp5 = 0xC;
constexpr i32 kItemDesertEagle = 0xD;
constexpr i32 kItemP226 = 0xE;
constexpr i32 kItemDoubleBarrelledShotgun = 0xF;
constexpr i32 kItemBenelliM4 = 0x10;
constexpr i32 kItemLeeEnfield = 0x11;
constexpr i32 kItemRemington770 = 0x12;
constexpr i32 kItemAk47 = 0x13;
constexpr i32 kItemSa80a2 = 0x14;
constexpr i32 kItemGrenade = 0x51;               // 81
constexpr i32 kItemMolotov = 0x52;               // 82
constexpr i32 kItemFlare = 0x55;                 // 85
constexpr i32 kItemHandgunAmmo = 0x65;           // 101, PFB_Pick_Ammo_Handgun
constexpr i32 kItemShotgunAmmo = 0x66;           // 102
constexpr i32 kItemCrossbowAmmo = 0x68;          // 104
constexpr i32 kItemSmgAmmo = 0x6A;               // 106
constexpr i32 kItemAssaultRifleAmmo = 0x6B;      // 107
constexpr i32 kItemMagnumAmmo = 0x6C;            // 108
constexpr i32 kItemCarbineAmmo = 0x6D;           // 109
constexpr i32 kItemTurretAmmo = 0x6E;            // 110
constexpr i32 kItem201 = 0xC9;                   // [I] untraced: the docs name 202 and 203 only
constexpr i32 kItemFirstAidKit = 0xCA;           // 202
constexpr i32 kItemSmallMedikit = 0xCB;          // 203
constexpr i32 kItemFood204 = 0xCC;               // 204..208: food
constexpr i32 kItemFood205 = 0xCD;
constexpr i32 kItemFood206 = 0xCE;
constexpr i32 kItemFood207 = 0xCF;
constexpr i32 kItemFood208 = 0xD0;
constexpr i32 kItemRavenRatFood211 = 0xD3;       // 211..213: raven and rat food
constexpr i32 kItemRavenRatFood212 = 0xD4;
constexpr i32 kItemRavenRatFood213 = 0xD5;
constexpr i32 kItem302 = 0x12E;                  // [I] untraced: a throwable counted per stack with no prefab
constexpr i32 kItemMineTrap = 0x12F;             // 303
constexpr i32 kItemWeaponPerk451 = 0x1C3;        // 451..456: the weapon perks
constexpr i32 kItemWeaponPerk452 = 0x1C4;
constexpr i32 kItemWeaponPerk453 = 0x1C5;
constexpr i32 kItemWeaponPerk454 = 0x1C6;
constexpr i32 kItemWeaponPerk455 = 0x1C7;
constexpr i32 kItemWeaponPerk456 = 0x1C8;
constexpr i32 kItemLockPickKit = 0x1F8;          // 504
constexpr i32 kItemKeyCard506 = 0x1FA;           // a key card (docs/gpe/doors.md: 506, 517, 523..526, 535)
constexpr i32 kItem512 = 0x200;                  // [I] untraced
constexpr i32 kItem513 = 0x201;                  // [I] untraced
constexpr i32 kItem514 = 0x202;                  // [I] untraced
constexpr i32 kItem515 = 0x203;                  // [I] untraced: the door lock's key card (kDoorKeyCard)
constexpr i32 kItemLostMissionItems = 0x204;     // 516
constexpr i32 kItemKeyCard517 = 0x205;           // a code card (cardCode)
constexpr i32 kItemPrepperPad = 0x208;           // 520
constexpr i32 kItemWorkbenchPrepperPad = 0x209;  // 521
constexpr i32 kItemUsbKey = 0x20A;               // 522
constexpr i32 kItemKeyCard523 = 0x20B;
constexpr i32 kItemKeyCard524 = 0x20C;
constexpr i32 kItemKeyCard525 = 0x20D;
constexpr i32 kItemKeyCard526 = 0x20E;
constexpr i32 kItem527 = 0x20F;                  // [I] untraced
constexpr i32 kItem528 = 0x210;
constexpr i32 kItem529 = 0x211;
constexpr i32 kItem530 = 0x212;
constexpr i32 kItem531 = 0x213;
constexpr i32 kItemBackpackLittle = 0x214;       // 532..534: the backpacks
constexpr i32 kItemBackpackMedium = 0x215;
constexpr i32 kItemBackpackBig = 0x216;
constexpr i32 kItemKeyCard535 = 0x217;           // a key card (kDoorKeyCardQuest)
constexpr i32 kItem536 = 0x218;
constexpr i32 kItem601 = 0x259;

// The table's halves (0x101E08D0): the items below kItemTableSplit are the weapons, their ammunition, the food, the
// medikits and the throwables; those from it up to kItemTableEnd are the mine trap, the perks and the quest items
constexpr i32 kItemTableSplit = 0x12F;
constexpr i32 kItemTableEnd = 0x25A;

// The scanner types of the pickups (0x101E08D0's table). [I] Named by the items that map to them:
// docs/gameplay/scanner.md 2 calls 0x22..0x28 the ammunition and 0x29..0x2F the weapons, but the table gives 0x22
// to the handguns (item 1) and 0x29 to the handgun ammunition (item 0x65), and so on.
constexpr i32 kPickupItem512 = 0xF;
constexpr i32 kPickupItem513 = 0x11;
constexpr i32 kPickupItem514 = 0x13;
constexpr i32 kPickupItem515 = 0x15;
constexpr i32 kPickupKeyCard506 = 0x17;
constexpr i32 kPickupLockPickKit = 0x19;
constexpr i32 kPickupFood = 0x1F;
constexpr i32 kPickupMedikit = 0x20;
constexpr i32 kPickupHandgun = 0x22;
constexpr i32 kPickupMagnum = 0x23;
constexpr i32 kPickupShotgun = 0x24;
constexpr i32 kPickupRifle = 0x25;
constexpr i32 kPickupCrossbow = 0x26;
constexpr i32 kPickupSmg = 0x27;
constexpr i32 kPickupAssaultRifle = 0x28;
constexpr i32 kPickupHandgunAmmo = 0x29;  // also the weapon perks (the table writes 2, then the 0x65 case's 0x29)
constexpr i32 kPickupMagnumAmmo = 0x2A;
constexpr i32 kPickupShotgunAmmo = 0x2B;
constexpr i32 kPickupRifleAmmo = 0x2C;
constexpr i32 kPickupCrossbowAmmo = 0x2D;
constexpr i32 kPickupSmgAmmo = 0x2E;
constexpr i32 kPickupAssaultRifleAmmo = 0x2F;
constexpr i32 kPickupGrenade = 0x30;
constexpr i32 kPickupMolotov = 0x31;
constexpr i32 kPickupFlare = 0x32;
constexpr i32 kPickupItem302 = 0x33;
constexpr i32 kPickupMineTrap = 0x34;
constexpr i32 kPickupPrepperPad = 0x38;
constexpr i32 kPickupWorkbenchPrepperPad = 0x3A;
constexpr i32 kPickupUsbKey = 0x3B;
constexpr i32 kPickupKeyCard523 = 0x3C;
constexpr i32 kPickupKeyCard524 = 0x3D;
constexpr i32 kPickupKeyCard525 = 0x3E;
constexpr i32 kPickupKeyCard526 = 0x3F;
constexpr i32 kPickupItem527 = 0x40;
constexpr i32 kPickupItem528 = 0x41;
constexpr i32 kPickupItem529 = 0x42;
constexpr i32 kPickupItem530 = 0x43;
constexpr i32 kPickupKeyCard535 = 0x44;
constexpr i32 kPickupBackpackLittle = 0x45;
constexpr i32 kPickupBackpackMedium = 0x46;
constexpr i32 kPickupBackpackBig = 0x47;
constexpr i32 kPickupItem531 = 0x48;
constexpr i32 kPickupItem536 = 0x4A;
constexpr i32 kPickupItem601 = 0x54;

// 0x101E08D0's table of a pickup's item type (m_Pickable_InventoryType) to the scanner's type; 0 for
// one it doesn't name (then 2, the default). Its first half: the items below kItemTableSplit.
i32 lowItemType(i32 item) {
    if (item == kItem302) return kPickupItem302;

    switch (item) {
        case kItemHandgun:
        case kItemP226:
            return kPickupHandgun;
        case kItemShotgun:
        case kItemDoubleBarrelledShotgun:
        case kItemBenelliM4:
            return kPickupShotgun;
        case kItemCrossbow:
            return kPickupCrossbow;
        case kItemUmp45:
        case kItemMp5:
            return kPickupSmg;
        case kItemDesertEagle:
            return kPickupMagnum;
        case kItemLeeEnfield:
        case kItemRemington770:
            return kPickupRifle;
        case kItemAk47:
        case kItemSa80a2:
            return kPickupAssaultRifle;
        case kItemGrenade:
            return kPickupGrenade;
        case kItemMolotov:
            return kPickupMolotov;
        case kItemFlare:
            return kPickupFlare;
        case kItemHandgunAmmo:
            return kPickupHandgunAmmo;
        case kItemShotgunAmmo:
            return kPickupShotgunAmmo;
        case kItemCrossbowAmmo:
            return kPickupCrossbowAmmo;
        case kItemSmgAmmo:
            return kPickupSmgAmmo;
        case kItemAssaultRifleAmmo:
        case kItemTurretAmmo:
            return kPickupAssaultRifleAmmo;
        case kItemMagnumAmmo:
            return kPickupMagnumAmmo;
        case kItemCarbineAmmo:
            return kPickupRifleAmmo;
        case kItem201:
        case kItemFirstAidKit:
        case kItemSmallMedikit:
            return kPickupMedikit;
        case kItemFood204:
        case kItemFood205:
        case kItemFood206:
        case kItemFood207:
        case kItemFood208:
            return kPickupFood;
        case kItemRavenRatFood211:
        case kItemRavenRatFood212:
        case kItemRavenRatFood213:
            return ScannerPickable::kDestructible;
        default:
            return 0;
    }
}

// The table's second half: the items from kItemTableSplit up to kItemTableEnd
i32 highItemType(i32 item) {
    if (item == kItem601) return kPickupItem601;
    switch (item) {
        case kItemMineTrap:
            return kPickupMineTrap;

        // (2 written, then the 0x65 case's 0x29)
        case kItemWeaponPerk451:
        case kItemWeaponPerk452:
        case kItemWeaponPerk453:
        case kItemWeaponPerk454:
        case kItemWeaponPerk455:
        case kItemWeaponPerk456:
            return kPickupHandgunAmmo;
        case kItemLockPickKit:
            return kPickupLockPickKit;
        case kItemKeyCard506:
            return kPickupKeyCard506;
        case kItem512:
            return kPickupItem512;
        case kItem513:
            return kPickupItem513;
        case kItem514:
            return kPickupItem514;
        case kItem515:
            return kPickupItem515;
        case kItemLostMissionItems:
            return ScannerPickable::kLostItemsBag;
        case kItemPrepperPad:
            return kPickupPrepperPad;
        case kItemWorkbenchPrepperPad:
            return kPickupWorkbenchPrepperPad;
        case kItemUsbKey:
            return kPickupUsbKey;
        case kItemKeyCard523:
            return kPickupKeyCard523;
        case kItemKeyCard524:
            return kPickupKeyCard524;
        case kItemKeyCard525:
            return kPickupKeyCard525;
        case kItemKeyCard526:
            return kPickupKeyCard526;
        case kItem527:
            return kPickupItem527;
        case kItem528:
            return kPickupItem528;
        case kItem529:
            return kPickupItem529;
        case kItem530:
            return kPickupItem530;
        case kItem531:
            return kPickupItem531;
        case kItemBackpackLittle:
            return kPickupBackpackLittle;
        case kItemBackpackMedium:
            return kPickupBackpackMedium;
        case kItemBackpackBig:
            return kPickupBackpackBig;
        case kItemKeyCard535:
            return kPickupKeyCard535;
        case kItem536:
            return kPickupItem536;
        default:
            return 0;
    }
}

i32 itemType(i32 item) {
    if (item < kItemTableSplit) return lowItemType(item);
    if (item < kItemTableEnd) return highItemType(item);

    return 0;
}

// m_lootType (a loot callback's container type, +0x58; docs/gameplay/loot.md) in 0x101D5B10's table. [I] A loot
// type the doc does not name is named by its number.
constexpr i32 kLootType1 = 1;
constexpr i32 kLootZombieBody = 2;
constexpr i32 kLootType3 = 3;
constexpr i32 kLootSuitcase = 4;
constexpr i32 kLootMilitaryBox = 5;
constexpr i32 kLootSafeHouseChest = 6;
constexpr i32 kLootMedicalBox = 7;
constexpr i32 kLootTrashContainer = 8;
constexpr i32 kLootPreviousSurvivorBody = 9;
constexpr i32 kLootLostItemsBag = 10;
constexpr i32 kLootLocker = 11;
constexpr i32 kLootType12 = 12;
constexpr i32 kLootType13 = 13;

// A door lock's type (DoorBlocker m_LockType, +0x54; docs/gpe/doors.md)
constexpr i32 kLockPadlock = 3;
constexpr i32 kLockBarricade = 4;
constexpr i32 kLockCommode = 5;
constexpr i32 kLockBar = 6;
constexpr i32 kLockKeyCard = 7;
constexpr i32 kLockCardLock = 8;
constexpr i32 kLockDigicode = 9;
constexpr i32 kLockDrcHack = 10;

// A door's marker point (0x101E08D0): the offsets m_horizontalOffset and m_verticalOffset (m_YOffset for the
// digicode) a door's type sets, as the floats' bit patterns the DLL stores. The default door: 0.6 aside, 1.2 up.
constexpr f32 kDoorHorizontalOffset = bits(0x3F19999A);  // 0.6
constexpr f32 kDoorVerticalOffset = bits(0x3F99999A);    // 1.2

// The card lock's and the code card's: 1.15 aside, 1.3 up
constexpr f32 kCardHorizontalOffset = bits(0x3F933333);  // 1.15
constexpr f32 kCardVerticalOffset = bits(0x3FA66666);    // 1.3

// The digicode's: 1.16 aside, 1.1 up, -0.1 along the sight
constexpr f32 kDigicodeHorizontalOffset = bits(0x3F947AE1);  // 1.16
constexpr f32 kDigicodeVerticalOffset = bits(0x3F8CCCCD);    // 1.1
constexpr f32 kDigicodeYOffset = bits(0xBDCCCCCD);           // −0.1

// The DRC hack's: 1.12 aside, 1.9 up
constexpr f32 kHackHorizontalOffset = bits(0x3F8F5C29);  // 1.12
constexpr f32 kHackVerticalOffset = bits(0x3FF33333);    // 1.9

// A message's m_messageLdType 2: its m_Code is its door's digicode (0x101E08D0)
constexpr i32 kMessageCodeFromDoor = 2;

}  // namespace

i32 ScannerPickable::lootScannerType(i32 lootType) {
    // 0x101D5B10
    switch (lootType) {
        case kLootType1:
            return kContainerLootType1;
        case kLootZombieBody:
        case kLootPreviousSurvivorBody:
            return kZombie;
        case kLootType3:
            return kContainerLootType3;
        case kLootSuitcase:
            return kContainerSuitcase;
        case kLootMilitaryBox:
            return kContainerMilitaryBox;
        case kLootSafeHouseChest:
            return kContainerChest;
        case kLootMedicalBox:
            return kContainerMedicalBox;
        case kLootTrashContainer:
            return kContainerTrash;
        case kLootLostItemsBag:
            return kLostItemsBag;
        case kLootLocker:
            return kContainerLocker;
        case kLootType12:
            return kContainerLootType12;
        case kLootType13:
            return kContainerLootType13;
        default:
            return 0;
    }
}

bool ScannerPickable::cardCode(i32 item) {
    // 0x101E0520
    switch (item) {
        case kItemKeyCard506:
        case kItemKeyCard517:
        case kItemKeyCard523:
        case kItemKeyCard524:
        case kItemKeyCard525:
        case kItemKeyCard526:
            return true;
        default:
            return false;
    }
}

void ScannerPickable::classify() {
    // 0x101E08D0
    if (classified_) return;

    // A minimap objective (0x1001AFB0): 0x56, analysed, every update (the type isn't kept as classified)
    if (instanceOf<MiniMap_Objective>(object)) {
        m_type = kMiniMapObjective;
        state_ = kAnalysed;
        return;
    }

    // 0x1004EA90 asks for GPE_Raven, not GPE_Destructible_Gen.
    if (instanceOf<GPE_Raven>(object)) destructible_ = true;
    if (destructible_ || destructibleAlt_) {
        if (m_type != kDestructible && m_type != kDestructibleAlt) m_type = kDestructible;
    } else if ((door_ = instanceOf<Door>(object))) {
        // A door (0x100A6800, +0xD0): its offsets and 0x1A; the last of its active locks that's on
        // decides
        m_horizontalOffset = kDoorHorizontalOffset;
        m_verticalOffset = kDoorVerticalOffset;
        m_TvMarkerLocalOffset = {kDoorHorizontalOffset, 0.0f, kDoorVerticalOffset};
        m_type = kDoor;
        for (const DoorBlocker& lock : door_->locks()) {
            if (!lock.active() || !lock.on()) continue;  // 0x1016CFE0, +0x34
            switch (lock.type()) {
                case kLockPadlock:
                    m_type = kDoorPadlock;
                    break;
                case kLockBarricade:
                    m_type = kDoorBarricade;
                    break;
                case kLockCommode:
                    m_type = kDoorCommode;
                    break;
                case kLockBar:
                    m_type = kDoorBar;
                    break;
                case kLockKeyCard:
                    if (lock.inventoryItem() == kItem515) {
                        m_type = kDoorKeyCard;
                    } else if (ScannerPickable::cardCode(lock.inventoryItem())) {
                        m_type = kDoorCardCode;
                        m_horizontalOffset = kCardHorizontalOffset;
                        m_verticalOffset = kCardVerticalOffset;
                    } else if (lock.inventoryItem() == kItemKeyCard535) {
                        m_type = kDoorKeyCardQuest;
                    }

                    break;
                case kLockCardLock:
                    m_type = kDoorCardLock;
                    m_horizontalOffset = kCardHorizontalOffset;
                    m_verticalOffset = kCardVerticalOffset;
                    break;
                case kLockDigicode:
                    m_type = kDoorDigicode;
                    m_horizontalOffset = kDigicodeHorizontalOffset;
                    m_verticalOffset = kDigicodeVerticalOffset;
                    m_YOffset = kDigicodeYOffset;

                    break;
                case kLockDrcHack:
                    m_type = kDoorHack;
                    m_horizontalOffset = kHackHorizontalOffset;
                    m_verticalOffset = kHackVerticalOffset;
                    break;
                default:
                    break;
            }
        }
    } else if (const AI_InteractiveObjectCallback* lootCallback = instanceOf<AI_InteractiveObjectCallback>(object)) {
        // A loot callback (0x10093150, class 0x3788BB4A): its container type (+0x58, m_lootType) by
        // 0x101D5B10's table, 0 for one it doesn't name (then 2). A zombie's body (2) and the previous
        // survivor's (9) make a zombie (1): Zombie_Actor's own m_type is 9
        m_type = lootScannerType(lootCallback->lootType());
    } else if (const PickableObject* pickup = instanceOf<PickableObject>(object)) {
        // A pickup (0x100D9000): its item's type, 0 for one the table doesn't name
        m_type = itemType(pickup->inventoryType());
    }

    if (m_type == 0) m_type = kDefault;
    if (m_type == kMessage) {
        // A message: persistent; an m_messageLdType 2 one takes m_Code from m_CodeDoor's door's
        // digicode (its type-9 locks' m_Digicode_UnlockNumber, +0x68)
        m_persistant = true;
        if (m_messageLdType == kMessageCodeFromDoor && m_CodeDoor)
            if (OBJ* codeDoorObject = g_ai_EngineInterface->levelObjectGet(m_CodeDoor))
                if (const Door* codeDoor = instanceOf<Door>(codeDoorObject))
                    for (const DoorBlocker& lock : codeDoor->locks())
                        if (lock.type() == kLockDigicode) m_Code = lock.digicodeUnlockNumber();
    }

    if (m_type == kCctvHub && m_CCTVCameraHub) {
        // A CCTV camera adds itself to its hub's m_CCTVHubRelatedCameras (0x101E02C0)
        if (OBJ* hubObject = g_ai_EngineInterface->levelObjectGet(m_CCTVCameraHub))
            if (ScannerPickable* hub = instanceOf<ScannerPickable>(hubObject))
                hub->m_CCTVHubRelatedCameras.push_back(object->saveKeyGet());
    }

    classified_ = true;
}

MiniMap_Objective::MiniMap_Objective(const reflx::View& values) : ScannerPickable(values) {
    // 0x101F0380 with the reflected fields (0x101F03C0)
    Tuning tuning(values, kClassName);
    m_mission_enumID = enumValue(values, "m_mission_enumID");
    m_objective_enumID = enumValue(values, "m_objective_enumID");
    m_icon = tuning.i("m_icon");
    m_CircleRadius = tuning.f("m_CircleRadius");
    tvDisplayOn_ = tuning.b("mb_TV_Display_ON");
    m_TV_Display_Z_Offset = tuning.f("m_TV_Display_Z_Offset");
    m_Use_Specific_MiniMap_Floor = tuning.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = tuning.i("m_Specific_MiniMap_Floor_ID");
}

namespace {

// The hooks' (0x101F00E0, 0x101F00B0: the instance from the AI modifier)
void callbackApplyOn(ai::Model* model) {
    if (auto* objective = dynamic_cast<MiniMap_Objective*>(model)) objective->applyOn();
}

void callbackApplyOff(ai::Model* model) {
    if (auto* objective = dynamic_cast<MiniMap_Objective*>(model)) objective->applyOff();
}

}  // namespace

void MiniMap_Objective::applyOn() {
    // 0x101F01B0
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->minimapObjectiveAdd(object, this);
}

void MiniMap_Objective::applyOff() {
    // 0x101F0180
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->minimapObjectiveRemove(object);
}

void MiniMap_Objective::start() {
    // 0x101F01E0 (the base's start, 0x101FFEF0, nothing)
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    applyOn();  // (with the players list: 0x101E0630)
    bool apply = true;
    if (MissionManager* missionManager = MissionManager::instance()) {
        if (s_objective* objective = missionManager->objective(missionEnumId(), objectiveEnumId())) {
            objective->marker = g_AIFunctionTable->OBJ_ObjRefGet(object);  // +0x3C (+0x40 DAT_1038245C)
            apply = objective->active;  // +0x38
        } else {
            // Without that objective, applied when the manager's generic objectives (+0x58,
            // 0x102E6B00) have m_objective_enumID
            apply = missionManager->genericObjective(objectiveEnumId()) != nullptr;
        }
    }

    if (m_Use_Specific_MiniMap_Floor)
        ScannerPickable::floorSet(m_Specific_MiniMap_Floor_ID);  // 0x101E1F90 (+0x110, +0x114 the same)
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
}

namespace {

i32 applyOn(ai::Model* model, const reflx::MethodParams*) {
    // 0x101F00E0 -> 0x101F01B0: with the players list (DAT_103952F4), on its minimap objectives
    // (0x101E0630); 1
    callbackApplyOn(model);
    return 1;
}

i32 applyOff(ai::Model* model, const reflx::MethodParams*) {
    // 0x101F00B0 -> 0x101F0180: with the players list, off them (0x101E11E0); 1
    callbackApplyOff(model);
    return 1;
}

// The class's methods: {name, hash (the registrator fills it), unused, function}
reflx::Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &applyOn},  // 0x101F00E0
    {"ApplyOff_CB", 0, 0, &applyOff},  // 0x101F00B0
};

}  // namespace

void MiniMap_Objective::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

bool MiniMap_Objective::hiddenByLostItems() const {
    // 0x101BCE00 (the save manager's +0xBF8 is the count of its lost-items records), 0x102E6C50, 0x102E6B40
    Universe* universe = Universe::instance();
    if (!universe || !universe->saves().hasLostItems()) return false;
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager || !missionManager->activeWithGenericObjective()) return false;
    const s_mission* mission = missionManager->mission(m_mission_enumID);

    return mission && mission->hasGenericObjective && m_objective_enumID != kGetBackLostItemsObjective;
}

}  // namespace Rabbids
