#include "rabbids/behaviours/behaviour_death.h"

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/puppet/soft_col.h"

namespace rabbids {

void zd_BehaviourDeath::enter(bool) {
    // 0x10262980
    owner_->healthSet(0.0f, false, true);  // vt+0xE0(0, 0, 1)
    state_ = 0;
    f0C_ = -1;
    f50_ = 0.0f;
    owner_->deathStart();  // vt+0x1A8
    started_ = false;
    // The enemy puppet's (vt+0xA4) blood mouth stopped (its m_CharacterVFX's 0x10265500)
    if (auto* e = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) e->effects().mouthStop();
    if (Puppet* p = owner_->puppet())
        if (sharedLib::SoftCol* s = p->softColGet()) s->applySet(false);  // vt+0xE0, 0x10012C80(0)
}

i32 zd_BehaviourDeath::update(f32, bool abort) {
    // 0x10262D80
    if (Puppet* p = owner_->puppet()) {
        if (sharedLib::SoftCol* s = p->softColGet()) {
            s->applySet(false);  // 0x10012C80(0)
            s->bitsSet(8, 0);    // 0x10012CC0(8, 0)
        }
        if (p->signalNow(0x1776)) p->categorySet(2);  // signal list 6006
    }
    return abort ? kAborted : kRunning;
}

void zd_BehaviourDeath::exit(bool) {
    // 0x10262D00
    if (Puppet* p = owner_->puppet()) soundListStop(p->ownSounds());  // 0x10274FF0 on +0x1B4
}

}  // namespace rabbids
