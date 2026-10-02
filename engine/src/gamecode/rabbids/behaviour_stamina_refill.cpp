#include "rabbids/behaviour_stamina_refill.h"

#include "rabbids/playable_actor.h"

namespace rabbids {

i32 zd_BehaviourStaminaRefill::update(f32 dt, bool abort) {
    // 0x101040D0: the refill (0x100E0870 kind 3), until stopped
    actor_->updateStamina(3, dt);
    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
