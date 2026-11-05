#pragma once

#include "rabbids/behaviours/behaviour_hit.h"

namespace rabbids {

// Vtable 0x10324478; factory 0x10090CE0 (zombie behaviour 0xE).
class zd_BehaviourHitLanding : public zd_BehaviourHit {
public:
    i32 id() const override { return 0xE; }
    void configure(bool quiet, f32 damage, f32 impulse, core::Vec3 normal, core::Vec3 surfaceVelocity, f32 height);
    void enter(bool resumed) override;

private:
    core::Vec3 normal_, surfaceVelocity_, sight_;  // +0x88, +0x94, +0xA0
    f32 height_ = 0;                              // +0xAC
    bool quiet_ = false;                          // +0xB0
};

}  // namespace rabbids
