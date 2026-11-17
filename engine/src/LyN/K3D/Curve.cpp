#include "K3D/Curve.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace LyN::K3D {

namespace {

constexpr const char* kCurveTag = "CRV_";

// The loader's version thresholds (0xB61080)
constexpr u32 kSegmentTypeAsIntVersion = 2;  // from here the segment type is stored as an integer, before as a float
constexpr u32 kFlagsVersion = 3;             // from here the curve has its flags
constexpr u32 kColorsVersion = 3;            // above it a curve with flag 2 has its packed colours
constexpr u32 kSampleCountVersion = 5;       // from here the count is of samples, before it is of their five fields
constexpr u32 kSampleFields = 5;
constexpr size_t kGridBytes = 8;             // pCurve->gridx, gridy (editor only)

// The curve's flags (pCurve->type)
constexpr u32 kFlagWrapsX = 1;       // x beyond the range wraps
constexpr u32 kFlagHasColors = 2;    // a colour curve: the packed colours follow the samples
constexpr u32 kFlagNoClamp = 8;      // y is not clamped to 0..1

// The type of the segment from a sample to the next, in the low 16 bits of the sample's type
constexpr u32 kSegmentTypeMask = 0xFFFF;
constexpr u32 kSegmentLinear = 1;
constexpr u32 kSegmentQuadratic = 2;
constexpr u32 kSegmentSine = 3;
constexpr u32 kSegmentSteps = 4;
constexpr u32 kSegmentBezier = 5;  // (the shape's 6, zero, is the default arm)

// The sine segment: sin((param0 * 2 pi + pi) * u + 3 pi / 2) * 0.5 + 0.5, in the exe's float constants
constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kPi = 3.1415927f;
constexpr f32 kThreeHalfPi = 4.712389f;

// The colour curve's blend (0xB60620): the ratio in [0.02, 0.98] picks each of 7 bits of a blend between the two
// colours, the ratio read as bits of a float biased by 49152 (1.5 * 2^15: the ratio lands in the low mantissa bits as
// a fixed-point fraction of 0x100), each bit halving the weight, over the packed colour's four bytes at once
constexpr f32 kColorRatioNearOne = 0.98f;
constexpr f32 kColorRatioNearZero = 0.02f;
constexpr f32 kColorRatioBias = 49152.0f;
constexpr u32 kColorFixedOne = 0x100;           // the ratio's fixed-point 1.0
constexpr u32 kColorBlendBits = 7;              // 7-bit channel blend
constexpr u32 kColorByteReplicate = 0x01010101;  // a byte repeated over the four channels

}  // namespace

Curve parseCurve(const LyN::Resource::Resource& resource) {
    resource.expectTag(kCurveTag);
    LyN::Resource::Reader reader(resource.data());
    Curve curve;
    u32 version = reader.readU32();

    curve.minX = reader.readF32();
    curve.minY = reader.readF32();
    curve.maxX = reader.readF32();
    curve.maxY = reader.readF32();
    u32 count = reader.readU32();
    if (version < kSampleCountVersion) count /= kSampleFields;
    if (version >= kFlagsVersion) curve.flags = reader.readU32();
    if (version != 0) reader.skip(kGridBytes);
    curve.samples.resize(count);
    for (Curve::Sample& sample : curve.samples) {
        sample.x = reader.readF32();
        sample.y = reader.readF32();
        sample.param0 = reader.readF32();
        sample.param1 = reader.readF32();
        u32 type = reader.readU32();
        sample.type = version < kSegmentTypeAsIntVersion ? u32(std::lround(std::bit_cast<f32>(type))) : type;
    }

    // 0xB61080 reads count packed colours after the sample array.
    if (version > kColorsVersion && count && (curve.flags & kFlagHasColors)) {
        curve.colors.reserve(count);
        for (u32 i = 0; i < count; ++i) curve.colors.push_back(reader.readU32());
    }

    return curve;
}

f32 Curve::sampleNormalized(f32 x) const {
    // 0xB61880: normalise, optionally wrapping.
    f32 t = (x - minX) / (maxX - minX);
    if (t > 1.0f && (flags & kFlagWrapsX)) t -= f32(int(t));

    // 0xB614C0
    f32 y = 0;
    if (!samples.empty()) {
        t = std::clamp(t, 0.0f, 1.0f);
        size_t i = 0;
        while (i < samples.size() - 1 && samples[i].x <= t) i++;
        if (i != 0) {
            const Sample& start = samples[i - 1];
            const Sample& end = samples[i];
            if (start.x == end.x) {
                y = start.y;
            } else {
                f32 segmentT = (t - start.x) / (end.x - start.x);
                f32 eased = 0;
                switch (start.type & kSegmentTypeMask) {
                    case kSegmentLinear:
                        eased = segmentT;
                        break;
                    case kSegmentQuadratic:
                        eased = segmentT * segmentT;
                        break;
                    case kSegmentSine:
                        eased = std::sin((start.param0 * kTwoPi + kPi) * segmentT + kThreeHalfPi) * 0.5f + 0.5f;
                        break;
                    case kSegmentSteps:
                        eased = (int((start.param0 * 2.0f + 1.0f) * segmentT + 0.5f) & 1) ? 1.0f : 0.0f;
                        break;
                    case kSegmentBezier: {  // cubic Hermite with the sample's two tangents (0xB618F0), clamped to 0..1
                        const f32 dx = end.x - start.x;
                        const f32 tangentStart = dx * start.param0;
                        const f32 tangentEnd = dx * start.param1;
                        const f32 hermite = ((segmentT * (tangentStart + tangentEnd + (start.y - end.y) * 2.0f) +
                                              ((end.y - start.y) * 3.0f - tangentStart * 2.0f - tangentEnd)) *
                                                 segmentT +
                                             tangentStart) *
                                                segmentT +
                                            start.y;

                        return std::clamp(hermite, 0.0f, 1.0f);
                    }
                    default:
                        eased = 0;
                        break;
                }

                y = (end.y - start.y) * eased + start.y;
                if (!(flags & kFlagNoClamp)) y = std::clamp(y, 0.0f, 1.0f);
            }
        }
    }

    return y;
}

f32 Curve::evaluate(f32 x) const {
    // 0xB61450 maps 0xB614C0's normalized sample into the stored Y range.
    return (maxY - minY) * sampleNormalized(x) + minY;
}

u32 Curve::evaluateColor(f32 x) const {
    // 0xB61C40: the colour curve uses the normalized float sample to select
    // adjacent packed colours, then 0xB60620's 7-bit channel blend.
    if (!(flags & kFlagHasColors) || colors.size() < 2 || samples.size() < 2) return 0;
    const f32 y = sampleNormalized(x);
    size_t i = 0;
    while (i < samples.size() - 1 && samples[i].y <= y) ++i;
    if (i) --i;
    const f32 ratio = (y - samples[i].y) / (samples[i + 1].y - samples[i].y);
    const u32 colorFrom = colors[i];
    const u32 colorTo = colors[i + 1];

    if (!(ratio < kColorRatioNearOne)) return colorTo;
    if (!(ratio > kColorRatioNearZero)) return colorFrom;
    const u32 bits = std::bit_cast<u32>(ratio + kColorRatioBias);
    u32 result = 0;
    for (u32 shift = 1; shift <= kColorBlendBits; ++shift) {
        const u32 selected = (bits & (kColorFixedOne >> shift)) ? colorTo : colorFrom;
        const u32 mask = (kColorFixedOne - (1u << shift)) * kColorByteReplicate;
        result += (selected & mask) >> shift;
    }

    return result;
}

}  // namespace LyN::K3D
