#include "rabbids/behaviours/behaviour_hit.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

void zd_BehaviourHit::init(f32 damage, f32 impulse, u32 type, bool kill, bool animate, core::Vec3 pos,
                           core::Vec3 dir, i32 weaponType, zd_EntityHandle sender) {
    // 0x10262550
    paf_.type = type;
    paf_.damage = damage;
    paf_.impulse = impulse;
    paf_.pos = pos;
    paf_.dir = dir;
    paf_.weaponType = weaponType;
    paf_.sender = sender;
    animate_ = animate;
    kill_ = kill;
    genericB1_ = false;
}

void zd_BehaviourHit::init(const zd_Paf& paf, bool b) {
    // 0x10262650
    kill_ = (paf.type >> 23) & 1;
    animate_ = true;
    genericB1_ = false;
    paf_ = paf;
    b8B_ = b;
}

void zd_BehaviourHit::enter(bool resumed) {
    // 0x10260620
    zd_BehaviourAction::enter(resumed);  // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0
}

void zd_BehaviourHit::apply() {
    // 0x1025FDE0
    Entity* attacker = paf_.sender.get();  // 0x1025C1C0
    Actor* attackerPlayer = attacker ? dynamic_cast<Actor*>(attacker->zd_PlayableGet()) : nullptr;  // vt+0xAC
    f32 damage = paf_.damage;
    // (the attacker's damage statistic, +0x370, and a damage power-up's ×(1 + boost) on a zombie:
    // not mirrored)
    const f32 before = owner_->healthOf(head_);
    if (kill_ && damage - before < 0.0f) damage = before;
    f32 health = 0.0f;
    if (!kill_) {
        health = before - damage;
        if (0.0f <= -health) health = 0.0f;
    }
    const bool wasAlive = 0.0f < owner_->healthOf(head_);
    owner_->healthSet(health, head_, true);  // vt+0xE0
    killed_ = wasAlive && !(0.0f < owner_->healthOf(head_));
    if (killed_) owner_->killed(paf_.type);                  // vt+0x15C
    owner_->damageDone(attackerPlayer, damage, killed_);     // vt+0x164
    // (the headshot and kill statistics, the achievements: not mirrored)
}

i32 zd_BehaviourHit::update(f32, bool abort) {
    // 0x10261D10
    Puppet* p = puppet();
    if (!p) return kDone;
    i32 r = kRunning;
    if (abort) {
        r = kAborted;
    } else if ((action_ == -1 && p->actions().genericDone(generic_)) ||        // 0x1025BEA0
               (p->actions().zd_NotPlaying(action_) && generic_ == -1)) {      // 0x1025BE80
        r = kDone;
    }
    // Killed standing: the death's generic action instead (category 2 first)
    if (p->category(0) && owner_->healthOf(false) == 0.0f && deathGeneric_ != -1 && generic_ != deathGeneric_ &&
        r == kDone) {
        p->categorySet(2);  // vt+0x120
        r = kRunning;
        playGeneric(deathGeneric_, false, false);  // 0x1000EC20
    }
    return r;
}

}  // namespace rabbids
