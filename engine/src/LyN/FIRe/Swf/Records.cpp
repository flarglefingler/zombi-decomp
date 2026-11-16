#include "FIRe/Swf/Records.h"

#include "Gear/Core/Bytes.h"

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

}  // namespace LyN::FIRe
