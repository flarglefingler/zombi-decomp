#pragma once

#include "rabbids/behaviours/behaviour.h"

namespace rabbids {
class InteractiveTemplate;
class MountedWeapon;

// 0x100D8850, vtable 0x1031AA08: the actor's mounted-gun interaction (0x5B).
class zd_BehaviourMountedWeapon final : public zd_Behaviour {
public:
    zd_BehaviourMountedWeapon(InteractiveTemplate* interaction = nullptr, MountedWeapon* weapon = nullptr)
        : template_(interaction), weapon_(weapon) {}
    i32 id() const override { return 0x5B; }
    void enter(bool resumed) override;        // 0x100F7C50
    i32 update(f32 dt, bool abort) override;  // 0x101005B0
    void exit(bool aborted) override;         // 0x100F97E0

private:
    i32 state_ = 0;
    core::Vec3 initialSight_{};
    InteractiveTemplate* template_ = nullptr;
    MountedWeapon* weapon_ = nullptr;
    i32 cancelCount_ = 0;
    bool exitActionStarted_ = false;
};
}  // namespace rabbids
