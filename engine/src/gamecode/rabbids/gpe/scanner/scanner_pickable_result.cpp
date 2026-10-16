// rabbids::ScannerPickable's analysis results (0x101DFB80, 0x101E05D0; docs/gameplay/scanner.md 4).
#include "rabbids/class_registration.h"
#include "rabbids/drc/app_aim.h"
#include "rabbids/gpe/door.h"
#include "rabbids/gpe/door_blocker.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/mat_anim_group.h"
#include "rabbids/gpe/minimap/nav_geometry_ghost.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void ScannerPickable::relatedMiniMapAdd(zd_OBJ* ghost) {
    // 0x101E0380
    if (ghost) cctvHubRelatedMiniMaps_.push_back(ghost->zd_SaveKeyGet());
}

void ScannerPickable::relatedMiniMapsReveal() {
    // 0x101E04B0
    for (u32 key : cctvHubRelatedMiniMaps_)
        if (zd_OBJ* o = g_ai_EngineInterface->zd_LevelObjectGet(key))
            if (NavGeometryGhost* g = instanceOf<NavGeometryGhost>(o)) g->visibleSet(true);  // 0x1001B050, 0x1010BFE0
    if (PlayerManager* pm = PlayerManager::instance()) {
        pm->minimapFloorReveal(!flagE7_);  // 0x102DC030
        pm->minimapFloorsChangedSet(true);
    }
}

bool ScannerPickable::result(zd_OBJ* target) {
    // 0x101DFB80
    DRCManager* drc = DRCManager::instance();
    auto* scanner = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
    if (!scanner) return false;
    scanner->levelsUpdate();  // 0x101DCFF0
    if (!GameManager::instance()) return false;
    const i32 type = type_;
    // Not persistent: the target's visuals' material animation group 0x33 off (0x10010E20(target,
    // −1, 0x33, 0, 0): the scan's highlight)
    if (!persistant_) zd_MatAnimGroupEnable(target, -1, 0x33, false, false);
    Door* door = target ? instanceOf<Door>(target) : nullptr;  // 0x100A6800
    if (scanner->doorHackingDevice(this)) {
        // The door hacking device (0x101DB2D0): a door (0x1A), its locks off (0x10155F40)
        type_ = kDoor;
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
                        zd_ScannerLog(7, carrier->object, 1);  // (tools)
                    }
                break;
            }
            case kLoot:
                // A loot's (0x101D4860, 0x1017FBF0): [I] the containers aren't mirrored
                break;
            case kCctvHub:
                // A CCTV camera: with the scanner's m_Display_CCTV_Camera_Arrow and its hub (m_CCTVCameraHub)
                // not analysed, a marker pointing at the hub (0x101DEE20, 0x102889A0); its hub's check
                // (0x101DF500). [I] The game manager's markers aren't mirrored (docs/deviations.md T90)
                break;
            case kCctvHubAnalysed: {
                // A CCTV hub: with the players list (DAT_103952F4) whose time (+0x1110) isn't above 1,
                // nothing (false); else the hub off its objectives (0x101E11E0); the game manager's
                // marker of it removed (0x10289280: [I] the markers aren't mirrored,
                // docs/deviations.md T90); its floors revealed on the minimap (0x101E04B0)
                if (PlayerManager* pm = PlayerManager::instance()) {
                    if (pm->minimapTime() <= 1.0f) return false;
                    pm->minimapObjectiveRemove(target);
                }
                relatedMiniMapsReveal();
                return true;
            }
            case 0x4D:
                // With the players list and the game player 0 (0x10024240(0)), its Prepper pad level
                // raised to 4 when below (0x1019A070, 0x1019A820(4))
                if (PlayerManager* pm = PlayerManager::instance())
                    if (zd_Player* p = pm->player(0); p && p->drcLevel < 4) {
                        p->drcLevelSet(4);
                        return true;
                    }
                break;
            default: break;
        }
    } else if (type == kDoorHack) {
        // A door's hack (0x101E05D0): its locks armed for the Prepper (the DoorBlocker's 0x1016D120)
        if (door) {
            doorHackArm(*door);
            return true;
        }
    } else if (door && type == kDoor && state_ == kAnalysed && door->openOrHidden()) {
        // An open door analysed: no longer persistent (0x100A7580)
        persistant_ = false;
        return true;
    }
    return true;
}

void ScannerPickable::doorHackArm(Door& door) {
    // 0x101E05D0: each active lock (0x1016CFE0) armed (0x1016D120: a hack lock's only)
    door.locksHackArm();
}

}  // namespace rabbids
