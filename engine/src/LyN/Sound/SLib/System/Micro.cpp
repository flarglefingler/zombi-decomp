#include "Sound/SLib/System/Micro.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Sound/SLib/System/SLibSystem.h"
#include "Gear/Logging/Log.h"

// Micro (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   SystemMicro.cpp                    (no class of its own)
//   MicroConfig.cpp                    (no class of its own)
//   MicAngle.cpp                       (no class of its own)

namespace LyN::Sound {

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
    micro.inMask = (set.microMask >> (def.id & 31) & 1) != 0;  // 0x5C9010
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
    LyN::Resource::Reader r(resource.data());
    const u32 head = r.readU32();
    const u32 version = head & 0xFFFF0000u;

    if (version != 0x10080000u) throw Gear::LoadError(Gear::format(".mic version %#x", head >> 16));
    MicroConfig config;
    config.micros.resize(head & 0xFFFF);
    for (;;) {
        const u32 tag = r.readU32();
        if (tag == 0x10005) break;
        switch (tag) {
            case 0x10000: {
                const u32 index = r.readU32();
                if (index >= config.micros.size()) throw Gear::LoadError(".mic: micro past the count");
                MicroDef& def = config.micros[index];
                def.id = r.readU32();
                def.level = i32(r.readU32());                   // m_microLevel
                def.panCosInside[0] = r.readF32();              // m_panCosInside[0]
                def.panCosOutside[0] = r.readF32();             // m_panCosOutside[0]
                def.panCosInside[1] = r.readF32();              // m_panCosInside[1]
                def.panCosOutside[1] = r.readF32();             // m_panCosOutside[1]
                def.flags = r.readU32();                        // m_microFlags
                def.physicalOutput = i32(r.readU32());          // i32_PhysicalOutput
                const u32 inserts = r.readU32();                // u_InsertNb
                for (u32 i = 0; i < inserts; i++) {
                    const u32 type = r.readU32();
                    if (type != 1) throw Gear::LoadError(Gear::format(".mic: micro insert type %u", type));
                    r.readU32();                                // 0x5F7440: a version
                    auto key = [&] {
                        const size_t at = r.pos();
                        return resource.keyAt(at, r.readU32());
                    };

                    def.hasAngleInsert = true;
                    def.angleInsert.volumeAngle = key();
                    def.angleInsert.filterAngle = key();
                    def.angleInsert.volumeDistance = key();
                    def.angleInsert.filterDistance = key();
                }

                break;
            }
            case 0x10004:
                r.skip(4);
                break;
            case 0x10006: {
                const u32 count = r.readU32();
                const u32 size = r.readU32();
                r.skip(size_t(count) * size);
                break;
            }
            case 0x10007:
                r.skip(size_t(r.readU32()) * 4);
                break;
            case 0x10008:
                r.skip(2);
                break;
            default:
                throw Gear::LoadError(Gear::format(".mic: tag %#x", tag));
        }
    }

    return config;
}

namespace {

constexpr f32 kRadiansToDegrees = std::bit_cast<f32>(0x42652EE1u);  // 0x00C8C964
constexpr f32 kPi = std::bit_cast<f32>(0x40490FDBu);                // 0x00C6C3C0

// 0x5F6340's two terms and 0x5F6450's cutoff terms clamp the argument to the curve's own x range
f32 clampTo(const LyN::K3D::Curve& curve, f32 x) {
    if (x - curve.minX < 0.0f) x = curve.minX;
    if (curve.maxX - x < 0.0f) x = curve.maxX;
    return x;
}

// 0x5F6340: the level in millibels, the angle curve's value times 100 and the distance curve's, each rounded half away
// from zero
i32 levelOf(const MicAngleMicro& m, f32 distance, f32 angle) {
    i32 level = 0;
    if (m.volumeAngle) {
        const f32 v = m.volumeAngle->evaluate(clampTo(*m.volumeAngle, angle)) * 100.0f;
        level = i32(v <= 0.0f ? v - 0.5f : v + 0.5f);
    }

    if (m.volumeDistance) {
        const f32 v = m.volumeDistance->evaluate(clampTo(*m.volumeDistance, distance)) * 100.0f;
        return i32(0.0f < v ? v + 0.5f : v - 0.5f) + level;
    }

    return level;
}

}  // namespace

MicAngleResult micAngle(Gear::Vec3 source, std::span<const MicAngleMicro> micros) {
    MicAngleResult out;
    i32 levels[6];
    for (i32& l : levels) l = -10000;
    f32 weightSum = 0.0f;     // [EBP-0x10]
    f32 weightedSum = 0.0f;   // [EBP-0xC]
    for (const MicAngleMicro& m : micros) {
        if (!m.inMask || !m.configured) continue;

        // The vector from the micro to the source (the source's own offset, 0x5C7030, is none)
        const f32 x = (0.0f + source.x) - m.position.x;
        const f32 y = (0.0f + source.y) - m.position.y;
        const f32 z = (0.0f + source.z) - m.position.z;
        const f32 distanceSq = (y * y + x * x) + z * z;
        const f32 distance = std::sqrt(distanceSq);
        f32 weight = 1.0e-7f < std::fabs(distance) ? 1.0f / distance : 100000.0f;

        // 0x5E0830: the micro's level scales the weight
        weight = mbToLinear(m.level) * weight;
        if (weight < 1.0e-7f)
            weight = 0.0f;
        else if (1.0e6f < weight)
            weight = 1.0e6f;

        // The angle against the micro's forward axis, in degrees
        const f32 forwardSq = (m.forward.y * m.forward.y + m.forward.x * m.forward.x) + m.forward.z * m.forward.z;
        const f32 dot = (m.forward.y * y + m.forward.x * x) + m.forward.z * z;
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
        const i32 level = levelOf(m, distance, angle);
        if (m.filterAngle || m.filterDistance) {
            f32 cutoff = 20000.0f;  // 0x00C8C594
            if (m.filterAngle) cutoff = m.filterAngle->evaluate(clampTo(*m.filterAngle, angle));
            if (m.filterDistance) {
                const f32 byDistance = m.filterDistance->evaluate(clampTo(*m.filterDistance, distance));
                if (!(cutoff <= byDistance)) cutoff = byDistance;
            }

            weightSum = weight + weightSum;
            weightedSum = cutoff * weight + weightedSum;
        }

        if (m.index < 6) {
            out.levels.push_back({m.index, 0});
            levels[m.index] = std::max(levels[m.index], level);
        }
    }

    if (out.levels.empty()) return out;
    out.applied = true;

    // The mean cutoff, truncated by the exe's FISTP (toward zero); with no cutoff curve it is 0 / 0, which that
    // instruction stores as 0
    const f32 mean = weightedSum / weightSum;
    out.cutoff = std::isnan(mean) ? 0u : u32(i64(mean));
    for (MicAngleResult::Level& l : out.levels) l.level = levels[l.micro];

    return out;
}

}  // namespace LyN::Sound
