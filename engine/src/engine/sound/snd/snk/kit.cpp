#include "snd/snk/kit.h"

#include <cstring>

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
        const size_t at = r.pos();
        const u32 raw = r.readU32();
        value = isMicro ? raw : resource.keyAt(at, raw);  // mu_MicId, or m_ref.m_key (0: none)
    };
    // 0x7AC550: read the KUHC archive and retain its reference relocations.
    auto trigger = [&](SoundKit::TriggerSlot slot) {
        const size_t start = r.pos();
        const u8* header = r.take(16);
        if (std::memcmp(header, "KUHC", 4) != 0) throw core::LoadError("sound kit: invalid trigger stock");
        const size_t size = core::readU32(header + 8) & 0x7FFFFFFFu;
        r.skip(size);
        auto& stock = k.triggers[slot];
        stock.bytes.assign(header, header + 16 + size);
        for (const res::Ref& ref : resource.refs()) {
            if (!ref.resolvedByLoader() && start <= ref.role && ref.role < r.pos())
                stock.refs.push_back({ref.key, ref.flags, u32(ref.role - start)});
        }
    };
    switch (k.mode()) {
        case SoundKit::Zone:
            k.playZone = r.readU32();  // mpt_PlayerData->mu_PlayActivationZde
            activator(k.playActivatorIsMicro, k.playActivator);
            break;
        case SoundKit::Condition:
            trigger(SoundKit::PlayTest);
            break;
        case SoundKit::MixState:
            k.playArg = r.readU32();
            break;
        default:
            break;
    }
    if (r.readU8() != 0) trigger(SoundKit::PlayExec);
    k.playDelay = r.readF32();
    k.playLimit = r.readU16();          // mu_PlayLimit
    k.stopLimit = r.readU16();          // mu_StopLimit
    k.stopMode = r.readU32();           // mu_StopMode
    switch (k.stopModeByte()) {
        case SoundKit::Zone:
            k.stopZone = r.readU32();   // mu_StopActivationZde
            activator(k.stopActivatorIsMicro, k.stopActivator);
            break;
        case SoundKit::Condition:
            trigger(SoundKit::StopTest);
            break;
        case SoundKit::MixState:
            k.stopArg = r.readU32();
            break;
        default:
            break;
    }
    if (r.readU8() != 0) trigger(SoundKit::StopExec);
    k.stopDelay = r.readF32();
    k.localizerMode = r.readU16();      // mu_LocalizerMode
    k.localizerFlag = r.readU16();      // mu_LocalizerFlag
    r.skip(8);                          // +0x3C, +0x40
    k.maxInstance = r.readU32();        // mu_MaxInstance
    k.complete = true;                  // the localizer tables follow; not needed yet
    return k;
}

}  // namespace snd
