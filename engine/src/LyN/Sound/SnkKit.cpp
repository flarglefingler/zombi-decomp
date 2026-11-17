#include "Sound/SnkKit.h"

#include <cstring>
#include <algorithm>
#include <cmath>

#include "K3D/light.h"

// SnkKit (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   kit.cpp                            (no class of its own)
//   SnkKit.cpp                  (no class of its own)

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

// Built with -ffp-contract=off (CMakeLists.txt): the sums run in the exe's operation order.
namespace {

constexpr f32 kMinDistance = 1e-05f;       // a distance under it counts as this (0x6E1CF0)
constexpr f32 kCoincident = 100000.0f;     // the inverse distance of a source on the micro
constexpr f32 kFarthest = 1e+06f;          // where the search for the nearest object starts

// 0x479410
f32 distance(Gear::Vec3 a, Gear::Vec3 b) {
    const f32 z = (a.z - b.z) * (a.z - b.z);
    return std::sqrt((a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + z);
}

}  // namespace

std::optional<Gear::Vec3> localizerPlace(const std::vector<LocalizerObject>& found, u32 count, Gear::Vec3 micro,
                                         bool toNearest) {
    Gear::Vec3 sum;
    f32 totalWeight = 0;
    f32 nearest = kFarthest;

    for (const LocalizerObject& object : found) {
        const f32 d = distance(object.position, micro);
        nearest = std::min(nearest, d);

        f32 inverse = d >= kMinDistance ? 1.0f / d : kCoincident;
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
        const f32 inverse = 1.0f / length;
        direction = {inverse * direction.x, inverse * direction.y, inverse * direction.z};
    } else {
        direction = {};
    }

    const f32 reach = kMinDistance - nearest < 0.0f ? nearest : kMinDistance;
    return Gear::Vec3{micro.x + direction.x * reach, micro.y + direction.y * reach, micro.z + direction.z * reach};
}

}  // namespace LyN::Sound
