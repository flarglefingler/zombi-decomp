#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"

#include "Rabbids/Behaviours/Player/behaviour_aim.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i32 kTakeOut = 0x1E;
}

void BehaviourWeaponSwitch::enter(bool) {
    // 0x100F83A0: PA+0xDF8 the weapon in use's type; a type: its selection (0x100E6BE0(type, 1));
    // else mode 0 the next melee weapon (0x100E6B20), mode 1 the previous gun (0x100E6B80)
    PlayableActor* a = actor_;
    if (a) {
        if (Weapon_Entity* w = a->weaponInUse()) a->lastWeaponTypeSet(w->weaponType());
        if (type_ != -1)
            a->selectWeapon(type_, true);
        else if (mode_ == 0)
            a->selectNextMelee();
        else if (mode_ == 1)
            a->selectPreviousGun();
    }

    aimAfter_ = false;
}

i32 BehaviourWeaponSwitch::update(f32, bool abort) {
    // 0x10104290: done once the switch is over (0x100E6AC0); while it isn't, with the aim wanted
    // (0x100DC4B0) and 30 Weapon_TakeOut the puppet's action, +8 and done; else running (done when
    // aborted: the function returns the abort as its bool)
    PlayableActor* a = actor_;
    if (!a || a->switchOver()) return kDone;
    const HumanPuppet* p = a->puppet();
    if (!a->aimWanted() || !p || p->actions().action() != kTakeOut) return abort ? kDone : kRunning;
    aimAfter_ = true;

    return kDone;
}

i32 BehaviourWeaponSwitch::stop(i32 reason) {
    // 0x100F8F40: done with +8: the aim (0x100EB600, its +8 = 0: the take-out's) started
    // (0x10253F60); aborted: failed (no resumption)
    if (reason == kDone) {
        if (aimAfter_ && actor_) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(0);
            BehaviourHandle h;
            actor_->startDirect(h, std::move(aim));
        }
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

}  // namespace rabbids
