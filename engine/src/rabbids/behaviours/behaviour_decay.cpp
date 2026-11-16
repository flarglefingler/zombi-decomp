#include "rabbids/behaviours/behaviour_decay.h"

#include <algorithm>

#include "rabbids/entity/actor.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/puppet/soft_col.h"

namespace rabbids {

void zd_BehaviourDecay::enter(bool) {
    // 0x10262B30: the first puppet's controller and zones stop applying. The
    // other MOTION entities keep simulating, but their shapes stop answering queries.
    Puppet* p = owner_->puppet();
    p = p ? p->puppetOfKind(0) : nullptr;
    if (p) {
        if (auto* soft = p->softColGet()) soft->applySet(false);
        const auto& ai = *g_AIFunctionTable;
        const i64 count = ai.OBJ_MdfCountGetByType(p->object, 0x44);
        for (i64 i = 0; i < count; ++i) {
            MDF* m = ai.OBJ_MDFGet(p->object, 0x44, i);
            if (!m) continue;
            if (i == 0)
                ai.MDF_ControlApplySet(m, 0);
            else if (auto* e = g_physics_Interface ? g_physics_Interface->entityGet(m) : nullptr) {
                for (u32 b = 0; b < e->bodyCountGet(); ++b)
                    if (auto* body = e->bodyGet(b)) body->queryFlagsSet(0);
            }
        }

        const i64 zones = ai.OBJ_MdfCountGetByType(p->object, 0x13);
        for (i64 i = 0; i < zones; ++i)
            if (MDF* m = ai.OBJ_MDFGet(p->object, 0x13, i)) ai.MDF_ControlApplySet(m, 0);
    }

    clock_ = 7.0f; // literal 0x40E00000, not the reflected m_DecayDuration
    owner_->decayStart();
}

i32 zd_BehaviourDecay::update(f32 dt, bool abort) {
    // 0x10263440
    owner_->decayUpdate();
    clock_ = std::max(0.0f, clock_ - dt);
    return abort ? kAborted : (clock_ == 0 ? kDone : kRunning);
}

void zd_BehaviourDecay::exit(bool) {
    // 0x10262D50
    if (Puppet* p = owner_->enemyPuppet()) p->effectsReset(false);
    owner_->decayEnd();
}

} // namespace rabbids
