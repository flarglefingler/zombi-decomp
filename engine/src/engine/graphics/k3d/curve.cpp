#include "k3d/curve.h"

#include <algorithm>
#include <cmath>

namespace k3d {

Curve parseCurve(const res::Resource& resource) {
    resource.expectTag("CRV_");
    res::Reader r(resource.data());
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
    // pCurve->colors (flags & 2, version > 3) follow; not needed.
    return c;
}

f32 Curve::evaluate(f32 x) const {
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
                    case 1: k = u; break;
                    case 2: k = u * u; break;
                    case 3: k = std::sin((a.param0 * 6.2831855f + 3.1415927f) * u + 4.712389f) * 0.5f + 0.5f; break;
                    case 4: k = (int((a.param0 * 2.0f + 1.0f) * u + 0.5f) & 1) ? 1.0f : 0.0f; break;
                    case 5: {  // cubic Hermite with the sample's two tangents (0xB618F0), clamped to 0..1
                        const f32 dx = b.x - a.x;
                        const f32 m0 = dx * a.param0, m1 = dx * a.param1;
                        const f32 h = ((u * (m0 + m1 + (a.y - b.y) * 2.0f) + ((b.y - a.y) * 3.0f - m0 * 2.0f - m1)) * u + m0) * u + a.y;
                        return (maxY - minY) * std::clamp(h, 0.0f, 1.0f) + minY;
                    }
                    default: k = 0; break;
                }
                y = (b.y - a.y) * k + a.y;
                if (!(flags & 8)) y = std::clamp(y, 0.0f, 1.0f);
            }
        }
    }
    return (maxY - minY) * y + minY;
}

}  // namespace k3d
