#include "snd/snk/kit.h"

#include "k3d/light.h"  // readModifierHeader

namespace snd {

SoundKit parseSoundKit(const res::Resource& resource) {
    resource.expectTag("SNK");
    SoundKit k;
    k.version = resource.version();
    if (k.version < 0x11) throw core::LoadError(core::format("sound kit version %u not supported", k.version));
    res::Reader r(resource.data());
    k.modifierFlags = k3d::readModifierHeader(r).flags;
    k.useBank = r.readU32() != 0;  // newSnk->m_useBank
    if (!k.useBank) {
        const size_t at = r.pos();
        k.soundKey = resource.keyAt(at, r.readU32());  // big::RefSerializer
        k.soundType = r.readU32();  // newSnk->m_soundFileType
    } else {
        const u32 n = r.readU32();  // newSnk->m_bankCount
        for (u32 i = 0; i < n; i++) {
            const size_t at = r.pos();
            k.banks.push_back(resource.keyAt(at, r.readU32()));
        }
    }
    k.playMode = r.readU32();       // u_PlayMode
    if (k.mode() == SoundKit::None) {
        k.complete = true;          // no player data
        return k;
    }
    // The activation zone and its activator (0x846F50: u8 1 = a micro id, else an object ref).
    auto activator = [&](bool& isMicro, u32& value) {
        isMicro = r.readU8() == 1;
        value = r.readU32();
    };
    bool stopIsMicro = true;
    u32 stopActivator = 0;
    switch (k.mode()) {
        case SoundKit::Zone:
            k.playZone = r.readU32();  // mpt_PlayerData->mu_PlayActivationZde
            activator(k.playActivatorIsMicro, k.playActivator);
            break;
        case SoundKit::Condition:  // KUHC condition graph (0x7AC550): not parsed
            return k;
        case SoundKit::MixState:
            k.playArg = r.readU32();
            break;
        default:
            break;
    }
    k.playCondition = r.readU8() != 0;  // an extra condition graph
    if (k.playCondition) return k;
    k.playDelay = r.readF32();
    k.playLimit = r.readU16();          // mu_PlayLimit
    k.stopLimit = r.readU16();          // mu_StopLimit
    k.stopMode = r.readU32();           // mu_StopMode
    switch (k.stopModeByte()) {
        case SoundKit::Zone:
            k.stopZone = r.readU32();   // mu_StopActivationZde
            activator(stopIsMicro, stopActivator);
            break;
        case SoundKit::Condition:
            return k;
        case SoundKit::MixState:
            r.readU32();
            break;
        default:
            break;
    }
    if (r.readU8() != 0) return k;      // stop condition graph
    k.stopDelay = r.readF32();
    k.localizerMode = r.readU16();      // mu_LocalizerMode
    k.localizerFlag = r.readU16();      // mu_LocalizerFlag
    r.skip(8);                          // +0x3C, +0x40
    k.maxInstance = r.readU32();        // mu_MaxInstance
    k.complete = true;                  // the localizer tables follow; not needed yet
    return k;
}

}  // namespace snd
