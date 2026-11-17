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

// ScannerPickableKinds (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   scanner_pickable_result.cpp     (no class of its own)
//   scanner_pickable_type.cpp         (no class of its own)
//   MiniMap_Objective.cpp                 (no class of its own)

namespace Rabbids {

// rabbids::ScannerPickable's analysis results (0x101DFB80, 0x101E05D0; docs/gameplay/scanner.md 4).
void ScannerPickable::relatedMiniMapAdd(OBJ* ghost) {
    // 0x101E0380
    if (ghost) m_CCTVHubRelatedMiniMaps.push_back(ghost->saveKeyGet());
}

void ScannerPickable::relatedMiniMapsReveal() {
    // 0x101E04B0
    for (u32 key : m_CCTVHubRelatedMiniMaps)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(key))
            if (NavGeometryGhost* g = instanceOf<NavGeometryGhost>(o)) g->visibleSet(true);  // 0x1001B050, 0x1010BFE0
    if (PlayerManager* pm = PlayerManager::instance()) {
        pm->minimapFloorReveal(!flagE7_);  // 0x102DC030
        pm->minimapFloorsChangedSet(true);
    }
}

bool ScannerPickable::result(OBJ* target) {
    // 0x101DFB80
    DRCManager* drc = DRCManager::instance();
    auto* scanner = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
    if (!scanner) return false;
    scanner->levelsUpdate();  // 0x101DCFF0
    if (!GameManager::instance()) return false;
    const i32 type = m_type;

    // Not persistent: the target's visuals' material animation group 0x33 off (0x10010E20(target,
    // −1, 0x33, 0, 0): the scan's highlight)
    if (!m_persistant) matAnimGroupEnable(target, -1, 0x33, false, false);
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
                        shapes->channelSet(0x20, true, 0x7F);
                        shapes->channelSet(0x21, true, 0x7F);
                        scannerLog(7, carrier->object, 1);  // (tools)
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
                    GameManager::Marker m;

                    m.object = target ? ai.OBJ_ObjRefGet(target) : nullptr;
                    m.kind = 9;
                    m.target = ai.OBJ_ObjRefGet(fake ? fake : hub);
                    if (m_Use_Specific_MiniMap_Floor) m.floor = m_Specific_MiniMap_Floor_ID;
                    if (hubPickable->useSpecificFloor()) m.targetFloor = hubPickable->specificFloor();
                    GameManager::instance()->markerAdd(m);
                }

                hubCheck();  // 0x101DF500
                return true;
            }
            case kCctvHubAnalysed: {
                // A CCTV hub: with the players list (DAT_103952F4) whose time (+0x1110) isn't above 1,
                // nothing (false); else the hub off its objectives (0x101E11E0); the game manager's
                // CCTV cameras' marker pointing at it removed (0x10289280); its floors revealed on the
                // minimap (0x101E04B0)
                if (PlayerManager* pm = PlayerManager::instance()) {
                    if (pm->minimapTime() <= 1.0f) return false;
                    pm->minimapObjectiveRemove(target);
                }

                GameManager::instance()->markerRemoveTarget(target);
                relatedMiniMapsReveal();
                return true;
            }
            case 0x4D:
                // With the players list and the game player 0 (0x10024240(0)), its Prepper pad level
                // raised to 4 when below (0x1019A070, 0x1019A820(4))
                if (PlayerManager* pm = PlayerManager::instance())
                    if (Player* p = pm->player(0); p && p->drcLevel < 4) {
                        p->drcLevelSet(4);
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
    ScannerPickable* p = hub ? instanceOf<ScannerPickable>(hub) : nullptr;  // 0x1001B0F0
    if (!p || p->scanKnown()) return;

    // 0x101E0440: its related cameras known
    u32 known = 0;
    for (u32 key : p->m_CCTVHubRelatedCameras)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(key))
            if (const ScannerPickable* c = instanceOf<ScannerPickable>(o); c && c->scanKnown()) known++;
    if (known != p->m_CCTVHubRelatedCameras.size()) return;
    if (MiniMap_Objective* objective = instanceOf<MiniMap_Objective>(hub))  // 0x1001AFB0
        if (PlayerManager* pm = PlayerManager::instance()) pm->minimapObjectiveAdd(hub, objective);  // 0x101E0630
}

void ScannerPickable::doorHackArm(Door& door) {
    // 0x101E05D0: each active lock (0x1016CFE0) armed (0x1016D120: a hack lock's only)
    door.locksHackArm();
}

// rabbids::ScannerPickable's type, from the object's other AI instances (0x101E08D0;
// docs/gameplay/scanner.md 2).
namespace {

f32 bits(u32 b) { return std::bit_cast<f32>(b); }

// 0x101E08D0's table of a pickup's item type (m_Pickable_InventoryType) to the scanner's type; 0 for
// one it doesn't name (then 2, the default)
i32 itemType(i32 item) {
    if (item < 0x12F) {
        if (item == 0x12E) return 0x33;
        switch (item) {
            case 1:
            case 0xE:
                return 0x22;
            case 2:
            case 0xF:
            case 0x10:
                return 0x24;
            case 4:
                return 0x26;
            case 0xB:
            case 0xC:
                return 0x27;
            case 0xD:
                return 0x23;
            case 0x11:
            case 0x12:
                return 0x25;
            case 0x13:
            case 0x14:
                return 0x28;
            case 0x51:
                return 0x30;
            case 0x52:
                return 0x31;
            case 0x55:
                return 0x32;
            case 0x65:
                return 0x29;
            case 0x66:
                return 0x2B;
            case 0x68:
                return 0x2D;
            case 0x6A:
                return 0x2E;
            case 0x6B:
            case 0x6E:
                return 0x2F;
            case 0x6C:
                return 0x2A;
            case 0x6D:
                return 0x2C;
            case 0xC9:
            case 0xCA:
            case 0xCB:
                return 0x20;
            case 0xCC:
            case 0xCD:
            case 0xCE:
            case 0xCF:
            case 0xD0:
                return 0x1F;
            case 0xD3:
            case 0xD4:
            case 0xD5:
                return ScannerPickable::kDestructible;
            default:
                return 0;
        }
    }

    if (item < 0x25A) {
        if (item == 0x259) return 0x54;
        switch (item) {
            case 0x12F:
                return 0x34;

            // (2 written, then the 0x65 case's 0x29)
            case 0x1C3:
            case 0x1C4:
            case 0x1C5:
            case 0x1C6:
            case 0x1C7:
            case 0x1C8:
                return 0x29;
            case 0x1F8:
                return 0x19;
            case 0x1FA:
                return 0x17;
            case 0x200:
                return 0xF;
            case 0x201:
                return 0x11;
            case 0x202:
                return 0x13;
            case 0x203:
                return 0x15;
            case 0x204:
                return 0x21;
            case 0x208:
                return 0x38;
            case 0x209:
                return 0x3A;
            case 0x20A:
                return 0x3B;
            case 0x20B:
                return 0x3C;
            case 0x20C:
                return 0x3D;
            case 0x20D:
                return 0x3E;
            case 0x20E:
                return 0x3F;
            case 0x20F:
                return 0x40;
            case 0x210:
                return 0x41;
            case 0x211:
                return 0x42;
            case 0x212:
                return 0x43;
            case 0x213:
                return 0x48;
            case 0x214:
                return 0x45;
            case 0x215:
                return 0x46;
            case 0x216:
                return 0x47;
            case 0x217:
                return 0x44;
            case 0x218:
                return 0x4A;
            default:
                return 0;
        }
    }

    return 0;
}

}  // namespace

i32 ScannerPickable::lootScannerType(i32 lootType) {
    // 0x101D5B10
    switch (lootType) {
        case 1:
            return 0x1C;
        case 2:
        case 9:
            return kZombie;
        case 3:
            return 8;
        case 4:
            return 6;
        case 5:
            return 5;
        case 6:
            return 0x1D;
        case 7:
            return 7;
        case 8:
            return 0x1B;
        case 10:
            return 0x21;
        case 11:
            return 0x39;
        case 12:
            return 0x55;
        case 13:
            return 9;
        default:
            return 0;
    }
}

bool ScannerPickable::cardCode(i32 item) {
    // 0x101E0520
    switch (item) {
        case 0x1FA:
        case 0x205:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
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
        m_horizontalOffset = bits(0x3F19999A);  // 0.6
        m_verticalOffset = bits(0x3F99999A);  // 1.2
        m_TvMarkerLocalOffset = {bits(0x3F19999A), 0.0f, bits(0x3F99999A)};
        m_type = kDoor;
        for (const DoorBlocker& l : door_->locks()) {
            if (!l.active() || !l.on()) continue;  // 0x1016CFE0, +0x34
            switch (l.type()) {
                case 3:
                    m_type = 0x18;
                    break;
                case 4:
                    m_type = 0x37;
                    break;
                case 5:
                    m_type = 0x35;
                    break;
                case 6:
                    m_type = 0x36;
                    break;
                case 7:
                    if (l.inventoryItem() == 0x203) {
                        m_type = 0x14;
                    } else if (ScannerPickable::cardCode(l.inventoryItem())) {
                        m_type = 0x16;
                        m_horizontalOffset = bits(0x3F933333);  // 1.15
                        m_verticalOffset = bits(0x3FA66666);  // 1.3
                    } else if (l.inventoryItem() == 0x217) {
                        m_type = 0x53;
                    }

                    break;
                case 8:
                    m_type = 0x12;
                    m_horizontalOffset = bits(0x3F933333);
                    m_verticalOffset = bits(0x3FA66666);
                    break;
                case 9:
                    m_type = 0x10;
                    m_horizontalOffset = bits(0x3F947AE1);  // 1.16
                    m_verticalOffset = bits(0x3F8CCCCD);  // 1.1
                    m_YOffset = bits(0xBDCCCCCD);  // −0.1

                    break;
                case 10:
                    m_type = kDoorHack;
                    m_horizontalOffset = bits(0x3F8F5C29);  // 1.12
                    m_verticalOffset = bits(0x3FF33333);  // 1.9
                    break;
                default:
                    break;
            }
        }
    } else if (const AI_InteractiveObjectCallback* l = instanceOf<AI_InteractiveObjectCallback>(object)) {
        // A loot callback (0x10093150, class 0x3788BB4A): its container type (+0x58, m_lootType) by
        // 0x101D5B10's table, 0 for one it doesn't name (then 2). A zombie's body (2) and the previous
        // survivor's (9) make a zombie (1): Zombie_Actor's own m_type is 9
        m_type = lootScannerType(l->lootType());
    } else if (const PickableObject* p = instanceOf<PickableObject>(object)) {
        // A pickup (0x100D9000): its item's type, 0 for one the table doesn't name
        m_type = itemType(p->inventoryType());
    }

    if (m_type == 0) m_type = kDefault;
    if (m_type == 0x4B) {
        // A message: persistent; an m_messageLdType 2 one takes m_Code from m_CodeDoor's door's
        // digicode (its type-9 locks' m_Digicode_UnlockNumber, +0x68)
        m_persistant = true;
        if (m_messageLdType == 2 && m_CodeDoor)
            if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CodeDoor))
                if (const Door* d = instanceOf<Door>(o))
                    for (const DoorBlocker& l : d->locks())
                        if (l.type() == 9) m_Code = l.digicodeUnlockNumber();
    }

    if (m_type == kCctvHub && m_CCTVCameraHub) {
        // A CCTV camera adds itself to its hub's m_CCTVHubRelatedCameras (0x101E02C0)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CCTVCameraHub))
            if (ScannerPickable* hub = instanceOf<ScannerPickable>(o))
                hub->m_CCTVHubRelatedCameras.push_back(object->saveKeyGet());
    }

    classified_ = true;
}

MiniMap_Objective::MiniMap_Objective(const reflx::View& values) : ScannerPickable(values) {
    // 0x101F0380 with the reflected fields (0x101F03C0)
    Tuning t(values, kClassName);
    m_mission_enumID = enumValue(values, "m_mission_enumID");
    m_objective_enumID = enumValue(values, "m_objective_enumID");
    m_icon = t.i("m_icon");
    m_CircleRadius = t.f("m_CircleRadius");
    tvDisplayOn_ = t.b("mb_TV_Display_ON");
    m_TV_Display_Z_Offset = t.f("m_TV_Display_Z_Offset");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
}

namespace {

// The hooks' (0x101F00E0, 0x101F00B0: the instance from the AI modifier)
void callbackApplyOn(ai::Model* m) {
    if (auto* o = dynamic_cast<MiniMap_Objective*>(m)) o->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* o = dynamic_cast<MiniMap_Objective*>(m)) o->applyOff();
}

}  // namespace

void MiniMap_Objective::applyOn() {
    // 0x101F01B0
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapObjectiveAdd(object, this);
}

void MiniMap_Objective::applyOff() {
    // 0x101F0180
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapObjectiveRemove(object);
}

void MiniMap_Objective::start() {
    // 0x101F01E0 (the base's start, 0x101FFEF0, nothing)
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    applyOn();  // (with the players list: 0x101E0630)
    bool apply = true;
    if (MissionManager* mm = MissionManager::instance()) {
        if (s_objective* o = mm->objective(missionEnumId(), objectiveEnumId())) {
            o->marker = g_AIFunctionTable->OBJ_ObjRefGet(object);  // +0x3C (+0x40 DAT_1038245C)
            apply = o->active;  // +0x38
        } else {
            // Without that objective, applied when the manager's generic objectives (+0x58,
            // 0x102E6B00) have m_objective_enumID
            apply = mm->genericObjective(objectiveEnumId()) != nullptr;
        }
    }

    if (m_Use_Specific_MiniMap_Floor)
        ScannerPickable::floorSet(m_Specific_MiniMap_Floor_ID);  // 0x101E1F90 (+0x110, +0x114 the same)
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
}

namespace {

i32 applyOn(ai::Model* m, const reflx::MethodParams*) {
    // 0x101F00E0 -> 0x101F01B0: with the players list (DAT_103952F4), on its minimap objectives
    // (0x101E0630); 1
    callbackApplyOn(m);
    return 1;
}

i32 applyOff(ai::Model* m, const reflx::MethodParams*) {
    // 0x101F00B0 -> 0x101F0180: with the players list, off them (0x101E11E0); 1
    callbackApplyOff(m);
    return 1;
}

reflx::Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &applyOn},  // 0x101F00E0
    {"ApplyOff_CB", 0, 0, &applyOff},  // 0x101F00B0
};

}  // namespace

void MiniMap_Objective::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

bool MiniMap_Objective::hiddenByLostItems() const {
    // 0x101BCE00 (the save manager's +0xBF8 is the count of its lost-items records), 0x102E6C50, 0x102E6B40
    Universe* u = Universe::instance();
    if (!u || !u->saves().hasLostItems()) return false;
    MissionManager* mm = MissionManager::instance();
    if (!mm || !mm->activeWithGenericObjective()) return false;
    const s_mission* m = mm->mission(m_mission_enumID);

    return m && m->hasGenericObjective && m_objective_enumID != 0xB;
}

}  // namespace Rabbids
