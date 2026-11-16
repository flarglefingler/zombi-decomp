#include "FIRe/Swf/PlaceObject.h"

namespace LyN::FIRe {

namespace {

// The FILTERLIST's filters' sizes (SWF 8), so the list can be stepped over
size_t filterSize(u8 id, std::span<const u8> d, size_t pos) {
    switch (id) {
        case 0:
            return 23;  // drop shadow
        case 1:
            return 9;   // blur
        case 2:
            return 15;  // glow
        case 3:
            return 27;  // bevel
        case 4:
        case 7:  // gradient glow / bevel: the colour count, its colours and ratios, then 19 bytes
            if (pos >= d.size()) break;
            return 1 + 5 * size_t(d[pos]) + 19;
        case 5:  // convolution: u8 x, u8 y, f32 divisor, f32 bias, x * y f32, rgba, flags
            if (pos + 1 >= d.size()) break;
            return 2 + 8 + 4 * size_t(d[pos]) * d[pos + 1] + 5;
        case 6:
            return 80;  // colour matrix
    }

    throw Gear::LoadError(Gear::format("fire: filter %u", id));
}

}  // namespace

PlaceObject parsePlaceObject(u16 tagCode, std::span<const u8> payload) {
    PlaceObject p;
    TagReader r(payload);
    const u8 flags = r.u8_();
    const u8 flags3 = tagCode == 70 ? r.u8_() : 0;

    p.move = flags & 0x01;
    p.depth = r.u16_();
    if (tagCode == 70 && ((flags3 & 0x08) || ((flags3 & 0x10) && (flags & 0x02)))) p.className = r.cstr();
    if (flags & 0x02) p.character = r.u16_();
    if (flags & 0x04) {
        BitReader bits(payload, r.pos());
        p.matrix = readMatrix(bits);
        r.seek(bits.bytePos());
    }

    if (flags & 0x08) {
        BitReader bits(payload, r.pos());
        p.colorTransform = readColorTransform(bits, true);
        r.seek(bits.bytePos());
    }

    if (flags & 0x10) p.ratio = r.u16_();
    if (flags & 0x20) p.name = r.cstr();
    if (flags & 0x40) p.clipDepth = r.u16_();
    if (tagCode == 70) {
        if (flags3 & 0x01) {
            const u8 n = r.u8_();
            for (u32 i = 0; i < n; i++) {
                PlaceObject::Filter f;
                f.id = r.u8_();
                const size_t size = filterSize(f.id, payload, r.pos());
                f.data = payload.subspan(r.pos(), std::min(size, payload.size() - r.pos()));
                r.skip(size);
                p.filters.push_back(f);
            }
        }

        if (flags3 & 0x02) p.blendMode = r.u8_();
        if (flags3 & 0x04) p.cacheAsBitmap = r.u8_() != 0;
    }

    if (flags & 0x80) p.clipActions = r.rest();
    return p;
}

}  // namespace LyN::FIRe
