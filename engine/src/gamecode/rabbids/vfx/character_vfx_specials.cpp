// rabbids::CharacterVFX's parts for the special zombies (docs/gameplay/zombie_types.md): the
// spitter's smoke.

#include "rabbids/puppet/puppet.h"
#include "rabbids/vfx/character_vfx.h"

namespace rabbids {

void CharacterVFX::spitterSmokeStart() {
    // 0x1026A210
    if (!spitterBodyFx_ && puppet_) spitterBodyFx_ = puppet_->effectSpawn(spitterBody_, boneDefault_, nullptr, false);
    spitter_ = true;
}

void CharacterVFX::spitterSmokeStop() {
    // 0x1026A250
    if (spitterBodyFx_) Puppet::effectDestroy(spitterBodyFx_);  // 0x10272820
    spitterBodyFx_ = nullptr;
    spitter_ = false;
}

void CharacterVFX::spitterArms() {
    // 0x1026A280: LeftForeArm, RightForeArm
    constexpr u32 kForearms[2] = {0x89B93A80u, 0x7257A1AAu};
    for (int i = 0; i < 2; i++) {
        zd_OBJRef*& fx = spitterArmFx_[i];
        if (spitter_ && !boneCut(kForearms[i])) {
            if (!fx && puppet_) fx = puppet_->effectSpawn(spitterArm_, kForearms[i], nullptr, false);
        } else if (fx) {
            Puppet::effectDestroy(fx);
        }
    }
}

}  // namespace rabbids
