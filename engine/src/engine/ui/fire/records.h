#pragma once

#include <span>
#include <string>

#include "core/types.h"

// The SWF file format's basic records as FIRe's movies store them (docs/formats/fire.md 2.1): the
// bit-packed RECT, MATRIX and CXFORM, colours and strings. Their layouts are the public SWF
// specification's (version 8); the tag reader that reads them is 0xAE5710.
namespace fire {

// Twips (1/20 of a stage pixel).
struct Rect {
    i32 xMin = 0, xMax = 0, yMin = 0, yMax = 0;
};

struct Rgba {
    u8 r = 0, g = 0, b = 0, a = 255;
};

// x' = a x + c y + tx, y' = b x + d y + ty; tx and ty in twips.
struct Matrix {
    f32 a = 1, b = 0, c = 0, d = 1;
    f32 tx = 0, ty = 0;

    static Matrix identity() { return {}; }
    // this after `inner`: (this * inner)(p) = this(inner(p))
    Matrix operator*(const Matrix& inner) const;
    Matrix inverse() const;
    void apply(f32 x, f32 y, f32& outX, f32& outY) const {
        outX = a * x + c * y + tx;
        outY = b * x + d * y + ty;
    }
};

// A colour transform: c' = c * mult / 256 + add, per channel (r, g, b, a), in the SWF's 8.8
// fixed point for the multipliers and 0-255 units for the additions.
struct ColorTransform {
    i32 mult[4] = {256, 256, 256, 256};
    i32 add[4] = {0, 0, 0, 0};

    bool isIdentity() const;
    // this after `inner` (a parent's transform after its child's)
    ColorTransform operator*(const ColorTransform& inner) const;
};

// SWF bit-packed fields, most significant bit first, over a byte span. Reads past the end throw
// core::LoadError.
class BitReader {
public:
    BitReader(std::span<const u8> data, size_t bytePos) : data_(data), bit_(bytePos * 8) {}

    u32 ub(u32 bits);
    i32 sb(u32 bits);
    f32 fb(u32 bits) { return f32(sb(bits)) / 65536.0f; }  // 16.16 fixed
    void align() { bit_ = (bit_ + 7) & ~size_t(7); }
    size_t bytePos() const { return (bit_ + 7) >> 3; }

private:
    std::span<const u8> data_;
    size_t bit_;
};

Rect readRect(BitReader& bits);                        // aligned after
Matrix readMatrix(BitReader& bits);                    // aligned after
ColorTransform readColorTransform(BitReader& bits, bool withAlpha);  // aligned after

// Bounds-checked byte reader for the tags' fixed fields.
class TagReader {
public:
    TagReader(std::span<const u8> data, size_t pos = 0) : data_(data), pos_(pos) {}

    u8 u8_();
    u16 u16_();
    u32 u32_();
    i16 i16_() { return i16(u16_()); }
    f32 f32_();
    std::string cstr();  // null-terminated
    Rgba rgb();
    Rgba rgba();
    void skip(size_t n);
    std::span<const u8> rest() const { return data_.subspan(pos_); }

    size_t pos() const { return pos_; }
    void seek(size_t pos) { pos_ = pos; }
    size_t size() const { return data_.size(); }
    bool atEnd() const { return pos_ >= data_.size(); }
    std::span<const u8> data() const { return data_; }

private:
    std::span<const u8> data_;
    size_t pos_;
};

}  // namespace fire
