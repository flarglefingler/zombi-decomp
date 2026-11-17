#include "Sound/SLib/System/Micro.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/System/SLibSystem.h"

// The SLib micros (the listeners): the system's use of the one FPS micro, the micro configuration reader and the sets'
// micro-angle insert (type 27). This file is built with -ffp-contract=off: every float expression below keeps the
// exe's shape and order.
//   System::microAngle   what the system feeds the insert for one set instance (0x5C8A20 -> 0x5F6320 -> 0x5F6450)
//   parseMicroConfig     the .mic reader 0x5EAC20
//   micAngle             the insert's computation 0x5F6450 (levels 0x5F6340, cutoffs, the weights 0x5E0830)
// Was: SystemMicro.cpp, MicroConfig.cpp, MicAngle.cpp.
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

namespace {

// ---- The micro configuration file (.mic, reader 0x5EAC20) ----

constexpr u32 kMicVersionMask = 0xFFFF0000u;  // the head word keeps the version in its high half...
constexpr u32 kMicVersion = 0x10080000u;      // ...and only version 0x1008 is read
constexpr u32 kMicVersionShift = 16;          // the version as printed: the high half
constexpr u32 kMicCountMask = 0xFFFF;         // ...and the micro count in its low half

// The tagged blocks.
constexpr u32 kTagMicroDef = 0x10000;  // one micro definition
constexpr u32 kTagWord = 0x10004;      // one word, skipped
constexpr u32 kTagEnd = 0x10005;       // the end of the blocks
constexpr u32 kTagTable = 0x10006;     // the names: a count and an element size, then the elements, skipped
constexpr u32 kTagWords = 0x10007;     // the 16 slots' words: a count, then that many words, skipped
constexpr u32 kTagMicFlags = 0x10008;  // the mic's flags, skipped

constexpr u32 kMicInsertTypeAngle = 1;  // the only micro insert type the shipped file has (0x5F7440)

// ---- The micro's use ----

constexpr u32 kMicroMaskIdBits = 31;  // a micro's id selects its bit of the set's micro mask modulo 32 (0x5C9010)

// ---- The angle insert (0x5F6450) ----

constexpr f32 kRadiansToDegrees = std::bit_cast<f32>(0x42652EE1u);  // 0x00C8C964
constexpr f32 kPi = std::bit_cast<f32>(0x40490FDBu);                // 0x00C6C3C0

constexpr u32 kLevelRegisterCount = 6;            // [I] the six micro level registers of an instance
constexpr f32 kMillibelsPerDecibel = 100.0f;      // the curves give dB, the level is kept in millibels
constexpr f32 kNearZero = 1.0e-7f;                // a distance or a weight below this counts as 0
constexpr f32 kWeightAtZeroDistance = 100000.0f;  // the weight 1 / distance has when the distance is ~0
constexpr f32 kMaxWeight = 1.0e6f;                // the weight clamps here
constexpr f32 kOpenCutoff = 20000.0f;             // 0x00C8C594: the cutoff when no curve lowers it, Hz

// 0x5F6340's two terms and 0x5F6450's cutoff terms clamp the argument to the curve's own x range
f32 clampTo(const LyN::K3D::Curve& curve, f32 x) {
    if (x - curve.minX < 0.0f) x = curve.minX;
    if (curve.maxX - x < 0.0f) x = curve.maxX;
    return x;
}

// 0x5F6340: the level in millibels, the angle curve's value times 100 and the distance curve's, each rounded half away
// from zero
i32 levelOf(const MicAngleMicro& micro, f32 distance, f32 angle) {
    i32 level = 0;
    if (micro.volumeAngle) {
        const f32 scaled = micro.volumeAngle->evaluate(clampTo(*micro.volumeAngle, angle)) * kMillibelsPerDecibel;
        level = i32(scaled <= 0.0f ? scaled - 0.5f : scaled + 0.5f);
    }

    if (micro.volumeDistance) {
        const f32 scaled =
            micro.volumeDistance->evaluate(clampTo(*micro.volumeDistance, distance)) * kMillibelsPerDecibel;
        return i32(0.0f < scaled ? scaled + 0.5f : scaled - 0.5f) + level;
    }

    return level;
}

}  // namespace

// The set's insert type 27 for one instance (the update event 1, 0x5C8A20 -> vt+4 0x5F6320 -> 0x5F6450): the micros
// are SLib's (0x5E0CC0), here the one FPS micro, at the camera, looking along the listener's forward axis.
// `level` is what the instance's register of that micro gets (0x5E1BA0: its +0x184), `cutoff` the weighted mean of
// the angle low-pass cutoffs, which joins the instance's lowest cutoff (+0x30). False when no micro of the set's mask
// has the angle insert (the instance is then untouched).
bool System::microAngle(const SoundSet& set, Gear::Vec3 source, Millibel& level, u32& cutoff) const {
    if (microConfig_.micros.empty() || !microConfig_.micros[0].hasAngleInsert) return false;

    const MicroDef& def = microConfig_.micros[0];
    MicAngleMicro micro;
    micro.position = listener_.position;
    micro.forward = listener_.forward;
    micro.index = 0;
    micro.level = def.level;
    micro.volumeAngle = micCurves_[0].get();
    micro.filterAngle = micCurves_[1].get();
    micro.volumeDistance = micCurves_[2].get();
    micro.filterDistance = micCurves_[3].get();
    micro.configured = def.hasAngleInsert;
    micro.inMask = (set.microMask >> (def.id & kMicroMaskIdBits) & 1) != 0;  // 0x5C9010
    const MicAngleResult result = micAngle(source, std::span<const MicAngleMicro>(&micro, 1));
    if (!result.applied) return false;

    level = result.levels.empty() ? 0 : result.levels.front().level;
    cutoff = result.cutoff;

    return true;
}

MicroConfig parseMicroConfig(const LyN::Resource::Resource& resource) {
    // 0x5EAC20: the version and the micro count (u32: the version in the high half), then tagged blocks until the tag
    // 0x10005. Only the micro definitions (0x10000) are kept; 0x10002 / 0x10003 (lists of objects the PC file does not
    // have), 0x10004, 0x10006 / 0x10007 (the names and the 16 slots' words, skipped) and 0x10008 (the mic's flags) are
    // read to stay in step.
    resource.expectTag("MIC_");
    LyN::Resource::Reader reader(resource.data());
    const u32 head = reader.readU32();
    const u32 version = head & kMicVersionMask;

    if (version != kMicVersion) throw Gear::LoadError(Gear::format(".mic version %#x", head >> kMicVersionShift));
    MicroConfig config;
    config.micros.resize(head & kMicCountMask);
    for (;;) {
        const u32 tag = reader.readU32();
        if (tag == kTagEnd) break;
        switch (tag) {
            case kTagMicroDef: {
                const u32 index = reader.readU32();
                if (index >= config.micros.size()) throw Gear::LoadError(".mic: micro past the count");

                MicroDef& def = config.micros[index];
                def.id = reader.readU32();
                def.level = i32(reader.readU32());                // m_microLevel
                def.panCosInside[0] = reader.readF32();           // m_panCosInside[0]
                def.panCosOutside[0] = reader.readF32();          // m_panCosOutside[0]
                def.panCosInside[1] = reader.readF32();           // m_panCosInside[1]
                def.panCosOutside[1] = reader.readF32();          // m_panCosOutside[1]
                def.flags = reader.readU32();                     // m_microFlags
                def.physicalOutput = i32(reader.readU32());       // i32_PhysicalOutput
                const u32 insertCount = reader.readU32();         // u_InsertNb
                for (u32 i = 0; i < insertCount; i++) {
                    const u32 type = reader.readU32();
                    if (type != kMicInsertTypeAngle)
                        throw Gear::LoadError(Gear::format(".mic: micro insert type %u", type));
                    reader.readU32();  // 0x5F7440: a version
                    auto readKey = [&] {
                        const size_t at = reader.pos();
                        return resource.keyAt(at, reader.readU32());
                    };

                    def.hasAngleInsert = true;
                    def.angleInsert.volumeAngle = readKey();
                    def.angleInsert.filterAngle = readKey();
                    def.angleInsert.volumeDistance = readKey();
                    def.angleInsert.filterDistance = readKey();
                }

                break;
            }

            case kTagWord:
                reader.skip(4);
                break;

            case kTagTable: {
                const u32 count = reader.readU32();
                const u32 size = reader.readU32();
                reader.skip(size_t(count) * size);
                break;
            }

            case kTagWords:
                reader.skip(size_t(reader.readU32()) * 4);
                break;

            case kTagMicFlags:
                reader.skip(2);
                break;

            default:
                throw Gear::LoadError(Gear::format(".mic: tag %#x", tag));
        }
    }

    return config;
}

MicAngleResult micAngle(Gear::Vec3 source, std::span<const MicAngleMicro> micros) {
    MicAngleResult out;
    i32 levels[kLevelRegisterCount];
    for (i32& registerLevel : levels) registerLevel = kSilence;

    f32 weightSum = 0.0f;    // [EBP-0x10]
    f32 weightedSum = 0.0f;  // [EBP-0xC]
    for (const MicAngleMicro& micro : micros) {
        if (!micro.inMask || !micro.configured) continue;

        // The vector from the micro to the source (the source's own offset, 0x5C7030, is none)
        const f32 x = (0.0f + source.x) - micro.position.x;
        const f32 y = (0.0f + source.y) - micro.position.y;
        const f32 z = (0.0f + source.z) - micro.position.z;
        const f32 distanceSq = (y * y + x * x) + z * z;
        const f32 distance = std::sqrt(distanceSq);
        f32 weight = kNearZero < std::fabs(distance) ? 1.0f / distance : kWeightAtZeroDistance;

        // 0x5E0830: the micro's level scales the weight
        weight = mbToLinear(micro.level) * weight;
        if (weight < kNearZero)
            weight = 0.0f;
        else if (kMaxWeight < weight)
            weight = kMaxWeight;

        // The angle against the micro's forward axis, in degrees
        const f32 forwardSq =
            (micro.forward.y * micro.forward.y + micro.forward.x * micro.forward.x) + micro.forward.z * micro.forward.z;
        const f32 dot = (micro.forward.y * y + micro.forward.x * x) + micro.forward.z * z;
        const f32 product = forwardSq * distanceSq;
        f32 radians;

        if (-product < 0.0f) {
            const f32 cosine = dot / std::sqrt(product);
            if (cosine < 1.0f)
                radians = -1.0f < cosine ? std::acos(cosine) : kPi;
            else
                radians = 0.0f;
        } else {
            radians = std::acos(0.0f);  // (a source on the micro, or an axis of no length: acosf(0), 90 degrees)
        }

        const f32 angle = radians * kRadiansToDegrees;
        const i32 level = levelOf(micro, distance, angle);
        if (micro.filterAngle || micro.filterDistance) {
            f32 cutoff = kOpenCutoff;  // 0x00C8C594
            if (micro.filterAngle) cutoff = micro.filterAngle->evaluate(clampTo(*micro.filterAngle, angle));
            if (micro.filterDistance) {
                const f32 byDistance = micro.filterDistance->evaluate(clampTo(*micro.filterDistance, distance));
                if (!(cutoff <= byDistance)) cutoff = byDistance;
            }

            weightSum = weight + weightSum;
            weightedSum = cutoff * weight + weightedSum;
        }

        if (micro.index < kLevelRegisterCount) {
            out.levels.push_back({micro.index, 0});
            levels[micro.index] = std::max(levels[micro.index], level);
        }
    }

    if (out.levels.empty()) return out;
    out.applied = true;

    // The mean cutoff, truncated by the exe's FISTP (toward zero); with no cutoff curve it is 0 / 0, which that
    // instruction stores as 0
    const f32 mean = weightedSum / weightSum;
    out.cutoff = std::isnan(mean) ? 0u : u32(i64(mean));
    for (MicAngleResult::Level& entry : out.levels) entry.level = levels[entry.micro];

    return out;
}

}  // namespace LyN::Sound
