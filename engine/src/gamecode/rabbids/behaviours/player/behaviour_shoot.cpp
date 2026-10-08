#include "rabbids/behaviours/player/behaviour_shoot.h"

#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

void zd_BehaviourShoot::init(i32 attack, const zd_WeaponHits& hits, i32 action, bool b2) {
    // 0x1025EBF0
    attack_ = attack;
    hits_ = hits;
    action_ = action;
    b2_ = b2;
    continued_ = false;
}

bool zd_BehaviourShoot::chainable() const {
    // 0x1025E470 -> 0x10255E70
    const PlayableActor* pa = actor_;
    const Weapon_Entity* w = pa ? pa->weaponInHand() : nullptr;
    return !w || w->chainReady();
}

void zd_BehaviourShoot::enter(bool resumed) {
    // 0x1025E4C0: the weapon in hand's clip (+0x4B4; the network's: [I] none) kept; the shot done at
    // once unless the weapon waits for its shot signal (m_SignalAnimation_HaveShootSignal); for a
    // weapon that doesn't fire continuously (vt+0x1FC = 0x10255E20: its attack's m_ShootIsContinue
    // and a clip), the actor's shot (vt+0x1D8) when done, and the action played (b1 1, b2 +0x21;
    // type 0x51's 19 first) at speed 1 (m_Firing_AnimationSpeed with the firing perk, 0x10054CB0(1):
    // [I] the perks aren't mirrored)
    (void)resumed;
    continued_ = false;
    PlayableActor* pa = actor_;
    if (!pa) return;
    Weapon_Entity* w = pa->weaponInHand();
    if (!w) return;
    clip_ = w->clip();
    shot_ = !w->haveShootSignal();
    const bool continuous = w->attack(0).shootIsContinue && !w->clipEmpty();
    if (continuous) return;
    if (shot_) pa->shoot(attack_, hits_);
    if (action_ == -1) return;
    HumanPuppetFPS* p = pa->puppet();
    p->playAction(action_, true, b2_, 0);
    p->actions().speedSet(action_, 1.0f);
}

i32 zd_BehaviourShoot::update(f32 dt, bool abort) {
    // 0x1025E900 (the shot signal's wait, 0x1025BE60 on list 1011, only without +0x20; the
    // continuous fire's path below). A hand-to-hand weapon
    // (vt+0x120): done once the action has played (0x1025BE80); the fire-arms: done once not
    // shooting (vt+0x1F4) with the shot done (types 0x51.. their reload's path, [I] not mirrored)
    (void)dt;
    i32 r = kRunning;
    PlayableActor* pa = actor_;
    if (pa) {
        Weapon_Entity* w = pa->weaponInHand();
        if (w && w->handToHand()) {
            if (action_ == -1 || pa->puppet()->actions().zd_NotPlaying(action_)) r = kDone;
        } else if (w) {
            if (w->attack(0).shootIsContinue && !w->clipEmpty()) {
                // 0x1025E900: a continuous attack waits for WE+0x610 (0x100574F0), which
                // readyEnter sets after the previous shot. Each pass gets fresh hits and the
                // first-person recoil gauge before sending another shot.
                if (w->shotReadyForContinue()) {
                    if (!continued_) {
                        w->continuousSound(true);  // 0x100550F0(1)
                        continued_ = true;
                    }
                    if (const HumanPuppetFPS* fp = pa->puppet() ? pa->puppet()->puppetOfType(1) : nullptr)
                        w->automaticPrecisionSet(fp->recoilGaugeAtShot());
                    zd_WeaponHits hits;
                    w->pressHits(0, hits);
                    pa->shoot(attack_, hits);  // vt+0x1D8 -> 0x100E6760 and 0x100508F0
                    if (action_ != -1) {
                        pa->puppet()->playAction(action_, true, b2_, 0);
                        pa->puppet()->actions().speedSet(action_, 1.0f);
                    }
                }
            } else if (w->attack(0).shootIsContinue) {
                // 0x1025E900 -> 0x100542C0: the final round has been spent.
                r = kDone;
            } else if (!w->shotRunning() && shot_) {
                r = kDone;
            }
        }
    }
    if (abort && r == kRunning) r = kAborted;
    return r;
}

i32 zd_BehaviourShoot::stop(i32 reason) {
    // 0x1025E690: (a continuous attack's end, 0x100550F0; the shotguns' reload sound: [I] the
    // fire-arms') the weapon in hand's shot ended (0x10256110 -> vt+0x158 = 0x10051430: event 9; the
    // game flags' bit 6 variant: [I] 0); aborted: the action stopped unless 0x21 runs, then 2
    PlayableActor* pa = actor_;
    if (pa)
        if (Weapon_Entity* w = pa->weaponInHand()) {
            if (w->attack(0).shootIsContinue) w->continuousSound(false);  // 0x1025E690
            w->shotEnd();
        }
    if (reason == kAborted) {
        if (pa && !pa->isRunning(0x21)) {
            if (action_ != -1) pa->puppet()->stopAction(action_);  // 0x1025BFC0
            reason = kFailed;
        }
    }
    return reason;
}

}  // namespace rabbids
