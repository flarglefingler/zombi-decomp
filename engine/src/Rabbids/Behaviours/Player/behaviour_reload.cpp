#include "Rabbids/Behaviours/Player/behaviour_reload.h"

#include <memory>

#include "Rabbids/Behaviours/Player/behaviour_aim.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

void BehaviourReload::enter(bool resumed) {
    // 0x1025E480: the actor's vt+0x1DC with no length and the speed 1
    (void)resumed;
    if (actor_) actor_->reloadStart(0.0f, 1.0f);
}

i32 BehaviourReload::update(f32 dt, bool abort) {
    // 0x1025E830: done once the actor's vt+0x1EC says so; aborted: the cancel (vt+0x1E0), failed;
    // else, with the arms' signal list 1010 live (0x1025BE40: a signal of id 0), the weapon in use's
    // +0x4BB (the rounds moved now)
    (void)dt;
    PlayableActor* pa = actor_;
    if (!pa) return kRunning;
    if (pa->reloadDone()) return kDone;
    if (abort) {
        pa->reloadCancel();
        return kFailed;
    }

    if (const HumanPuppet* p = pa->puppet(); p && p->signalIdNow(0x3F2, 0, -1))
        if (Weapon_Entity* w = pa->weaponInUse()) w->reloadTransferNowSet();
    return kRunning;
}

i32 BehaviourReload::stop(i32 reason) {
    // 0x1025E5F0: done (1) with the aim wanted (0x100DC4B0): the aim (0x100EB600) in mode 1 started
    // (0x10253F60); a stop to resume (3) not done: the cancel, failed (2), else done; the reason
    // otherwise. (The base's exit isn't called.)
    PlayableActor* pa = actor_;
    if (reason == kDone) {
        if (pa && pa->aimWanted()) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(1);
            BehaviourHandle h;
            pa->startDirect(h, std::move(aim));
        }
    } else if (reason == kAborted) {
        if (pa && !pa->reloadDone()) {
            pa->reloadCancel();
            return kFailed;
        }

        return kDone;
    }

    return reason;
}

}  // namespace rabbids
