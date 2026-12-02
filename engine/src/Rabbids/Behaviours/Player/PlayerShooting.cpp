#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Behaviours/Player/PlayerShooting.h"

#include <memory>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Library/Library.h"

// The behaviours of PlayerShooting.h, in the order of the header: the shot (0x20), its release (0x21), the refire
// (0x5F), the reload (0x22), the melee swing (0x3F) and the push (0x2B). Each part keeps the addresses of the
// original functions it mirrors. (Was: one source file per behaviour, behaviour_shoot.cpp to behaviour_push.cpp.)

namespace Rabbids {

namespace {

// Weapon types (Weapon_Entity::weaponType, +0x278)
constexpr i32 kWeaponTypeGrenade = 0x51;       // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeMolotov = 0x52;       // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeThrowable53 = 0x53;   // a throwable (the throwables are 0x51..0x55)
constexpr i32 kWeaponTypeFlare = 0x55;         // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeTrap12E = 0x12E;      // a throwable trap (trapPlace, 0x10055620)
constexpr i32 kWeaponTypeTrap12F = 0x12F;      // a throwable trap (trapPlace, 0x10055620)
constexpr i32 kWeaponTypeUmp45 = 0xB;          // an automatic (m_ShootIsContinue)
constexpr i32 kWeaponTypeMp5 = 0xC;            // an automatic
constexpr i32 kWeaponTypeAk47 = 0x13;          // an automatic
constexpr i32 kWeaponTypeSa80a2 = 0x14;        // an automatic

// The arms' actions and signal lists of the behaviours (the actor's table of actions)
constexpr i32 kGrenadeWindUpAction = 0x13;     // 19: the grenade's first action (0x1025E4C0)
constexpr i64 kReloadSignalList = 0x3F2;       // 1010: the rounds are moved now (0x1025BE40)
constexpr i64 kShootSignalList = 0x3F3;        // 1011: the shot signal (0x1025BE60)
constexpr i32 kShootReleaseBehaviour = 0x21;   // the release's slot id (BehaviourShootRelease)
constexpr i32 kAimMode = 1;                    // the aim's mode 1 (0x10253F60)

// The swing's strike actions: each has a "Win" follow-up, the action + 1 (docs/gameplay/melee.md 3.3)
constexpr i32 kStrikeLooseAction = 0x28;       // 40 RightShoot (Strike_Loose, the bat's)
constexpr i32 kStrikeFrontLooseAction = 0x37;  // 55 IronSight_Shoot_2 (Strike_Front_Loose, downward)
constexpr i32 kStrikeComboFinishAction = 0x39; // 57 (Strike_Combo_Finish)
constexpr i32 kStrikeAction3B = 0x3B;          // 59, a strike action

// The voice kit (docs/gameplay/melee.md)
constexpr i32 kVoiceKickBat = 0x2F;            // 47 ONO_EFF_KICKBAT
constexpr i32 kVoicePushBack = 0x2E;           // 46 ONO_EFF_PUSHBACK

// The push
constexpr i32 kPushCrouched = 0xD4;            // 212: the push's action in a crouch area

// The uses of the stamina (PlayableActor::updateStamina, 0x100E0870 cases 1 and 2)
constexpr int kStaminaPushBack = 1;
constexpr int kStaminaHandToHandBash = 2;

constexpr i32 kBurstTailSoundItem = 3;         // the burst's tail (item 3 of the weapon's kit)
constexpr i32 kFiringSpeedPerk = 1;            // Weapon_Entity::perkCounts(1), 0x10054CB0(1): the firing speed perk
constexpr i32 kFirstPersonPuppetKind = 1;      // HumanPuppet::puppetOfType(1): the first person's puppet
constexpr i32 kPushAttack = 1;                 // the boots' attack 1: the push's capsule

// The throwables, whose spent item is replaced when the arm animation is over
bool isThrowable(i32 weaponType) {
    return weaponType == kWeaponTypeGrenade || weaponType == kWeaponTypeMolotov ||
           weaponType == kWeaponTypeThrowable53 || weaponType == kWeaponTypeFlare || weaponType == kWeaponTypeTrap12E ||
           weaponType == kWeaponTypeTrap12F;
}

}  // namespace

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
    const PlayableActor* playable = actor_;
    const Weapon_Entity* weapon = playable ? playable->weaponInHand() : nullptr;
    return !weapon || weapon->chainReady();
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
    PlayableActor* playable = actor_;
    if (!playable) return;

    Weapon_Entity* weapon = playable->weaponInHand();
    if (!weapon) return;

    clip_ = weapon->clip();
    m_SignalAnimation_HaveShootSignal = !weapon->haveShootSignal();
    const bool continuous = weapon->attack(0).shootIsContinue && !weapon->clipEmpty();
    if (continuous) return;

    if (m_SignalAnimation_HaveShootSignal) playable->shoot(attack_, hits_);
    if (action_ == -1) return;

    HumanPuppet* puppet = playable->puppet();
    if (weapon->weaponType() == kWeaponTypeGrenade) {
        puppet->playAction(kGrenadeWindUpAction, false, false, 0);  // 0x1025E4C0
    }

    puppet->playAction(action_, true, b2_, 0);
    puppet->actions().speedSet(action_, weapon->perkCounts(kFiringSpeedPerk) ? weapon->firingAnimationSpeed() : 1.0f);

    // Ours (co-op): the other players see the throw (a gun's shot is told by the actor's shot, a blow by the melee attack's enter)
    if (!playable->remoteBody() && weapon->weaponType() >= PlayableActor::kRemoteThrowableTypeFirst)
        CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::Shot), weapon->weaponType(), action_);
}

i32 BehaviourShoot::update(f32 dt, bool abort) {
    // 0x1025E900 (the shot signal's wait, 0x1025BE60 on list 1011, only without +0x20). Not
    // continuous now (the actor's vt+0x1FC, 0x10255E20: the weapon in hand's attack 0 continuous
    // and its clip not empty, 0x100542C0), so a continuous gun with an empty clip too (its dry
    // click, or the burst's last round still in its shot): a hand-to-hand weapon (vt+0x120) done
    // once the action has played (0x1025BE80); a fire-arm done once not shooting (vt+0x1F4) with the
    // shot done; disposable weapons wait for their action and replace the spent item. Continuous: below
    (void)dt;
    i32 result = kRunning;
    PlayableActor* playable = actor_;
    if (playable) {
        Weapon_Entity* weapon = playable->weaponInHand();

        // 0x1025E900 -> 0x1025BE60 -> 0x100F5080: list 1011, signal id 0. Read before the puppet's
        // animation advances this frame, so a release window crossed in one step is never seen
        // (docs/known-bugs.md #203); and until it, nothing keeps the aim (#202).
        if (!m_SignalAnimation_HaveShootSignal && playable->puppet() &&
            playable->puppet()->signalIdNow(kShootSignalList, 0, -1)) {
            playable->shoot(attack_, hits_);
            m_SignalAnimation_HaveShootSignal = true;
        }

        if (weapon && weapon->attack(0).shootIsContinue && !weapon->clipEmpty()) {
            // 0x1025E900: a continuous attack waits for WE+0x610 (0x100574F0), which readyEnter
            // sets after the previous shot. The first pass starts the loop (0x100550F0(1), +0x22);
            // each pass gets the first-person recoil gauge at the last shot (+0x768 → WE+0x5E0),
            // fresh hits (vt+0x144) and their paf records (0x100508F0), sends another shot (vt+0x1D8)
            // and replays the action (0x1025BF60, 0x1025BF00 at speed 1). Then done once the clip is
            // empty (0x100542C0: the shot's round is only taken at the weapon's update, so a pass
            // after the last one ends it, through the path above)
            if (weapon->shotReadyForContinue()) {
                if (!continued_) {
                    weapon->continuousSound(true);  // 0x100550F0(1)
                    continued_ = true;
                }

                const HumanPuppetFPS* firstPersonPuppet =
                    playable->puppet() ? playable->puppet()->puppetOfType(kFirstPersonPuppetKind) : nullptr;
                if (firstPersonPuppet) weapon->automaticPrecisionSet(firstPersonPuppet->recoilGaugeAtShot());

                WeaponHits hits;
                weapon->pressHits(0, hits);
                playable->shoot(attack_, hits);  // vt+0x1D8 -> 0x100E6760 and 0x100508F0
                if (action_ != -1) {
                    playable->puppet()->playAction(action_, true, b2_, 0);
                    playable->puppet()->actions().speedSet(action_, 1.0f);
                }
            }

            if (weapon->clipEmpty()) result = kDone;
        } else if (weapon && weapon->handToHand()) {
            if (action_ == -1 || playable->puppet()->actions().notPlaying(action_)) result = kDone;
        } else if (weapon) {
            const i32 weaponType = weapon->weaponType();
            if (isThrowable(weaponType)) {
                // 0x1025E900: finish the arm animation, then select the next inventory item.
                if (action_ == -1 || playable->puppet()->actions().notPlaying(action_)) {
                    playable->throwableFinished(weaponType, weapon->ammunition(), false);
                    result = kDone;
                }
            } else if (!weapon->shotRunning() && m_SignalAnimation_HaveShootSignal) {
                result = kDone;
            }
        }
    }

    if (abort && result == kRunning) result = kAborted;
    return result;
}

i32 BehaviourShoot::stop(i32 reason) {
    // 0x1025E690: the weapon in hand's (vt+0x1D4) continuous attack 0 (vt+0x110(0)'s +0x18) stops
    // its loop (0x100550F0(0)); weapon types 0x13, 0xC, 0x14, 0xB (the automatics) with fewer rounds
    // than at the enter (+0x24; 0x100533B0's unlimited ammunition: [I] off) play the burst's tail,
    // item 3 (vt+0x94 into +0x634 at the weapon's object, kit 0); the weapon's shot ended (0x10256110
    // -> vt+0x158 = 0x10051430: event 9; the game flags' bit 6 variant: [I] 0); aborted: the action
    // stopped (0x1025BFC0) unless 0x21 runs, then 2; a spent disposable is replaced.
    PlayableActor* playable = actor_;
    if (playable) {
        if (Weapon_Entity* weapon = playable->weaponInHand()) {
            if (weapon->attack(0).shootIsContinue) weapon->continuousSound(false);  // 0x100550F0(0)

            const i32 weaponType = weapon->weaponType();

            // The automatics (AK47, MP5, SA80A2, UMP45) play a tail
            if (weapon->clip() < clip_ && (weaponType == kWeaponTypeAk47 || weaponType == kWeaponTypeMp5 ||
                                           weaponType == kWeaponTypeSa80a2 || weaponType == kWeaponTypeUmp45)) {
                weapon->soundPlayAt(kBurstTailSoundItem, weapon->tailSoundList(), weapon->object,
                                    0);  // vt+0x94(3, +0x634, ...)
            }

            weapon->shotEnd();
        }
    }

    if (reason == kAborted) {
        if (playable && !playable->isRunning(kShootReleaseBehaviour)) {
            if (action_ != -1) playable->puppet()->stopAction(action_);  // 0x1025BFC0
            reason = kFailed;
        }

        if (Weapon_Entity* weapon = playable ? playable->weaponInHand() : nullptr) {
            const i32 weaponType = weapon->weaponType();

            // The throwables that an aborted shot hands back
            if (weaponType == kWeaponTypeGrenade || weaponType == kWeaponTypeMolotov ||
                weaponType == kWeaponTypeFlare || weaponType == kWeaponTypeTrap12F) {
                playable->throwableFinished(weaponType, weapon->ammunition(), true);  // 0x1025E690
                if (Weapon_Entity* current = playable->weaponInHand()) current->throwableShownClear();
            }
        }
    }

    return reason;
}

void BehaviourShootRelease::enter(bool resumed) {
    // 0x1000E6F0: the actor's 0x10256110: the weapon in hand's (vt+0x1D4) shot ended (vt+0x158)
    (void)resumed;
    if (actor_) {
        if (Weapon_Entity* weapon = actor_->weaponInHand()) weapon->shotEnd();
    }
}

i32 BehaviourShootRelease::update(f32 dt, bool abort) {
    // 0x1000E980: aborted, 3; done once the actor's vt+0x1F0 (0x100E5CB0) or vt+0x1F8 (0x10255E70)
    (void)dt;
    if (abort) return kAborted;

    PlayableActor* playable = actor_;
    if (playable && (playable->reloadAllowed() || playable->chainReady())) return kDone;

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
    PlayableActor* playable = actor_;
    if (!abort && playable && !playable->chainReady()) {
        const i32 attackAction = playable->attackAction();
        const HumanPuppet* puppet = playable->puppet();
        return !puppet || puppet->actions().notPlaying(attackAction) ? kDone : kRunning;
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
    PlayableActor* playable = actor_;
    if (!playable) return kRunning;
    if (playable->reloadDone()) return kDone;

    if (abort) {
        playable->reloadCancel();
        return kFailed;
    }

    if (const HumanPuppet* puppet = playable->puppet(); puppet && puppet->signalIdNow(kReloadSignalList, 0, -1)) {
        if (Weapon_Entity* weapon = playable->weaponInUse()) weapon->reloadTransferNowSet();
    }

    return kRunning;
}

i32 BehaviourReload::stop(i32 reason) {
    // 0x1025E5F0: done (1) with the aim wanted (0x100DC4B0): the aim (0x100EB600) in mode 1 started
    // (0x10253F60); a stop to resume (3) not done: the cancel, failed (2), else done; the reason
    // otherwise. (The base's exit isn't called.)
    PlayableActor* playable = actor_;
    if (reason == kDone) {
        if (playable && playable->aimWanted()) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(kAimMode);
            BehaviourHandle handle;
            playable->startDirect(handle, std::move(aim));
        }
    } else if (reason == kAborted) {
        if (playable && !playable->reloadDone()) {
            playable->reloadCancel();
            return kFailed;
        }

        return kDone;
    }

    return reason;
}

void BehaviourMeleeAttack::enter(bool resumed) {
    // 0x100F8B60: the shot's enter (0x1025E4C0); with a weapon in use, its counted shots (+0x58C),
    // the invincibility raised to m_TimeMeleeAttack_Invicibility (+0xE64, never read), the voice
    // allowed and the strain 1 − the stamina
    BehaviourShoot::enter(resumed);
    PlayableActor* playable = actor_;
    voiceAllowed_ = true;
    if (!playable || !playable->weaponInUse()) {
        shotsAtEnter_ = 0;
        return;
    }

    shotsAtEnter_ = playable->weaponInUse()->successfulShots();
    playable->invincibilityRaise(playable->meleeInvincibility());
    strain_ = 1.0f - playable->stamina();

    // Ours (co-op): the other players see the blow: the arms' action the swing began with
    if (!playable->remoteBody() && playable->puppet())
        CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::Shot), playable->weaponInUse()->weaponType(),
                                playable->puppet()->actions().action());
}

i32 BehaviourMeleeAttack::update(f32 dt, bool abort) {
    // 0x10105B70
    i32 result = BehaviourShoot::update(dt, abort);  // 0x1025E900
    PlayableActor* playable = actor_;
    if (result == kRunning && playable) {
        HumanPuppet* puppet = playable->puppet();
        const i32 action = puppet ? puppet->actions().action() : -1;  // +0xE8
        Weapon_Entity* weapon = playable->weaponInUse();

        // The speed for the action's ratio and the strain (vt+0x11C), when positive
        if (weapon) {
            const f32 speed = weapon->actionSpeed(action, puppet->actions().nodeRatio(action), strain_);
            if (0.0f < speed) puppet->actions().speedSet(action, speed);  // 0x102735D0
        }

        // The hand-to-hand bash's stamina drain (0x100E0870 case 2)
        playable->updateStamina(kStaminaHandToHandBash, dt);

        // The strike actions of the swing (40, 55, 57, 59) turn into their "Win" follow-up once a hit has counted
        if ((action == kStrikeLooseAction || action == kStrikeFrontLooseAction || action == kStrikeComboFinishAction ||
             action == kStrikeAction3B) &&
            weapon && shotsAtEnter_ < weapon->successfulShots()) {
            // A hit counted since the enter: the action's "Win" follow-up (a + 1) at the same time
            // into it (the ratio × the length over the follow-up's, clamped)
            const f32 ratio = puppet->actions().nodeRatio(-1);
            const f32 length = puppet->actionDuration(action);
            action_ = action + 1;
            puppet->playAction(action_, true, b2_, 0);

            f32 followUpRatio = length * ratio / puppet->actionDuration(action_);
            if (followUpRatio < 0.0f) followUpRatio = 0.0f;
            if (1.0f - followUpRatio < 0.0f) followUpRatio = 1.0f;
            puppet->actions().ratioSet(followUpRatio);
        } else if (!(action == kStrikeLooseAction || action == kStrikeFrontLooseAction ||
                     action == kStrikeComboFinishAction || action == kStrikeAction3B)) {
            // Its voice once the shot has reached an entity (+0x598), into the first-person puppet's
            // own list (+0x1B4)
            if (voiceAllowed_ && weapon && weapon->entitiesHit() != 0) {
                playable->playSound(kVoiceKickBat, puppet->ownSoundList(), -1, -1, 1);
                voiceAllowed_ = false;
            }
        }
    }

    if (abort) result = m_SignalAnimation_HaveShootSignal ? kDone : kFailed;  // (+0x20 == 0) + 1
    return result;
}

void BehaviourPush::enter(bool resumed) {
    // 0x100F7B50
    PlayableActor* playable = actor_;
    if (!resumed) {
        state_ = kBootsArmed;
        time_ = 0.0f;
        shot_ = false;
    }

    if (!playable) return;

    playable->invincibilityRaise(playable->pushInvincibility());  // +0xE64 to m_TimePushBack_Invicibility
    action_ = kPushAction;
    strain_ = 1.0f - playable->stamina();
    if (playable->inCrouchArea()) action_ = kPushCrouched;  // vt+0x134
    if (!resumed) {
        playable->puppet()->playAction(action_, true, false, 0);  // 0x1025BF60
        voiceAllowed_ = true;
        // Ours (co-op): the other players see the shove (its hits are this player's machine's: a guest's go to the host)
        if (!playable->remoteBody())
            CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::Push), playable->weaponTypeShown(), action_);
        return;
    }

    state_ = kResumed;
    voiceAllowed_ = true;
}

i32 BehaviourPush::update(f32 dt, bool abort) {
    // 0x101001D0
    PlayableActor* playable = actor_;
    if (!playable) return kDone;

    Weapon_Entity* boots = playable->frontKick();  // +0xE18
    HumanPuppet* puppet = playable->puppet();
    switch (state_) {
        case kBootsArmed:
            // The boots arming: once their shot isn't running (vt+0x138)
            if (boots && !boots->shotRunning()) state_ = kPushing;
            break;
        case kPushing:
            if (!shot_) {
                // The push's signal list 1001 live last frame (the puppet's +0x144, from its signals)
                if (puppet->hitSignal()) {
                    shot_ = true;
                    if (boots && boots->ready()) {
                        // Shoot the push attack (1) from the boots' matrix (0x10057500): its
                        // translation along its Y; the hits found at the press into its records
                        boots->matrixUpdate();
                        const Gear::Mat4& bootsMatrix = boots->matrix();
                        boots->shoot(kPushAttack, {bootsMatrix.m[12], bootsMatrix.m[13], bootsMatrix.m[14]},
                                     {bootsMatrix.m[4], bootsMatrix.m[5], bootsMatrix.m[6]});
                        boots->pafRecordsFrom(hits_);
                        time_ = time_ + dt;

                        break;
                    }
                }
            } else {
                // Its voice once the boots' shot has reached an entity (+0x598)
                if (voiceAllowed_ && boots && boots->entitiesHit() != 0) {
                    playable->playSound(kVoicePushBack, puppet->ownSoundList(), -1, -1, 1);
                    voiceAllowed_ = false;
                }

                if (!(boots && boots->shotRunning())) state_ = kPushEnded;
            }

            time_ = time_ + dt;
            break;
        case kPushEnded:
            time_ = time_ + dt;
            if (puppet->actions().notPlaying(action_)) return shot_ ? kDone : kFailed;  // 0x1025BE80
            break;
        case kResumed:
            return kDone;
        default:
            break;
    }

    // The action's speed: the weapon in use's push curve (0x10052FC0), else the actor's
    // (0x100DF1E0), at the action's ratio and the strain
    const f32 ratio = puppet->actions().nodeRatio(action_);
    f32 speed = -1.0f;
    if (Weapon_Entity* weapon = playable->weaponInUse()) speed = weapon->footkickSpeed(ratio, strain_);
    if (!(0.0f <= speed)) speed = playable->footkickSpeed(ratio, strain_);
    puppet->actions().speedSet(action_, speed);  // 0x102735D0

    // The controller's move and turn factors by the push's time (hthCoefFromTime_Move / _Rotate)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    playable->moveModifierPush(playable->hthCoefMove() ? ai.MTH_FloatCurve(playable->hthCoefMove(), time_) : 1.0f);
    playable->rotationModifierPush(playable->hthCoefRotate() ? ai.MTH_FloatCurve(playable->hthCoefRotate(), time_)
                                                             : 1.0f);

    // The push-back's stamina drain (0x100E0870 case 1)
    playable->updateStamina(kStaminaPushBack, dt);
    if (abort) return shot_ ? kDone : kAborted;  // (+0x2C == 0) * 2 + 1
    return kRunning;
}

void BehaviourPush::exit(bool aborted) {
    // 0x100F97A0: the boots disarmed (vt+0x150); aborted, the action stopped (0x1025BFC0)
    PlayableActor* playable = actor_;
    if (!playable) return;

    if (Weapon_Entity* boots = playable->frontKick()) boots->disarmed();
    if (aborted) playable->puppet()->stopAction(action_);
}

}  // namespace Rabbids
