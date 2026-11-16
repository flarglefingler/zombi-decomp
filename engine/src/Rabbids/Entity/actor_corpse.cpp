// rabbids::Actor's corpse: the switch the enemy manager's cadaver list makes each frame between a
// cheap corpse (frozen: its puppet object's modifiers off but its MOTION components) and a full
// one (its ragdoll limp), and the test for going cheap. docs/formats/motion.md 5.3,
// docs/gameplay/zombies.md 5.9.

#include "Rabbids/Entity/actor.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the MOTION component's class
}  // namespace

void Actor::corpseSet(bool cheap) {
    // 0x10254CC0 (the puppet through +0xBC's vt+0x94(0))
    Puppet* p = puppet_;
    const bool limp = !cheap && p && !p->ragdollFull();
    if (cheap_ == cheap && !limp) return;
    if (p) {
        if (cheap_ != cheap) {
            const ai::AIFunctionTable& ai = *g_AIFunctionTable;
            if (!cheap) {
                // The kept ranks applied again (MDF_ControlApplySet(1)), the list emptied
                for (i64 rank : frozen_)
                    if (MDF* m = ai.OBJ_MdfByRankGet(p->object, rank)) ai.MDF_ControlApplySet(m, 1);
                frozen_.clear();
            } else {
                // Each applied modifier that isn't a MOTION component switched off, its rank kept
                // (0x10107270)
                const i64 n = ai.OBJ_MdfCountGet(p->object);
                for (i64 i = 0; i < n; i++) {
                    MDF* m = ai.OBJ_MdfByRankGet(p->object, i);
                    if (!m || ai.MDF_IsApply(m) == 0 || ai.MDF_GetType(m) == kMotion) continue;
                    frozen_.push_back(i);
                    ai.MDF_ControlApplySet(m, 0);
                }
            }
        }

        if (limp) {
            p->categorySet(2);            // vt+0x120
            p->ragdollUsedSet(true);      // +0x284
            p->ragdollCommand(0x35, 0.0f);  // 0x10276080
        }

        p->ragdollStateUpdate();  // 0x10275F30
    }

    cheap_ = cheap;
}

bool Actor::cheapAllowed() const {
    // 0x10254F20
    const Puppet* p = puppet_;

    // vt+0x74 (0x10054340): the puppet's vt+0xB4(0), or without one its speed (vt+0x6C, 0) at
    // most 1e−7
    const bool still = cheap_ || (p ? p->atRest() : true);
    const bool deathAlone = behaviours_.count() == 1 && isRunning(2);  // 0x1025DA00, 0x1025DA10
    const bool noPaf = pafs_.empty();                                    // +0x350

    if (p && !p->corpseQuiet()) return false;                            // vt+0x158
    return still && noPaf && deathAlone;
}

}  // namespace rabbids
