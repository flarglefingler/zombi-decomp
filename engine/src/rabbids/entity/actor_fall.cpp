#include "rabbids/entity/actor.h"

#include <algorithm>

#include "rabbids/behaviours/behaviour_hit_landing.h"
#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

void Actor::fallUpdate(f32 dt) {
    // 0x1025395C..0x10253B40, part of Actor::update (0x10253210).
    if (!puppet_) return;
    Puppet* p = puppet_->puppetOfKind(0);
    if (!p) return;
    const core::Vec3 speed = velocity();
    core::Vec3 normal{0, 1, 0}, surfaceVelocity{};  // DAT_1035C0DC / zero
    const bool wall = p->wallContact(normal, surfaceVelocity);
    const bool ground = p->groundContact(normal, surfaceVelocity);

    auto enabled = [&](i32 id) {
        // 0x102527F0 / 0x10252830: factory present and all channels in the mask.
        const zd_BehaviourSlot* slot = table_->slot(id);
        return slot && slot->factory && (slot->channels & behaviours_.mask()) == slot->channels;
    };

    if (p->category(1)) {
        ignoreImpactTimer_ = std::max(0.0f, ignoreImpactTimer_ - dt);
        if ((wall || ground) && ignoreImpactTimer_ == 0) {
            if (enabled(0xE)) {
                auto b = table_->create(0xE);
                auto* landing = dynamic_cast<zd_BehaviourHitLanding*>(b.get());
                if (landing) {
                    const f32 height = fallReference_ - object->zd_PosGet().z;
                    landing->configure(false, 0, 0, normal, surfaceVelocity, height);
                    zd_BehaviourHandle handle;
                    startDirect(handle, std::move(b));
                }
            }

            ignoreImpactTimer_ = ignoreImpactDuration_;
        }
    } else if ((p->category(0) || p->category(4) || p->category(2)) && !p->waterDepthOver(0.1f)) {
        ignoreImpactTimer_ = ignoreImpactDuration_;
        if (!ground && minFallSpeed_ <= -speed.z && p->canFall() && !isRunning(0x15) && enabled(0x15)) {
            zd_BehaviourHandle handle;
            startDirect(handle, table_->create(0x15));
        }
    }

    if (ground || !(speed.z < 0)) fallReference_ = object->zd_PosGet().z;
}

}  // namespace rabbids
