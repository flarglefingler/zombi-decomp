#include "Sound/SnkKit.h"

#include <cstring>
#include <algorithm>
#include <cmath>

#include "K3D/Lights.h"

// The sound kit's loader and the localizer's place.
//   parseSoundKit   reads a .skm (tag SNK, loader 0x80B8B0): the sound or the banks, the play and stop modes with their
//                   KUHC condition stocks, the delays and limits, and the localizer tables.
//   localizerPlace  0x6E1CF0: the weighted mean of the localizer objects' positions against the listener's micro
//                   (SoundKit's localizer modes 3, 4 and 7).
// Built with -ffp-contract=off (CMakeLists.txt, flagged because of localizerPlace's float sums): no float expression
// here is split into intermediates or reassociated.
// Was: kit.cpp (parseSoundKit), kit_localizer.cpp (localizerPlace).
// Docs: docs/formats/sound.md (the sound kit and its player).

namespace LyN::Sound {

namespace {

// The oldest sound kit version the loader reads (the files are version 17)
constexpr u32 kMinimumKitVersion = 0x11;

// The file's -1, which the localizer range holds when unset (it is read as SoundKit::kLocalizerRangeObject)
constexpr u32 kFileMinusOne = 0xFFFFFFFFu;

// A trigger stock (0x7AC550): a KUHC archive whose 16-byte header holds the size of the rest, at +8, in its low 31 bits
constexpr size_t kTriggerHeaderSize = 16;
constexpr u32 kTriggerSizeMask = 0x7FFFFFFFu;

// The localizer tables after mu_MaxInstance (0x80B8B0): mu_LocalizerCount, then by the mode: 3, 4 and 5 a pair
// (an object's reference, a weight in mB) per localizer (+0x48 / +0x4C of the player data), 6 per entry a channel
// (+0x4C) and its own list of such pairs (+0x50, three words each). Other modes read nothing.
void parseLocalizers(SoundKit& kit, LyN::Resource::Reader& reader, const LyN::Resource::Resource& resource) {
    kit.localizerCount = reader.readU32();  // mu_LocalizerCount (+0x44)
    if (kit.localizerCount == 0) return;

    auto readLocalizer = [&]() {
        SoundKit::Localizer localizer;
        const size_t at = reader.pos();
        localizer.object = resource.keyAt(at, reader.readU32());
        localizer.weightMb = i32(reader.readU32());

        return localizer;
    };

    switch (kit.localizerMode) {
        case SoundKit::kLocalizerWeightedCentre:
        case SoundKit::kLocalizerTowardsCentre:
        case SoundKit::kLocalizerChannelObjects:
            for (u32 i = 0; i < kit.localizerCount; i++) kit.localizers.push_back(readLocalizer());
            break;
        case SoundKit::kLocalizerChannelCentres:
            for (u32 i = 0; i < kit.localizerCount; i++) {
                SoundKit::ChannelLocalizer channelLocalizer;
                channelLocalizer.channel = reader.readU32();
                const u32 objectCount = reader.readU32();  // pt_ChannelLocalizer->u_LocalizerCount
                for (u32 j = 0; j < objectCount; j++) channelLocalizer.objects.push_back(readLocalizer());
                kit.channelLocalizers.push_back(std::move(channelLocalizer));
            }

            break;
        default:
            break;
    }
}

}  // namespace

SoundKit parseSoundKit(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNK");
    SoundKit kit;
    kit.version = resource.version();
    if (kit.version < kMinimumKitVersion)
        throw Gear::LoadError(Gear::format("sound kit version %u not supported", kit.version));

    LyN::Resource::Reader reader(resource.data());
    kit.modifierFlags = LyN::K3D::readModifierHeader(reader).flags;

    kit.useBank = reader.readU32() != 0;  // newSnk->m_useBank
    if (!kit.useBank) {
        const size_t at = reader.pos();
        kit.soundKey = resource.keyAt(at, reader.readU32());  // big::RefSerializer
        kit.soundType = reader.readU32();                     // newSnk->m_soundFileType
    } else {
        const u32 bankCount = reader.readU32();  // newSnk->m_bankCount
        for (u32 i = 0; i < bankCount; i++) {
            const size_t at = reader.pos();
            kit.banks.push_back(resource.keyAt(at, reader.readU32()));
        }
    }

    kit.playMode = reader.readU32();  // u_PlayMode
    if (kit.mode() == SoundKit::kNone) {
        kit.complete = true;  // no player data
        return kit;
    }

    // The activation zone and its activator (0x846F50: u8 1 = a micro id, else an object ref).
    auto readActivator = [&](bool& isMicro, u32& value) {
        isMicro = reader.readU8() == 1;
        const size_t at = reader.pos();
        const u32 raw = reader.readU32();
        value = isMicro ? raw : resource.keyAt(at, raw);  // mu_MicId, or m_ref.m_key (0: none)
    };

    // 0x7AC550: read the KUHC archive and retain its reference relocations.
    auto readTrigger = [&](SoundKit::TriggerSlot slot) {
        const size_t start = reader.pos();
        const u8* header = reader.take(kTriggerHeaderSize);

        // The "KUHC" tag stays inline: a named string changes the compiled parse
        if (std::memcmp(header, "KUHC", 4) != 0) throw Gear::LoadError("sound kit: invalid trigger stock");

        const size_t size = Gear::readU32(header + 8) & kTriggerSizeMask;
        reader.skip(size);

        auto& stock = kit.triggers[slot];
        stock.bytes.assign(header, header + kTriggerHeaderSize + size);
        for (const LyN::Resource::Ref& ref : resource.refs()) {
            if (!ref.resolvedByLoader() && start <= ref.role && ref.role < reader.pos())
                stock.refs.push_back({ref.key, ref.flags, u32(ref.role - start)});
        }
    };

    // The play side: the zone and activator, the condition graph or the scene-mix group, by the mode
    switch (kit.mode()) {
        case SoundKit::kZone:
            kit.playZone = reader.readU32();  // mpt_PlayerData->mu_PlayActivationZde
            readActivator(kit.playActivatorIsMicro, kit.playActivator);
            break;
        case SoundKit::kCondition:
            readTrigger(SoundKit::kPlayTest);
            break;
        case SoundKit::kMixState:
            kit.playArg = reader.readU32();
            break;
        default:
            break;
    }

    if (reader.readU8() != 0) readTrigger(SoundKit::kPlayExec);

    kit.playDelay = reader.readF32();
    kit.playLimit = reader.readU16();  // mu_PlayLimit
    kit.stopLimit = reader.readU16();  // mu_StopLimit
    kit.stopMode = reader.readU32();   // mu_StopMode

    // The stop side, the same encoding
    switch (kit.stopModeByte()) {
        case SoundKit::kZone:
            kit.stopZone = reader.readU32();  // mu_StopActivationZde
            readActivator(kit.stopActivatorIsMicro, kit.stopActivator);
            break;
        case SoundKit::kCondition:
            readTrigger(SoundKit::kStopTest);
            break;
        case SoundKit::kMixState:
            kit.stopArg = reader.readU32();
            break;
        default:
            break;
    }

    if (reader.readU8() != 0) readTrigger(SoundKit::kStopExec);

    kit.stopDelay = reader.readF32();
    kit.localizerMode = reader.readU16();   // mu_LocalizerMode
    kit.localizerFlag = reader.readU16();   // mu_LocalizerFlag
    kit.localizerZone = reader.readU32();   // +0x3C: mode 1's zone index (0x6E1C60), -1 for none
    kit.localizerRange = reader.readU32();  // +0x40 (-1 is read as 0xFF)
    if (kit.localizerRange == kFileMinusOne) kit.localizerRange = SoundKit::kLocalizerRangeObject;

    kit.maxInstance = reader.readU32();  // mu_MaxInstance
    parseLocalizers(kit, reader, resource);
    kit.complete = true;

    return kit;
}

// Built with -ffp-contract=off (CMakeLists.txt): the sums run in the exe's operation order.
namespace {

constexpr f32 kMinDistance = 1e-05f;    // a distance under it counts as this (0x6E1CF0)
constexpr f32 kCoincident = 100000.0f;  // the inverse distance of a source on the micro
constexpr f32 kFarthest = 1e+06f;       // where the search for the nearest object starts

// 0x479410
f32 distance(Gear::Vec3 from, Gear::Vec3 to) {
    const f32 zSquared = (from.z - to.z) * (from.z - to.z);
    return std::sqrt((from.y - to.y) * (from.y - to.y) + (from.x - to.x) * (from.x - to.x) + zSquared);
}

}  // namespace

std::optional<Gear::Vec3> localizerPlace(const std::vector<LocalizerObject>& found, u32 count, Gear::Vec3 micro,
                                         bool toNearest) {
    Gear::Vec3 sum;
    f32 totalWeight = 0;
    f32 nearest = kFarthest;

    for (const LocalizerObject& object : found) {
        const f32 distanceToMicro = distance(object.position, micro);
        nearest = std::min(nearest, distanceToMicro);

        f32 inverse = distanceToMicro >= kMinDistance ? 1.0f / distanceToMicro : kCoincident;
        inverse = inverse * inverse;
        const f32 weight = object.weight * inverse;

        // 0x4BC970
        sum.x = sum.x + object.position.x * weight;
        sum.y = sum.y + object.position.y * weight;
        sum.z = sum.z + object.position.z * weight;
        totalWeight = totalWeight + weight;
    }

    if (found.empty()) return std::nullopt;

    const f32 scale = 1.0f / totalWeight;
    Gear::Vec3 place{sum.x * scale, sum.y * scale, sum.z * scale};
    if (!toNearest || count <= 1) return place;

    // 0x498C00: the unit vector from the micro to the mean (zero when they coincide)
    Gear::Vec3 direction{place.x - micro.x, place.y - micro.y, place.z - micro.z};
    const f32 length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (length != 0.0f) {
        const f32 inverseLength = 1.0f / length;
        direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    } else {
        direction = {};
    }

    // The distance to put the place at: the nearest object's, or kMinDistance when that is below it. The test keeps its
    // shape (the difference against zero, not nearest < kMinDistance: a float expression of a flagged file)
    const f32 reach = kMinDistance - nearest < 0.0f ? nearest : kMinDistance;
    return Gear::Vec3{micro.x + direction.x * reach, micro.y + direction.y * reach, micro.z + direction.z * reach};
}

}  // namespace LyN::Sound
