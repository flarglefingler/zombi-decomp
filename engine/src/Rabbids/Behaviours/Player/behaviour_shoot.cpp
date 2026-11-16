#include "Rabbids/Behaviours/Player/behaviour_shoot.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

void BehaviourShoot::init(i32 attack, const WeaponHits& hits, i32 action, bool b2) {
    // 0x1025EBF0
    attack_ = attack;
    hits_ = hits;
    action_ = action;
    b2_ = b2;
    continued_ = false;
}

bool BehaviourShoot::chainable() const {
    // 0x1025E470 -> 0x10255E70
    const PlayableActor* pa = actor_;
    const Weapon_Entity* w = pa ? pa->weaponInHand() : nullptr;
    return !w || w->chainReady();
}

void BehaviourShoot::enter(bool resumed) {
    // 0x1025E4C0: the weapon in hand's clip (+0x4B4; the network's: [I] none) kept; the shot done at
    // once unless the weapon waits for its shot signal (m_SignalAnimation_HaveShootSignal); for a
    // weapon that doesn't fire continuously (vt+0x1FC = 0x10255E20: its attack's m_ShootIsContinue
    // and a clip), the actor's shot (vt+0x1D8) when done, and the action played (b1 1, b2 +0x21;
    // type 0x51's 19 first) at speed 1 (the weapon's m_Firing_AnimationSpeed, +0x1B8, when its
    // firing speed perk counts, 0x10054CB0(1))
    (void)resumed;
    continued_ = false;
    PlayableActor* pa = actor_;
    if (!pa) return;
    Weapon_Entity* w = pa->weaponInHand();
    if (!w) return;
    clip_ = w->clip();
    m_SignalAnimation_HaveShootSignal = !w->haveShootSignal();
    const bool continuous = w->attack(0).shootIsContinue && !w->clipEmpty();
    if (continuous) return;
    if (m_SignalAnimation_HaveShootSignal) pa->shoot(attack_, hits_);
    if (action_ == -1) return;
    HumanPuppet* p = pa->puppet();
    if (w->weaponType() == 0x51) p->playAction(0x13, false, false, 0);  // 0x1025E4C0
    p->playAction(action_, true, b2_, 0);
    p->actions().speedSet(action_, w->perkCounts(1) ? w->firingAnimationSpeed() : 1.0f);
}

i32 BehaviourShoot::update(f32 dt, bool abort) {
    // 0x1025E900 (the shot signal's wait, 0x1025BE60 on list 1011, only without +0x20). Not
    // continuous now (the actor's vt+0x1FC, 0x10255E20: the weapon in hand's attack 0 continuous
    // and its clip not empty, 0x100542C0), so a continuous gun with an empty clip too (its dry
    // click, or the burst's last round still in its shot): a hand-to-hand weapon (vt+0x120) done
    // once the action has played (0x1025BE80); a fire-arm done once not shooting (vt+0x1F4) with the
    // shot done; disposable weapons wait for their action and replace the spent item. Continuous: below
    (void)dt;
    i32 r = kRunning;
    PlayableActor* pa = actor_;
    if (pa) {
        Weapon_Entity* w = pa->weaponInHand();

        // 0x1025E900 -> 0x1025BE60 -> 0x100F5080: list 1011, signal id 0. Read before the puppet's
        // animation advances this frame, so a release window crossed in one step is never seen
        // (docs/known-bugs.md #203); and until it, nothing keeps the aim (#202).
        if (!m_SignalAnimation_HaveShootSignal && pa->puppet() && pa->puppet()->signalIdNow(0x3F3, 0, -1)) {
            pa->shoot(attack_, hits_);
            m_SignalAnimation_HaveShootSignal = true;
        }

        if (w && w->attack(0).shootIsContinue && !w->clipEmpty()) {
            // 0x1025E900: a continuous attack waits for WE+0x610 (0x100574F0), which readyEnter
            // sets after the previous shot. The first pass starts the loop (0x100550F0(1), +0x22);
            // each pass gets the first-person recoil gauge at the last shot (+0x768 → WE+0x5E0),
            // fresh hits (vt+0x144) and their paf records (0x100508F0), sends another shot (vt+0x1D8)
            // and replays the action (0x1025BF60, 0x1025BF00 at speed 1). Then done once the clip is
            // empty (0x100542C0: the shot's round is only taken at the weapon's update, so a pass
            // after the last one ends it, through the path above)
            if (w->shotReadyForContinue()) {
                if (!continued_) {
                    w->continuousSound(true);  // 0x100550F0(1)
                    continued_ = true;
                }

                if (const HumanPuppetFPS* fp = pa->puppet() ? pa->puppet()->puppetOfType(1) : nullptr)
                    w->automaticPrecisionSet(fp->recoilGaugeAtShot());
                WeaponHits hits;
                w->pressHits(0, hits);
                pa->shoot(attack_, hits);  // vt+0x1D8 -> 0x100E6760 and 0x100508F0
                if (action_ != -1) {
                    pa->puppet()->playAction(action_, true, b2_, 0);
                    pa->puppet()->actions().speedSet(action_, 1.0f);
                }
            }

            if (w->clipEmpty()) r = kDone;
        } else if (w && w->handToHand()) {
            if (action_ == -1 || pa->puppet()->actions().notPlaying(action_)) r = kDone;
        } else if (w) {
            const i32 type = w->weaponType();
            if (type == 0x51 || type == 0x52 || type == 0x53 || type == 0x55 || type == 0x12E || type == 0x12F) {
                // 0x1025E900: finish the arm animation, then select the next inventory item.
                if (action_ == -1 || pa->puppet()->actions().notPlaying(action_)) {
                    pa->throwableFinished(type, w->ammunition(), false);
                    r = kDone;
                }
            } else if (!w->shotRunning() && m_SignalAnimation_HaveShootSignal)
                r = kDone;
        }
    }

    if (abort && r == kRunning) r = kAborted;
    return r;
}

i32 BehaviourShoot::stop(i32 reason) {
    // 0x1025E690: the weapon in hand's (vt+0x1D4) continuous attack 0 (vt+0x110(0)'s +0x18) stops
    // its loop (0x100550F0(0)); weapon types 0x13, 0xC, 0x14, 0xB (the automatics) with fewer rounds
    // than at the enter (+0x24; 0x100533B0's unlimited ammunition: [I] off) play the burst's tail,
    // item 3 (vt+0x94 into +0x634 at the weapon's object, kit 0); the weapon's shot ended (0x10256110
    // -> vt+0x158 = 0x10051430: event 9; the game flags' bit 6 variant: [I] 0); aborted: the action
    // stopped (0x1025BFC0) unless 0x21 runs, then 2; a spent disposable is replaced.
    PlayableActor* pa = actor_;
    if (pa)
        if (Weapon_Entity* w = pa->weaponInHand()) {
            if (w->attack(0).shootIsContinue) w->continuousSound(false);  // 0x100550F0(0)
            const i32 type = w->weaponType();
            if (w->clip() < clip_ && (type == 0x13 || type == 0xC || type == 0x14 || type == 0xB))
                w->soundPlayAt(3, w->tailSoundList(), w->object, 0);  // vt+0x94(3, +0x634, ...)
            w->shotEnd();
        }
    if (reason == kAborted) {
        if (pa && !pa->isRunning(0x21)) {
            if (action_ != -1) pa->puppet()->stopAction(action_);  // 0x1025BFC0
            reason = kFailed;
        }

        if (Weapon_Entity* w = pa ? pa->weaponInHand() : nullptr) {
            const i32 type = w->weaponType();
            if (type == 0x51 || type == 0x52 || type == 0x55 || type == 0x12F) {
                pa->throwableFinished(type, w->ammunition(), true);  // 0x1025E690
                if (Weapon_Entity* current = pa->weaponInHand()) current->throwableShownClear();
            }
        }
    }

    return reason;
}

}  // namespace rabbids
