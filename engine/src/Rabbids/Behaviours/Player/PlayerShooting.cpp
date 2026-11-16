#include "Rabbids/Behaviours/Player/PlayerShooting.h"

#include <memory>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Library/Interfaces.h"

// PlayerShooting (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerShooting.cpp                (no class of its own)
//   PlayerShooting.cpp        (no class of its own)
//   PlayerShooting.cpp               (no class of its own)
//   PlayerShooting.cpp               (no class of its own)
//   PlayerShooting.cpp         (no class of its own)
//   PlayerShooting.cpp                 (no class of its own)

namespace Rabbids {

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

void BehaviourShootRelease::enter(bool resumed) {
    // 0x1000E6F0: the actor's 0x10256110: the weapon in hand's (vt+0x1D4) shot ended (vt+0x158)
    (void)resumed;
    if (actor_)
        if (Weapon_Entity* w = actor_->weaponInHand()) w->shotEnd();
}

i32 BehaviourShootRelease::update(f32 dt, bool abort) {
    // 0x1000E980: aborted, 3; done once the actor's vt+0x1F0 (0x100E5CB0) or vt+0x1F8 (0x10255E70)
    (void)dt;
    if (abort) return kAborted;
    PlayableActor* pa = actor_;
    if (pa && (pa->reloadAllowed() || pa->chainReady())) return kDone;

    return kRunning;
}

void BehaviourRefire::enter(bool resumed) {
    // 0x1025E4A0: the actor's playable (vt+0x12C), its 0x100E19E0
    (void)resumed;
    if (actor_) actor_->refireStart();
}

i32 BehaviourRefire::update(f32 dt, bool abort) {
    // 0x1025E8A0: not aborted and the weapon not ready to chain (the actor's vt+0x1F8): done once
    // the arms' attack action (0x100E5C30(0)) isn't playing (0x1025BE80), else running; otherwise 3
    (void)dt;
    PlayableActor* pa = actor_;
    if (!abort && pa && !pa->chainReady()) {
        const i32 a = pa->attackAction();
        const HumanPuppet* p = pa->puppet();
        return !p || p->actions().notPlaying(a) ? kDone : kRunning;
    }

    return kAborted;
}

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

namespace {
constexpr i32 kVoiceKickBat = 0x2F;  // 47 ONO_EFF_KICKBAT (the voice kit)
}

void BehaviourMeleeAttack::enter(bool resumed) {
    // 0x100F8B60: the shot's enter (0x1025E4C0); with a weapon in use, its counted shots (+0x58C),
    // the invincibility raised to m_TimeMeleeAttack_Invicibility (+0xE64, never read), the voice
    // allowed and the strain 1 − the stamina
    BehaviourShoot::enter(resumed);
    PlayableActor* pa = actor_;
    voiceAllowed_ = true;
    if (!pa || !pa->weaponInUse()) {
        shotsAtEnter_ = 0;
        return;
    }

    shotsAtEnter_ = pa->weaponInUse()->successfulShots();
    pa->invincibilityRaise(pa->meleeInvincibility());
    strain_ = 1.0f - pa->stamina();
}

i32 BehaviourMeleeAttack::update(f32 dt, bool abort) {
    // 0x10105B70
    i32 r = BehaviourShoot::update(dt, abort);  // 0x1025E900
    PlayableActor* pa = actor_;
    if (r == kRunning && pa) {
        HumanPuppet* p = pa->puppet();
        const i32 a = p ? p->actions().action() : -1;  // +0xE8
        Weapon_Entity* w = pa->weaponInUse();

        // The speed for the action's ratio and the strain (vt+0x11C), when positive
        if (w) {
            const f32 s = w->actionSpeed(a, p->actions().nodeRatio(a), strain_);
            if (0.0f < s) p->actions().speedSet(a, s);  // 0x102735D0
        }

        // The hand-to-hand bash's stamina drain (0x100E0870 case 2)
        pa->updateStamina(2, dt);
        if ((a == 0x28 || a == 0x37 || a == 0x39 || a == 0x3B) && w && shotsAtEnter_ < w->successfulShots()) {
            // A hit counted since the enter: the action's "Win" follow-up (a + 1) at the same time
            // into it (the ratio × the length over the follow-up's, clamped)
            const f32 ratio = p->actions().nodeRatio(-1);
            const f32 length = p->actionDuration(a);
            action_ = a + 1;
            p->playAction(action_, true, b2_, 0);
            f32 rr = length * ratio / p->actionDuration(action_);
            if (rr < 0.0f) rr = 0.0f;
            if (1.0f - rr < 0.0f) rr = 1.0f;
            p->actions().ratioSet(rr);
        } else if (!(a == 0x28 || a == 0x37 || a == 0x39 || a == 0x3B)) {
            // Its voice once the shot has reached an entity (+0x598), into the first-person puppet's
            // own list (+0x1B4)
            if (voiceAllowed_ && w && w->entitiesHit() != 0) {
                pa->playSound(kVoiceKickBat, p->ownSoundList(), -1, -1, 1);
                voiceAllowed_ = false;
            }
        }
    }

    if (abort) r = m_SignalAnimation_HaveShootSignal ? kDone : kFailed;  // (+0x20 == 0) + 1
    return r;
}

namespace {
constexpr i32 kPush = 0x2E, kPushCrouched = 0xD4;
constexpr i32 kVoicePushBack = 0x2E;  // 46 ONO_EFF_PUSHBACK (the voice kit)
}  // namespace

void BehaviourPush::enter(bool resumed) {
    // 0x100F7B50
    PlayableActor* pa = actor_;
    if (!resumed) {
        state_ = 0;
        time_ = 0.0f;
        shot_ = false;
    }

    if (!pa) return;
    pa->invincibilityRaise(pa->pushInvincibility());  // +0xE64 to m_TimePushBack_Invicibility
    action_ = kPush;
    strain_ = 1.0f - pa->stamina();
    if (pa->inCrouchArea()) action_ = kPushCrouched;  // vt+0x134
    if (!resumed) {
        pa->puppet()->playAction(action_, true, false, 0);  // 0x1025BF60
        voiceAllowed_ = true;
        return;
    }

    state_ = 3;
    voiceAllowed_ = true;
}

i32 BehaviourPush::update(f32 dt, bool abort) {
    // 0x101001D0
    PlayableActor* pa = actor_;
    if (!pa) return kDone;
    Weapon_Entity* boots = pa->frontKick();  // +0xE18
    HumanPuppet* p = pa->puppet();
    switch (state_) {
        case 0:
            // The boots arming: once their shot isn't running (vt+0x138)
            if (boots && !boots->shotRunning()) state_ = 1;
            break;
        case 1:
            if (!shot_) {
                // The push's signal list 1001 live last frame (the puppet's +0x144, from its signals)
                if (p->hitSignal()) {
                    shot_ = true;
                    if (boots && boots->ready()) {
                        // Shoot the push attack (1) from the boots' matrix (0x10057500): its
                        // translation along its Y; the hits found at the press into its records
                        boots->matrixUpdate();
                        const Gear::Mat4& m = boots->matrix();
                        boots->shoot(1, {m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]});
                        boots->pafRecordsFrom(hits_);
                        time_ = time_ + dt;

                        break;
                    }
                }
            } else {
                // Its voice once the boots' shot has reached an entity (+0x598)
                if (voiceAllowed_ && boots && boots->entitiesHit() != 0) {
                    pa->playSound(kVoicePushBack, p->ownSoundList(), -1, -1, 1);
                    voiceAllowed_ = false;
                }

                if (!(boots && boots->shotRunning())) state_ = 2;
            }

            time_ = time_ + dt;
            break;
        case 2:
            time_ = time_ + dt;
            if (p->actions().notPlaying(action_)) return shot_ ? kDone : kFailed;  // 0x1025BE80
            break;
        case 3:
            return kDone;
        default:
            break;
    }

    // The action's speed: the weapon in use's push curve (0x10052FC0), else the actor's
    // (0x100DF1E0), at the action's ratio and the strain
    const f32 ratio = p->actions().nodeRatio(action_);
    f32 speed = -1.0f;
    if (Weapon_Entity* w = pa->weaponInUse()) speed = w->footkickSpeed(ratio, strain_);
    if (!(0.0f <= speed)) speed = pa->footkickSpeed(ratio, strain_);
    p->actions().speedSet(action_, speed);  // 0x102735D0

    // The controller's move and turn factors by the push's time (hthCoefFromTime_Move / _Rotate)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    pa->moveModifierPush(pa->hthCoefMove() ? ai.MTH_FloatCurve(pa->hthCoefMove(), time_) : 1.0f);
    pa->rotationModifierPush(pa->hthCoefRotate() ? ai.MTH_FloatCurve(pa->hthCoefRotate(), time_) : 1.0f);

    // The push-back's stamina drain (0x100E0870 case 1)
    pa->updateStamina(1, dt);
    if (abort) return shot_ ? kDone : kAborted;  // (+0x2C == 0) * 2 + 1
    return kRunning;
}

void BehaviourPush::exit(bool aborted) {
    // 0x100F97A0: the boots disarmed (vt+0x150); aborted, the action stopped (0x1025BFC0)
    PlayableActor* pa = actor_;
    if (!pa) return;
    if (Weapon_Entity* boots = pa->frontKick()) boots->disarmed();
    if (aborted) pa->puppet()->stopAction(action_);
}

}  // namespace Rabbids
