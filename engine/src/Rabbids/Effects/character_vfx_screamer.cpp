// rabbids::CharacterVFX's screamer parts (docs/gameplay/zombie_types.md 9.1, 9.2): his aura (and a
// screamer's spawns' for a while) and the scream's burst, both on Spine2.

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Effects/character_vfx.h"

namespace rabbids {

namespace {
constexpr u32 kSpine2 = 0x1630ABF4;
}  // namespace

void CharacterVFX::screamerAuraStart() {
    // 0x10269D50
    if (!screamerAuraFx_ && puppet_)
        screamerAuraFx_ = puppet_->effectSpawn(m_Screamer_SFXTemplate, kSpine2, nullptr, false);
}

void CharacterVFX::screamerAuraStop() {
    // 0x10269D90
    if (screamerAuraFx_) Puppet::effectDestroy(screamerAuraFx_);  // 0x10272820
    screamerAuraFx_ = nullptr;
}

void CharacterVFX::screamBurstStart() {
    // 0x10269CC0: not while the last one still lives
    if (screamBurstFx_ && g_AIFunctionTable->SCR_ObjRefResolve(screamBurstFx_)) return;
    if (puppet_) screamBurstFx_ = puppet_->effectSpawn(m_Screamer_ScreamSFXTemplate, kSpine2, nullptr, true);
}

void CharacterVFX::screamBurstStop() {
    // 0x10269D20
    if (screamBurstFx_) Puppet::effectDestroy(screamBurstFx_);
    screamBurstFx_ = nullptr;
}

}  // namespace rabbids
