#include "Rabbids/Behaviours/Player/behaviour_crouched.h"

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

void BehaviourCrouched::enter(bool) {
    // 0x100F7070: the weapon disabled for being crouched (+0xDE8 bit 4; the RELOAD prompt
    // refreshed as 0x100594B0 does, inline)
    PlayableActor& a = *actor_;
    area_ = a.crouchArea();  // +0xC90
    state_ = 0;
    raise_ = true;
    a.weaponFlagsSet(4);
}

void BehaviourCrouched::areaFind() {
    // 0x101060B0
    PlayableActor& a = *actor_;
    const AIManager* am = AIManager::instance();
    const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr;
    CrouchArea* best = nullptr;

    if (m) {
        const core::Vec3 p = a.object->posGet();
        f32 bestD = 3.402822e+38f;
        for (InteractiveTemplate* t : m->templatesOfType(2)) {
            auto* area = static_cast<CrouchArea*>(t);
            if (!area->crouchZone()) continue;
            if (g_AIFunctionTable->ZDE_OverlapBvPos(area->crouchZone(), &p) == 0) continue;
            const core::Vec3 o = area->object->posGet();
            const f32 d2 = (p.y - o.y) * (p.y - o.y) + (p.x - o.x) * (p.x - o.x) + (p.z - o.z) * (p.z - o.z);
            if (d2 < bestD) {
                best = area;
                bestD = d2;
            }
        }
    }

    a.crouchAreaInSet(best);
}

i32 BehaviourCrouched::update(f32, bool abort) {
    // 0x100FDAA0
    if (!area_) return kFailed;
    HumanPuppet* p = actor_->puppet();
    if (state_ == 0) {
        areaFind();
        if (p && p->canStand()) state_ = 1;  // vt+0x174: the headroom test passed
    } else if (state_ == 1) {
        if (p) p->requestStand();  // vt+0x16C
        return abort ? kAborted : kDone;
    }

    return abort ? kAborted : kRunning;
}

void BehaviourCrouched::exit(bool) {
    // 0x100F92D0: out of the area; alive (+0x1B4 > 0; dead: +0xC94 = 1): the weapon raised with
    // 0x48, PC_Fol_Crouch (74) again, the weapon in use's HUD state (0x10053DB0); the crouched
    // reason for the weapon off (the prompt refreshed as 0x100594F0 does, inline)
    PlayableActor& a = *actor_;
    a.crouchAreaClear();  // 0x100DD6E0
    const bool dead = !a.alive();
    if (raise_ && !dead) {
        a.raiseWeapon(true);
        SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        a.playSound(74, list, -1, -1, 0);
        if (Weapon_Entity* w = a.weaponInUse()) w->hudStateUpdate();
    }

    a.weaponFlagsClear(4);
}

}  // namespace rabbids
