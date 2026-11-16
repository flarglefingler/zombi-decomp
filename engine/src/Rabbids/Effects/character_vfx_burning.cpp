#include "Rabbids/Effects/character_vfx.h"

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

bool CharacterVFX::quiet() const {
    // 0x10265D00: not burning (+0x1B6), electrified (+0x1B7: T65, never), decaying (+0x1BE) or
    // fading (+0x356), and the burning body's (+0x214) and arms' (+0x21C, +0x220) copies gone
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto gone = [&](OBJRef* ref) { return !ref || !ai.SCR_ObjRefResolve(ref); };

    return !burning_ && !decaying_ && !burnFade_ && gone(burnBodyFx_) && gone(burnArmFx_[0]) && gone(burnArmFx_[1]);
}

void CharacterVFX::burnStart() {
    // 0x10265A60: Burning replaces putrefaction/electricity, once per ignition.
    if (burning_ || decaying_ || !enabled_ || !puppet_) return;
    burning_ = true;
    hook("burn 0x10265A60");
    puppet_->channelSet(0xB, false, 0x7F);
    puppet_->channelSet(0xD, false, 0x7F);
    puppet_->channelSet(0xC, true, 0x7F);
    burnBodyFx_ = puppet_->effectSpawn(burnBody_, m_BoneId_Default, nullptr, false);
    burnLightFx_ = puppet_->effectSpawn(burnLight_, m_BoneId_Default, nullptr, false);
    puppet_->playSound(100, burnSound_, -1, -1, 0);
}

void CharacterVFX::burnStop() {
    // 0x10265B20: release the emitters and start the 1.5 s transition to BlackBurnt.
    if (!burning_) return;
    burning_ = false;
    hook("burn stop 0x10265B20");
    Puppet::effectDestroy(burnBodyFx_);
    Puppet::effectDestroy(burnLightFx_);
    burnFadeClock_ = 0;
    burnFade_ = true;
    puppet_->channelSet(0x10, true, 0x7F);
    puppet_->channelFloatSet(0x10, 0x10006, 0);

    // +0x1E0/+0x1E4 also cache normal visual / ashes material ids; the decay
    // consumer uses the existing channel B rather than reading these ids.
    decayTemplate_ = ashesDecay_; // +0x1EC, consumed by 0x10265D90
    soundListStop(burnSound_);
}

void CharacterVFX::burnArms() {
    // 0x10265C10: independent emitters, released when the forearm is cut.
    constexpr u32 bones[] = {0x89B93A80u, 0x7257A1AAu};
    for (int i = 0; i < 2; ++i) {
        if (burning_ && !boneCut(bones[i])) {
            if (!burnArmFx_[i] && puppet_) burnArmFx_[i] = puppet_->effectSpawn(burnArm_, bones[i], nullptr, false);
        } else if (burnArmFx_[i])
            Puppet::effectDestroy(burnArmFx_[i]);
    }
}

void CharacterVFX::burnFadeUpdate(f32 dt) {
    // Tail of 0x1026AC20. BlackBurnt remains enabled after this transition.
#pragma clang fp contract(off)
    if (!burnFade_) return;
    burnFadeClock_ += dt;
    if (burnFadeClock_ < 1.5f) {
        const f32 value = (1.5f - burnFadeClock_) * 0.6666667f;
        puppet_->channelFloatSet(0xC, 0x10006, value);
        puppet_->channelFloatSet(0x10, 0x10006, 1.0f - value);
    } else {
        burnFade_ = false;
        hook("burn faded 0x1026AC20");
        puppet_->channelSet(0xC, false, 0x7F);
    }
}

} // namespace Rabbids
