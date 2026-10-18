#include "rabbids/behaviours/behaviour_death.h"

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/actor.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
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
    // A jammer (her object's rabbids::BunnyActor, 0x10049490, +0x478): her puppet's action stopped
    // (0x1025BFC0) and her BoohDeath played (0x1025BF90(0x10001E, 0, 1)), the actor following its
    // puppet (+0x1A4 = 2), her first puppet in category 2 (vt+0x94(0)'s vt+0x120), the phase 1
    // (+8). (+0x10, the BOUH camera's matrix, the identity (0x10044650): not kept, the BOUH isn't)
    auto* jammer = instanceOf<BunnyActor>(owner_->object);
    if (owner_->enemyPuppet() && jammer && jammer->jammer()) {
        if (Puppet* p = owner_->puppet()) {
            p->stopAction(p->actions().action());
            p->playGenericAction(0x10001E, false, true, 0);
        }
        owner_->followModeSet(2);
        if (Puppet* first = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr) first->categorySet(2);
        state_ = 1;
    }
}

i32 zd_BehaviourDeath::update(f32 dt, bool abort) {
    // 0x10262D80: invoke the actor's death delegates once, when vt+0x184 allows the death clock.
    if (!started_ && owner_->deathClockOn()) {
        started_ = true;
        owner_->deathCallbacksRun();
    }
    owner_->deadUpdate(dt);
    Puppet* p = owner_->puppet();
    if (p) {
        if (sharedLib::SoftCol* s = p->softColGet()) {
            s->applySet(false);  // 0x10012C80(0)
            s->bitsSet(8, 0);    // 0x10012CC0(8, 0)
        }
    }
    // The jammer's phase 1 (+8), with her object's rabbids::ScannerPickable (0x1001B0F0; nothing
    // happens without one): once her BoohDeath is over (0x1025BEA0) her death is handled (+0xCC3),
    // and without m_Jammer_NeedBooh (+0xCC4) finished: the actor's follow (+0x1A4) and
    // m_DeathDuration (+0x228) 0, +0xCC1 and +0xCC3 set, her first puppet in category 2, the
    // phase 0. Scanned (+0xC1) or searched (+0xCC2), one without NeedBooh finishes at once; a
    // NeedBooh one plays the BOUH (0x10001F, the player's camera on her CamProp1, phase 2): [I] not
    // mirrored, the scanner and the loot's check aren't (docs/known-bugs.md #92)
    if (state_ == 1 && owner_->enemyPuppet()) {
        auto* jammer = instanceOf<BunnyActor>(owner_->object);
        const auto* scan = instanceOf<ScannerPickable>(owner_->object);
        if (scan && jammer) {
            bool finished = false;
            if (!jammer->jammerDeathHandled() && p && p->actions().genericDone(0x10001E)) {
                finished = !jammer->jammerNeedBooh();
                jammer->jammerDeathHandledSet();
            }
            if ((scan->scanning() || jammer->jammerSearched()) && !jammer->jammerNeedBooh()) finished = true;
            if (finished) {
                owner_->followModeSet(0);
                owner_->deathDurationSet(0.0f);
                jammer->jammerFinishedSet();
                jammer->jammerDeathHandledSet();
                if (Puppet* first = p ? p->puppetOfKind(0) : nullptr) first->categorySet(2);
                state_ = 0;
            }
        }
    }
    if (p && p->signalNow(0x1776)) p->categorySet(2);  // signal list 6006
    return abort ? kAborted : kRunning;
}

void zd_BehaviourDeath::exit(bool) {
    // 0x10262D00
    if (Puppet* p = owner_->puppet()) soundListStop(p->ownSounds());  // 0x10274FF0 on +0x1B4
}

}  // namespace rabbids
