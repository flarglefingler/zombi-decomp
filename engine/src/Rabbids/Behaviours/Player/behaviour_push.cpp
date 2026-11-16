#include "Rabbids/Behaviours/Player/behaviour_push.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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
                        const core::Mat4& m = boots->matrix();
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

}  // namespace rabbids
