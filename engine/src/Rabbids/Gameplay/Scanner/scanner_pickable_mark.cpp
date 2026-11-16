// rabbids::ScannerPickable's mark on the minimap (the game manager's markers) and its floor
// (docs/gameplay/minimap.md 5).
#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Gameplay/Hazards/c4_wall.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

void ScannerPickable::markAdd(i32 kind, OBJ* marked, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF010: with the AI manager's game manager; without an object its own (0x1000B810); that
    // object's marker of the target out (0x102893A0), then the new one (0x101DEE20, 0x102889A0), its grow
    // skipped (time 99) when its analysis was restored (+0xE6, then cleared)
    GameManager* gm = GameManager::instance();
    if (!gm) return;
    if (!marked) marked = object;
    gm->markerRemove(marked, target);
    GameManager::Marker m;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    m.object = ai.OBJ_ObjRefGet(marked);
    m.kind = kind;
    m.target = target ? ai.OBJ_ObjRefGet(target) : nullptr;
    m.floor = floor;
    m.targetFloor = targetFloor;
    if (flagE6_) {
        m.time = 99.0f;
        flagE6_ = false;
    }

    gm->markerAdd(m);
}

void ScannerPickable::mark(OBJ* marked, i32 contents, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF190: the icon's frame by its type
    if (!marked) marked = object;
    const i32 t = m_type;
    i32 kind = 0;
    if (t == kDoor) {
        // An analysed door (5) that's open or not shown: none
        if (door_ && state_ == kAnalysed && door_->openOrHidden()) return;
        kind = 0x17;
    } else {
        if (t == kDoorHack) return;
        if (APPAim::blockerType(t)) {  // 0x101DA430
            // 0x101DF190: an exploded C4 wall no longer has a blocker marker.
            if (t == 0xE)
                if (const C4_Wall* wall = instanceOf<C4_Wall>(object); wall && wall->exploded()) return;
            kind = 0xB;
        } else {
            switch (t) {
                case kZombie: {
                    // The target's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                    // 6, else 7 with nothing on it, 5 with its contents
                    const Puppet* puppet = instanceOf<Puppet>(marked);
                    const BunnyActor* actor = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;
                    kind = actor && actor->playerZombie() ? 6 : (contents < 1 ? 7 : 5);

                    break;
                }
                case kLoot:
                    kind = 0xE;
                    break;
                case kCctvHub:
                    kind = 8;
                    break;
                case kCctvHubAnalysed:
                    kind = 0xA;
                    break;
                case 0x4B:
                case 0x4D:
                    kind = 0x12;

                    break;
                case 0x4C:
                    kind = 0x13;
                    break;
                case 0x4E:
                    kind = 0x18;
                    break;
                default:
                    kind = APPAim::containerType(t) ? 4                         // 0x101DA4B0
                           : APPAim::itemType(t)    ? 0xC                       // 0x101DA530
                           : t == kDestructible     ? 0x19
                                                    : 0xD;

                    break;
            }
        }
    }

    markAdd(kind, marked, target, floor, targetFloor);  // 0x101DF010
}

void ScannerPickable::retireUnmark() {
    // 0x101E0720
    retired_ = true;
    GameManager* gm = GameManager::instance();
    if (!gm) return;
    if (const BunnyActor* zombie = instanceOf<BunnyActor>(object))  // 0x10049490
        if (const BaseEnemy_Puppet* body = zombie->body()) gm->markerRemove(body->object, nullptr);  // vt+0xA4
}

void ScannerPickable::minimapFloorFind() {
    // 0x101DF420: with the players list past its first second, the floor of its door's object's position
    // (+0xD0), else of its point (0x101E0000(0, the zero vector)); found, its floor (+0x7C set, +0x80)
    PlayerManager* pm = PlayerManager::instance();
    if (!pm || pm->minimapTime() <= 1.0f) return;
    const core::Vec3 p = door_ ? door_->object->posGet() : point(false, core::Vec3{});
    u32 index = 0;
    if (pm->minimapFloorOf(p, &index) && index < pm->minimapFloors().size()) {
        m_Use_Specific_MiniMap_Floor = true;
        m_Specific_MiniMap_Floor_ID = pm->minimapFloors()[index].floor;
    }
}

}  // namespace rabbids
