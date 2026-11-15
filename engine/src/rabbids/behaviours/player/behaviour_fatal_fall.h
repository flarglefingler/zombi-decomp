#pragma once

#include "rabbids/behaviours/behaviour.h"
#include "rabbids/sound/sound_kit_player.h"

// Player behavior 0x29, vtable 0x1031A764: the airborne fatal-fall fallback.
namespace rabbids {

class zd_BehaviourFatalFall final : public zd_Behaviour {
public:
    i32 id() const override { return 0x29; }
    void enter(bool resumed) override;        // 0x100F79D0
    i32 update(f32 dt, bool abort) override;  // 0x100FF280
    i32 stop(i32 reason) override;            // 0x100F9640

private:
    zd_SoundInstanceList sound_;  // +8: item 24 from sound kit 1
};

}  // namespace rabbids
