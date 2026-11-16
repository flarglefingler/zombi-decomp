#include "Rabbids/Behaviours/Player/behaviour_melee_attack.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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

}  // namespace rabbids
