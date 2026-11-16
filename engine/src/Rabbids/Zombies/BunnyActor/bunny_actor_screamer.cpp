// rabbids::BunnyActor's screamer (docs/gameplay/zombie_types.md 9): when he may scream, the clock
// rearmed after it, the spawners his scream copies and the copies he keeps, the auras' time, and a
// sleeper's waking.

#include "Rabbids/Zombies/Spawning/ai_spawner_template.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

bool BunnyActor::screamDue(f32 d) const {
    // 0x100B29B0: alive; forced (+0xCED), or his clock (+0xCF0) past its time (+0xCF4) with the
    // target beyond m_Screamer_NoScreamRadius; his first puppet not crawling (4), his copies
    // (+0xD10) fewer than his maximum (+0xD20), not crossing a link (0x10255390(1)), and not eating,
    // lying or on a ladder (7, 2, 3)
    if (!(0.0f < health())) return false;
    if (!screamForced_ && !(screamIn_ <= screamClock_ && m_Screamer_NoScreamRadius < d)) return false;
    const Puppet* first = puppet_ ? puppet_->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!first) return false;
    if (first->category(4) || !(screamerCopies_.size() < screamerMax_) || crossing(true)) return false;

    return !first->category(7) && !first->category(2) && !first->category(3);
}

void BunnyActor::screamRearm() {
    // 0x100B68F0 (state 0x1E's exit): not forced, the clock 0, its time m_Screamer_TimerToScream +
    // a draw of the table × its RandMax
#pragma clang fp contract(off)
    screamForced_ = false;
    screamClock_ = 0.0f;
    screamIn_ = g_zd_RandomTable.next() * screamerTimer_[1] + screamerTimer_[0];
}

bool BunnyActor::screamerSpawners(std::vector<OBJ*>& out) const {
    // 0x100AD8C0: a copy of his list (+0xCF8); false when an entry's object is gone. [I] Each
    // the level's object of its key (the tuning's references)
    out.clear();
    for (u32 key : screamerList_) {
        OBJ* o = g_ai_EngineInterface->levelObjectGet(key);
        if (!o) return false;
        out.push_back(o);
    }

    return true;
}

void BunnyActor::screamerCopyAdd(OBJ* copy) {
    // 0x100AD830: the copy's reference kept (+0xD0C)
    screamerCopies_.push_back(g_AIFunctionTable->OBJ_ObjRefGet(copy));
}

void BunnyActor::screamerUpdate(f32 dt) {
    // 0x10094AC0's end. A screamer's clock (+0xCF0) runs, and his copies whose spawner is gone, or
    // whose zombie came and doesn't live (its status not −1 and no live zombie, 0x1023CEF0), are
    // destroyed and forgotten
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (screamer_) {
        screamClock_ = screamClock_ + dt;
        for (size_t i = 0; i < screamerCopies_.size();) {
            OBJ* copy = ai.SCR_ObjRefResolve(screamerCopies_[i]);
            const AI_Spawner_Template* s = copy ? instanceOf<AI_Spawner_Template>(copy) : nullptr;
            if (!s || (s->status() != -1 && !s->liveZombie())) {
                ai.OBJ_DestroyRequest(copy);
                screamerCopies_.erase(screamerCopies_.begin() + i64(i));
            } else {
                i++;
            }
        }
    }

    // A screamer's or a screamer's zombie's aura time (+0xD1C) runs down while above −1; at 0 the
    // aura goes (CharacterVFX 0x10269D90)
    if ((screamerSpawned_ || screamer_) && -1.0f < screamerVfxIn_) {
        screamerVfxIn_ = screamerVfxIn_ - dt;
        if (screamerVfxIn_ <= 0.0f) {
            screamerVfxIn_ = -1.0f;
            if (BaseEnemy_Puppet* p = body()) p->effects().screamerAuraStop();
        }
    }
}

bool BunnyActor::sleeperWake() {
    // 0x100963E0 (its brain's part: bunny_controller_scream.cpp)
    return controller_ && controller_->sleeperWake();
}

}  // namespace rabbids
