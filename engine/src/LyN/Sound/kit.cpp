#include "Sound/Snk/kit.h"

#include <cstring>

#include "K3D/light.h"  // readModifierHeader

namespace LyN::Sound {
namespace {

// The localizer tables after mu_MaxInstance (0x80B8B0): mu_LocalizerCount, then by the mode: 3, 4 and 5 a pair
// (an object's reference, a weight in mB) per localizer (+0x48 / +0x4C of the player data), 6 per entry a channel
// (+0x4C) and its own list of such pairs (+0x50, three words each). Other modes read nothing.
void parseLocalizers(SoundKit& k, LyN::Resource::Reader& r, const LyN::Resource::Resource& resource) {
    k.localizerCount = r.readU32();  // mu_LocalizerCount (+0x44)
    if (k.localizerCount == 0) return;
    auto pair = [&]() {
        SoundKit::Localizer l;
        const size_t at = r.pos();
        l.object = resource.keyAt(at, r.readU32());
        l.weightMb = i32(r.readU32());

        return l;
    };

    switch (k.localizerMode) {
        case 3:
        case 4:
        case 5:
            for (u32 i = 0; i < k.localizerCount; i++) k.localizers.push_back(pair());
            break;
        case 6:
            for (u32 i = 0; i < k.localizerCount; i++) {
                SoundKit::ChannelLocalizer c;
                c.channel = r.readU32();
                const u32 n = r.readU32();  // pt_ChannelLocalizer->u_LocalizerCount
                for (u32 j = 0; j < n; j++) c.objects.push_back(pair());
                k.channelLocalizers.push_back(std::move(c));
            }

            break;
        default:
            break;
    }
}

}  // namespace

SoundKit parseSoundKit(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNK");
    SoundKit k;
    k.version = resource.version();
    if (k.version < 0x11) throw Gear::LoadError(Gear::format("sound kit version %u not supported", k.version));
    LyN::Resource::Reader r(resource.data());
    k.modifierFlags = LyN::K3D::readModifierHeader(r).flags;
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
    if (k.mode() == SoundKit::kNone) {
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
        if (std::memcmp(header, "KUHC", 4) != 0) throw Gear::LoadError("sound kit: invalid trigger stock");
        const size_t size = Gear::readU32(header + 8) & 0x7FFFFFFFu;
        r.skip(size);
        auto& stock = k.triggers[slot];
        stock.bytes.assign(header, header + 16 + size);
        for (const LyN::Resource::Ref& ref : resource.refs()) {
            if (!ref.resolvedByLoader() && start <= ref.role && ref.role < r.pos())
                stock.refs.push_back({ref.key, ref.flags, u32(ref.role - start)});
        }
    };

    switch (k.mode()) {
        case SoundKit::kZone:
            k.playZone = r.readU32();  // mpt_PlayerData->mu_PlayActivationZde
            activator(k.playActivatorIsMicro, k.playActivator);
            break;
        case SoundKit::kCondition:
            trigger(SoundKit::kPlayTest);
            break;
        case SoundKit::kMixState:
            k.playArg = r.readU32();
            break;
        default:
            break;
    }

    if (r.readU8() != 0) trigger(SoundKit::kPlayExec);
    k.playDelay = r.readF32();
    k.playLimit = r.readU16();          // mu_PlayLimit
    k.stopLimit = r.readU16();          // mu_StopLimit
    k.stopMode = r.readU32();           // mu_StopMode
    switch (k.stopModeByte()) {
        case SoundKit::kZone:
            k.stopZone = r.readU32();   // mu_StopActivationZde
            activator(k.stopActivatorIsMicro, k.stopActivator);
            break;
        case SoundKit::kCondition:
            trigger(SoundKit::kStopTest);
            break;
        case SoundKit::kMixState:
            k.stopArg = r.readU32();
            break;
        default:
            break;
    }

    if (r.readU8() != 0) trigger(SoundKit::kStopExec);
    k.stopDelay = r.readF32();
    k.localizerMode = r.readU16();      // mu_LocalizerMode
    k.localizerFlag = r.readU16();      // mu_LocalizerFlag
    k.localizerZone = r.readU32();      // +0x3C: mode 1's zone index (0x6E1C60), -1 for none
    k.localizerRange = r.readU32();     // +0x40 (-1 is read as 0xFF)
    if (k.localizerRange == 0xFFFFFFFFu) k.localizerRange = 0xFF;
    k.maxInstance = r.readU32();        // mu_MaxInstance
    parseLocalizers(k, r, resource);
    k.complete = true;

    return k;
}

}  // namespace LyN::Sound
