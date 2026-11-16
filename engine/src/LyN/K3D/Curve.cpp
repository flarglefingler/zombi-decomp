#include "K3D/Curve.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace LyN::K3D {

Curve parseCurve(const LyN::Resource::Resource& resource) {
    resource.expectTag("CRV_");
    LyN::Resource::Reader r(resource.data());
    Curve c;
    u32 version = r.readU32();

    c.minX = r.readF32();
    c.minY = r.readF32();
    c.maxX = r.readF32();
    c.maxY = r.readF32();
    u32 count = r.readU32();
    if (version < 5) count /= 5;
    if (version >= 3) c.flags = r.readU32();
    if (version != 0) r.skip(8);  // pCurve->gridx, gridy (editor only)
    c.samples.resize(count);
    for (Curve::Sample& s : c.samples) {
        s.x = r.readF32();
        s.y = r.readF32();
        s.param0 = r.readF32();
        s.param1 = r.readF32();
        u32 type = r.readU32();
        s.type = version < 2 ? u32(std::lround(std::bit_cast<f32>(type))) : type;
    }

    // 0xB61080 reads count packed colours after the sample array.
    if (version > 3 && count && (c.flags & 2)) {
        c.colors.reserve(count);
        for (u32 i = 0; i < count; ++i) c.colors.push_back(r.readU32());
    }

    return c;
}

f32 Curve::sampleNormalized(f32 x) const {
    // 0xB61880: normalise, optionally wrapping.
    f32 t = (x - minX) / (maxX - minX);
    if (t > 1.0f && (flags & 1)) t -= f32(int(t));

    // 0xB614C0
    f32 y = 0;
    if (!samples.empty()) {
        t = std::clamp(t, 0.0f, 1.0f);
        size_t i = 0;
        while (i < samples.size() - 1 && samples[i].x <= t) i++;
        if (i != 0) {
            const Sample& a = samples[i - 1];
            const Sample& b = samples[i];
            if (a.x == b.x) {
                y = a.y;
            } else {
                f32 u = (t - a.x) / (b.x - a.x);
                f32 k = 0;
                switch (a.type & 0xFFFF) {
                    case 1:
                        k = u;
                        break;
                    case 2:
                        k = u * u;
                        break;
                    case 3:
                        k = std::sin((a.param0 * 6.2831855f + 3.1415927f) * u + 4.712389f) * 0.5f + 0.5f;
                        break;
                    case 4:
                        k = (int((a.param0 * 2.0f + 1.0f) * u + 0.5f) & 1) ? 1.0f : 0.0f;
                        break;
                    case 5: {  // cubic Hermite with the sample's two tangents (0xB618F0), clamped to 0..1
                        const f32 dx = b.x - a.x;
                        const f32 m0 = dx * a.param0, m1 = dx * a.param1;
                        const f32 h =
                            ((u * (m0 + m1 + (a.y - b.y) * 2.0f) + ((b.y - a.y) * 3.0f - m0 * 2.0f - m1)) * u + m0) *
                                u +
                            a.y;

                        return std::clamp(h, 0.0f, 1.0f);
                    }
                    default:
                        k = 0;
                        break;
                }

                y = (b.y - a.y) * k + a.y;
                if (!(flags & 8)) y = std::clamp(y, 0.0f, 1.0f);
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
    if (!(flags & 2) || colors.size() < 2 || samples.size() < 2) return 0;
    const f32 y = sampleNormalized(x);
    size_t i = 0;
    while (i < samples.size() - 1 && samples[i].y <= y) ++i;
    if (i) --i;
    const f32 ratio = (y - samples[i].y) / (samples[i + 1].y - samples[i].y);
    const u32 a = colors[i], b = colors[i + 1];
    if (!(ratio < 0.98f)) return b;
    if (!(ratio > 0.02f)) return a;
    const u32 bits = std::bit_cast<u32>(ratio + 49152.0f);
    u32 result = 0;
    for (u32 shift = 1; shift <= 7; ++shift) {
        const u32 selected = (bits & (0x100u >> shift)) ? b : a;
        const u32 mask = (0x100u - (1u << shift)) * 0x01010101u;
        result += (selected & mask) >> shift;
    }

    return result;
}

}  // namespace LyN::K3D
