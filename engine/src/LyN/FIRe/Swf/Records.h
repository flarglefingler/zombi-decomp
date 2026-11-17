#pragma once

#include <span>
#include <string>
#include <optional>
#include <vector>

#include "Gear/Types.h"
#include "FIRe/Matrix.h"

// The SWF records FIRe's movies are made of, and the two tags that are not shapes or timelines (header).
//   Rect, Rgba, ColorTransform  the basic records: bounds in twips, an RGBA colour, a colour transform (8.8)
//   BitReader                   reads the bit-packed fields (RECT, MATRIX, CXFORM), most significant bit first
//   TagReader                   reads a tag's byte-aligned fields (u8, u16, u32, f32, strings, colours), bounds-checked
//   EditTextDef                 a DefineEditText tag (37): a text field's bounds, font, colour, layout and text
//   PlaceObject                 a PlaceObject2 (26) or PlaceObject3 (70) tag: puts a character on the display list
// Was: Records.h, EditText.h, PlaceObject.h (each part keeps its own comments, addresses and markers).
// Specified by docs/formats/fire.md 2.1 and 2.2 (the files and the tag reader 0xAE5710).

namespace LyN::FIRe {

// The SWF file format's basic records as FIRe's movies store them (docs/formats/fire.md 2.1): the
// bit-packed RECT, MATRIX and CXFORM, colours and strings. Their layouts are the public SWF
// specification's (version 8); the tag reader that reads them is 0xAE5710.
// Twips (1/20 of a stage pixel).
struct Rect {
    i32 xMin = 0, xMax = 0, yMin = 0, yMax = 0;
};

// A colour as the SWF stores it: red, green, blue, alpha (255 opaque).
struct Rgba {
    u8 r = 0, g = 0, b = 0, a = 255;
};

// A colour transform: c' = c * mult / 256 + add, per channel (r, g, b, a), in the SWF's 8.8
// fixed point for the multipliers and 0-255 units for the additions.
struct ColorTransform {
    // 1.0 in the 8.8 fixed point of the multipliers (0x100)
    static constexpr i32 kUnitMultiplier = 256;

    i32 mult[4] = {kUnitMultiplier, kUnitMultiplier, kUnitMultiplier, kUnitMultiplier};
    i32 add[4] = {0, 0, 0, 0};

    bool isIdentity() const;

    // this after `inner` (a parent's transform after its child's)
    ColorTransform operator*(const ColorTransform& inner) const;
};

// SWF bit-packed fields, most significant bit first, over a byte span. Reads past the end throw
// core::LoadError.
class BitReader {
public:
    BitReader(std::span<const u8> data, size_t startByte) : data_(data), bit_(startByte * kBitsPerByte) {}

    // The next `bitCount` bits as an unsigned number (UB[n] of the specification)
    u32 ub(u32 bitCount);

    // The next `bitCount` bits as a two's complement number (SB[n]); 0 bits read as 0
    i32 sb(u32 bitCount);

    // Skips to the next byte boundary (a no-op on one)
    void align() { bit_ = (bit_ + kLastBitInByte) & ~size_t(kLastBitInByte); }

    // The byte the reader is in; after align() the first byte not yet read
    size_t bytePos() const { return (bit_ + kLastBitInByte) / kBitsPerByte; }

private:
    static constexpr size_t kBitsPerByte = 8;
    static constexpr size_t kLastBitInByte = 7;  // the bit index of the last bit of a byte, most significant first

    std::span<const u8> data_;
    size_t bit_;
};

Rect readRect(BitReader& bits);                                      // aligned after
Matrix readMatrix(BitReader& bits);                                  // aligned after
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
    void skip(size_t byteCount);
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

// Text fields: the DefineEditText tag (37), as the SWF specification lays it out. Every field in
// the shipped movies is read-only with a font, a colour and a layout, and all use outlines (the
// font's .ffd atlas, docs/formats/fire.md 2.2, 4); 288 of 323 are HTML (`tools/zombi/feu.py`).
struct EditTextDef {
    enum Flag : u16 {
        kHasText = 0x8000,
        kWordWrap = 0x4000,
        kMultiline = 0x2000,
        kPassword = 0x1000,
        kReadOnly = 0x0800,
        kHasTextColor = 0x0400,
        kHasMaxLength = 0x0200,
        kHasFont = 0x0100,
        kHasFontClass = 0x0080,
        kAutoSize = 0x0040,
        kHasLayout = 0x0020,
        kNoSelect = 0x0010,
        kBorder = 0x0008,
        kWasStatic = 0x0004,
        kHtml = 0x0002,
        kUseOutlines = 0x0001,
    };

    enum Align : u8 { kLeft = 0, kRight = 1, kCenter = 2, kJustify = 3 };

    u16 id = 0;
    Rect bounds;  // twips
    u16 flags = 0;
    u16 fontId = 0;
    std::string fontClass;
    u16 height = 0;  // twips
    Rgba color{0, 0, 0, 255};
    u16 maxLength = 0;
    u8 align = kLeft;
    u16 leftMargin = 0, rightMargin = 0, indent = 0;  // twips
    i16 leading = 0;                                  // twips
    std::string variableName;
    std::string initialText;  // HTML when kHtml

    bool has(Flag flag) const { return (flags & flag) != 0; }
};

// Throws core::LoadError.
EditTextDef parseEditText(std::span<const u8> payload);

// A sprite's control tags that change its display list: PlaceObject2 (26) and PlaceObject3 (70),
// both read by 0xAEABB0 (0xAE5710: tag 0x1A with 1, 0x46 with 0), and RemoveObject2 (28, with
// RemoveObject 5, 0xAEBF60). Layouts are the SWF specification's.
struct PlaceObject {
    u16 depth = 0;
    bool move = false;  // PlaceFlagMove: modify (or replace) what's at the depth
    std::optional<u16> character;
    std::optional<Matrix> matrix;
    std::optional<ColorTransform> colorTransform;
    std::optional<u16> ratio;
    std::optional<std::string> name;
    std::optional<u16> clipDepth;

    // PlaceObject3
    std::string className;
    std::optional<u8> blendMode;  // 0/1 normal, 2 layer, 3 multiply, ...
    bool cacheAsBitmap = false;

    // The FILTERLIST's filter ids (the specification's names)
    enum FilterId : u8 {
        kDropShadowFilter = 0,
        kBlurFilter = 1,
        kGlowFilter = 2,
        kBevelFilter = 3,
        kGradientGlowFilter = 4,
        kConvolutionFilter = 5,
        kColorMatrixFilter = 6,
        kGradientBevelFilter = 7,
    };

    struct Filter {
        // 0 drop shadow, 1 blur, 2 glow, 3 bevel, 4 gradient glow, 5 convolution, 6 colour matrix, 7 gradient bevel
        u8 id = 0;
        std::span<const u8> data;
    };

    std::vector<Filter> filters;
    std::span<const u8> clipActions;  // CLIPACTIONS, raw (stage 3)
};

// tagCode 26 or 70. Throws core::LoadError.
PlaceObject parsePlaceObject(u16 tagCode, std::span<const u8> payload);

}  // namespace LyN::FIRe
