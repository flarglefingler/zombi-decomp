#include "FIRe/Swf/Records.h"

#include "Gear/Bytes.h"

// Records (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Records.cpp                        (no class of its own)
//   EditText.cpp                       (no class of its own)
//   PlaceObject.cpp                    (no class of its own)

namespace LyN::FIRe {

bool ColorTransform::isIdentity() const {
    for (int i = 0; i < 4; i++)
        if (mult[i] != 256 || add[i] != 0) return false;
    return true;
}

// The inner (child's) transform first, then this (its parent's), in 8.8 fixed point, unclamped
// (0xADBA60): mult = child mult x parent mult >> 8, add = child add x parent mult >> 8 + parent add
ColorTransform ColorTransform::operator*(const ColorTransform& inner) const {
    ColorTransform r;
    for (int i = 0; i < 4; i++) {
        r.mult[i] = (mult[i] * inner.mult[i]) >> 8;
        r.add[i] = ((mult[i] * inner.add[i]) >> 8) + add[i];
    }

    return r;
}

u32 BitReader::ub(u32 bits) {
    u32 v = 0;
    for (u32 i = 0; i < bits; i++) {
        const size_t byte = bit_ >> 3;
        if (byte >= data_.size()) throw Gear::LoadError("fire: bit field past the tag's end");
        v = (v << 1) | ((data_[byte] >> (7 - (bit_ & 7))) & 1);
        bit_++;
    }

    return v;
}

i32 BitReader::sb(u32 bits) {
    if (bits == 0) return 0;
    const u32 v = ub(bits);
    if (bits >= 32) return i32(v);
    return (v & (1u << (bits - 1))) ? i32(i64(v) - (i64(1) << bits)) : i32(v);
}

Rect readRect(BitReader& bits) {
    const u32 n = bits.ub(5);
    Rect r;
    r.xMin = bits.sb(n);
    r.xMax = bits.sb(n);
    r.yMin = bits.sb(n);
    r.yMax = bits.sb(n);
    bits.align();

    return r;
}

Matrix readMatrix(BitReader& bits) {
    Matrix m;
    if (bits.ub(1)) {  // HasScale
        const u32 n = bits.ub(5);
        m.a = bits.sb(n);
        m.d = bits.sb(n);
    }

    if (bits.ub(1)) {  // HasRotate
        const u32 n = bits.ub(5);
        m.b = bits.sb(n);
        m.c = bits.sb(n);
    }

    const u32 n = bits.ub(5);
    m.tx = bits.sb(n);
    m.ty = bits.sb(n);
    bits.align();

    return m;
}

ColorTransform readColorTransform(BitReader& bits, bool withAlpha) {
    ColorTransform cx;
    const bool hasAdd = bits.ub(1), hasMult = bits.ub(1);
    const u32 n = bits.ub(4);
    const int k = withAlpha ? 4 : 3;

    if (hasMult)
        for (int i = 0; i < k; i++) cx.mult[i] = bits.sb(n);
    if (hasAdd)
        for (int i = 0; i < k; i++) cx.add[i] = bits.sb(n);
    bits.align();

    return cx;
}

u8 TagReader::u8_() {
    if (pos_ + 1 > data_.size()) throw Gear::LoadError("fire: tag too short");
    return data_[pos_++];
}

u16 TagReader::u16_() {
    if (pos_ + 2 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const u16 v = Gear::readU16(data_.data() + pos_);
    pos_ += 2;
    return v;
}

u32 TagReader::u32_() {
    if (pos_ + 4 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const u32 v = Gear::readU32(data_.data() + pos_);
    pos_ += 4;
    return v;
}

f32 TagReader::f32_() {
    if (pos_ + 4 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const f32 v = Gear::readF32(data_.data() + pos_);
    pos_ += 4;
    return v;
}

std::string TagReader::cstr() {
    std::string s;
    while (true) {
        const u8 c = u8_();
        if (!c) break;
        s += char(c);
    }

    return s;
}

Rgba TagReader::rgb() {
    Rgba c;
    c.r = u8_();
    c.g = u8_();
    c.b = u8_();

    return c;
}

Rgba TagReader::rgba() {
    Rgba c = rgb();
    c.a = u8_();
    return c;
}

void TagReader::skip(size_t n) {
    if (pos_ + n > data_.size()) throw Gear::LoadError("fire: tag too short");
    pos_ += n;
}

EditTextDef parseEditText(std::span<const u8> payload) {
    EditTextDef e;
    TagReader r(payload);
    e.id = r.u16_();
    {
        BitReader bits(payload, r.pos());
        e.bounds = readRect(bits);
        r.seek(bits.bytePos());
    }

    // the two flag bytes, the first's high bit HasText
    const u8 hi = r.u8_(), lo = r.u8_();
    e.flags = u16(hi << 8 | lo);
    if (e.has(EditTextDef::kHasFont)) e.fontId = r.u16_();
    if (e.has(EditTextDef::kHasFontClass)) e.fontClass = r.cstr();
    if (e.has(EditTextDef::kHasFont) || e.has(EditTextDef::kHasFontClass)) e.height = r.u16_();
    if (e.has(EditTextDef::kHasTextColor)) e.color = r.rgba();
    if (e.has(EditTextDef::kHasMaxLength)) e.maxLength = r.u16_();
    if (e.has(EditTextDef::kHasLayout)) {
        e.align = r.u8_();
        e.leftMargin = r.u16_();
        e.rightMargin = r.u16_();
        e.indent = r.u16_();
        e.leading = r.i16_();
    }

    e.variableName = r.cstr();
    if (e.has(EditTextDef::kHasText)) e.initialText = r.cstr();
    return e;
}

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
