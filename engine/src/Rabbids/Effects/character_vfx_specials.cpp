// rabbids::CharacterVFX's parts for the special zombies (docs/gameplay/zombie_types.md): the
// spitter's smoke, the super zombie's look.

#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Effects/character_vfx.h"

namespace rabbids {

void CharacterVFX::spitterSmokeStart() {
    // 0x1026A210
    if (!spitterBodyFx_ && puppet_)
        spitterBodyFx_ = puppet_->effectSpawn(m_Spitter_SFXTemplate_Body, m_BoneId_Default, nullptr, false);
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
        OBJRef*& fx = spitterArmFx_[i];
        if (spitter_ && !boneCut(kForearms[i])) {
            if (!fx && puppet_) fx = puppet_->effectSpawn(m_Spitter_SFXTemplate_Arm, kForearms[i], nullptr, false);
        } else if (fx) {
            Puppet::effectDestroy(fx);
        }
    }
}

void CharacterVFX::superLookStart() {
    // 0x1026AA30
    if (!puppet_) return;
    puppet_->channelSet(0x3D, true, 0x30);  // 0x102742D0
    if (!superBodyFx_)
        superBodyFx_ = puppet_->effectSpawn(m_SuperZombie_SFXTemplate_Body, m_BoneId_Default, nullptr, false);
    super_ = true;
}

void CharacterVFX::superLookStop() {
    // 0x1026AA80
    if (puppet_) puppet_->channelSet(0x3D, false, 0x30);
    if (superBodyFx_) Puppet::effectDestroy(superBodyFx_);  // 0x10272820
    super_ = false;
}

void CharacterVFX::superArms() {
    // 0x1026AAC0: LeftForeArm, RightForeArm (+0x2D0, the cut set)
    constexpr u32 kForearms[2] = {0x89B93A80u, 0x7257A1AAu};
    for (int i = 0; i < 2; i++) {
        OBJRef*& fx = superArmFx_[i];
        if (super_ && !boneCut(kForearms[i])) {
            if (!fx && puppet_) fx = puppet_->effectSpawn(m_SuperZombie_SFXTemplate_Arm, kForearms[i], nullptr, false);
        } else if (fx) {
            Puppet::effectDestroy(fx);
        }
    }
}

}  // namespace rabbids
