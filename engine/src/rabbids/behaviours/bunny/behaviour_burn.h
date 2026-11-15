#pragma once

#include "rabbids/behaviours/behaviour_hit.h"

namespace rabbids {

// 0x1025FC60 / 0x10346528: an independent, channel-free burn alongside the brain.
class zd_BehaviourBurn final : public zd_Behaviour {
public:
    i32 id() const override { return 0xA; }
    void init(const zd_Paf& paf) { paf_ = paf; } // 0x10262470
    void enter(bool resumed) override;
    i32 update(f32 dt, bool abort) override;

    // The DLL's exit (0x1019F8A0) is empty, including on abort.
private:
    zd_Paf paf_; // +8
    f32 duration_ = 0, damageClock_ = 0, afterDeath_ = 0; // +0x60..68
};

// 0x1025FB70 / 0x10324410: lethal burn tick and the burn death generic.
class zd_BehaviourBurnDeath final : public zd_BehaviourHit {
public:
    i32 id() const override { return 0xB; }
    void initBurn(const zd_Paf& paf) {
        paf_ = paf;
        kill_ = true;
    }

    void enter(bool resumed) override;
    void exit(bool aborted) override;
};

} // namespace rabbids
