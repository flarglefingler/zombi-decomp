#include "FIRe/Swf/Records.h"

#include "Gear/Types.h"

// The SWF records FIRe's movies are made of (source): the bit and byte readers, RECT, MATRIX and CXFORM, the colour
// transform product, and the DefineEditText (37) and PlaceObject2 / PlaceObject3 (26 / 70) tag parsers.
// Was: Records.cpp, EditText.cpp, PlaceObject.cpp (each part keeps its own comments, addresses and markers).
// Specified by docs/formats/fire.md 2.1 and 2.2 (the tag reader is 0xAE5710, PlaceObject's 0xAEABB0).

namespace LyN::FIRe {

namespace {

// Bit field widths of the SWF records (the specification's)
constexpr u32 kRectBitCountBits = 5;             // RECT: Nbits
constexpr u32 kMatrixScaleBitCountBits = 5;      // MATRIX: NScaleBits
constexpr u32 kMatrixRotateBitCountBits = 5;     // MATRIX: NRotateBits
constexpr u32 kMatrixTranslateBitCountBits = 5;  // MATRIX: NTranslateBits
constexpr u32 kColorTransformBitCountBits = 4;   // CXFORM: Nbits
constexpr u32 kBitsPerWord = 32;                 // an SB[n] of 32 bits or more is the word itself

// The colour channels of a CXFORM without and with alpha
constexpr int kChannelsWithoutAlpha = 3;  // r, g, b
constexpr int kChannelsWithAlpha = 4;     // r, g, b, a

// The fixed point of a colour transform's multipliers (8.8)
constexpr int kFixedPointShift = 8;

// One byte holds this many bits (the two flag bytes of an edit text are one u16)
constexpr u32 kByteBits = 8;

// PlaceObject2 / PlaceObject3: the tag code (0xAE5710 reads tag 0x1A with 1, 0x46 with 0)
constexpr u16 kPlaceObject3TagCode = 70;  // 0x46; PlaceObject2 is 26 (0x1A)

// PlaceObject2's flag byte (the specification's PlaceFlag...; PlaceObject3 has the same first byte)
constexpr u8 kPlaceFlagMove = 0x01;
constexpr u8 kPlaceFlagHasCharacter = 0x02;
constexpr u8 kPlaceFlagHasMatrix = 0x04;
constexpr u8 kPlaceFlagHasColorTransform = 0x08;
constexpr u8 kPlaceFlagHasRatio = 0x10;
constexpr u8 kPlaceFlagHasName = 0x20;
constexpr u8 kPlaceFlagHasClipDepth = 0x40;
constexpr u8 kPlaceFlagHasClipActions = 0x80;

// PlaceObject3's second flag byte (bits 5 to 7, HasVisible, OpaqueBackground and a reserved bit, are not read)
constexpr u8 kPlaceFlag3HasFilterList = 0x01;
constexpr u8 kPlaceFlag3HasBlendMode = 0x02;
constexpr u8 kPlaceFlag3HasCacheAsBitmap = 0x04;
constexpr u8 kPlaceFlag3HasClassName = 0x08;
constexpr u8 kPlaceFlag3HasImage = 0x10;

// The FILTERLIST's filters' sizes in bytes (SWF 8), so the list can be stepped over
// (drop shadow: colour 4, blur x and y 8, angle and distance 8, strength 2, flags 1; blur: blur x and y 8, flags 1;
// glow: colour 4, blur x and y 8, strength 2, flags 1; bevel: two colours 8, blur x and y 8, angle and distance 8,
// strength 2, flags 1; colour matrix: 20 f32)
constexpr size_t kDropShadowFilterSize = 23;
constexpr size_t kBlurFilterSize = 9;
constexpr size_t kGlowFilterSize = 15;
constexpr size_t kBevelFilterSize = 27;
constexpr size_t kColorMatrixFilterSize = 80;

// A gradient glow or bevel: the colour count (1 byte), then 5 bytes per colour (the colour and its ratio), then a
// fixed tail (blur x and y 8, angle and distance 8, strength 2, flags 1)
constexpr size_t kGradientFilterCountSize = 1;
constexpr size_t kGradientFilterBytesPerColor = 5;
constexpr size_t kGradientFilterTailSize = 19;

// A convolution: u8 matrix x, u8 matrix y, f32 divisor, f32 bias, then x * y f32, then the default colour (4) and the
// flags (1)
constexpr size_t kConvolutionMatrixSizeFieldsSize = 2;
constexpr size_t kConvolutionDivisorAndBiasSize = 8;
constexpr size_t kConvolutionBytesPerCell = 4;
constexpr size_t kConvolutionColorAndFlagsSize = 5;

// The FILTERLIST's filters' sizes (SWF 8), so the list can be stepped over
size_t filterSize(u8 id, std::span<const u8> data, size_t pos) {
    switch (id) {
        case PlaceObject::kDropShadowFilter:
            return kDropShadowFilterSize;
        case PlaceObject::kBlurFilter:
            return kBlurFilterSize;
        case PlaceObject::kGlowFilter:
            return kGlowFilterSize;
        case PlaceObject::kBevelFilter:
            return kBevelFilterSize;
        case PlaceObject::kGradientGlowFilter:
        case PlaceObject::kGradientBevelFilter:
            // gradient glow / bevel: the colour count, its colours and ratios, then 19 bytes
            if (pos >= data.size()) break;
            return kGradientFilterCountSize + kGradientFilterBytesPerColor * size_t(data[pos]) +
                   kGradientFilterTailSize;
        case PlaceObject::kConvolutionFilter:
            // convolution: u8 x, u8 y, f32 divisor, f32 bias, x * y f32, rgba, flags
            if (pos + 1 >= data.size()) break;
            return kConvolutionMatrixSizeFieldsSize + kConvolutionDivisorAndBiasSize +
                   kConvolutionBytesPerCell * size_t(data[pos]) * data[pos + 1] + kConvolutionColorAndFlagsSize;
        case PlaceObject::kColorMatrixFilter:
            return kColorMatrixFilterSize;
    }

    throw Gear::LoadError(Gear::format("fire: filter %u", id));
}

}  // namespace

bool ColorTransform::isIdentity() const {
    for (int i = 0; i < 4; i++)
        if (mult[i] != kUnitMultiplier || add[i] != 0) return false;
    return true;
}

// The inner (child's) transform first, then this (its parent's), in 8.8 fixed point, unclamped
// (0xADBA60): mult = child mult x parent mult >> 8, add = child add x parent mult >> 8 + parent add
ColorTransform ColorTransform::operator*(const ColorTransform& inner) const {
    ColorTransform product;
    for (int i = 0; i < 4; i++) {
        product.mult[i] = (mult[i] * inner.mult[i]) >> kFixedPointShift;
        product.add[i] = ((mult[i] * inner.add[i]) >> kFixedPointShift) + add[i];
    }

    return product;
}

u32 BitReader::ub(u32 bitCount) {
    u32 value = 0;
    for (u32 i = 0; i < bitCount; i++) {
        const size_t byte = bit_ / kBitsPerByte;
        if (byte >= data_.size()) throw Gear::LoadError("fire: bit field past the tag's end");

        // the bits are taken most significant first (a named bit index here changed the compiled code: kept inline)
        value = (value << 1) | ((data_[byte] >> (kLastBitInByte - (bit_ & kLastBitInByte))) & 1);
        bit_++;
    }

    return value;
}

i32 BitReader::sb(u32 bitCount) {
    if (bitCount == 0) return 0;
    const u32 value = ub(bitCount);
    if (bitCount >= kBitsPerWord) return i32(value);

    // the top bit of the field is the sign: extend it
    const bool negative = (value & (1u << (bitCount - 1))) != 0;
    if (negative) return i32(i64(value) - (i64(1) << bitCount));
    return i32(value);
}

Rect readRect(BitReader& bits) {
    const u32 bitCount = bits.ub(kRectBitCountBits);
    Rect rect;
    rect.xMin = bits.sb(bitCount);
    rect.xMax = bits.sb(bitCount);
    rect.yMin = bits.sb(bitCount);
    rect.yMax = bits.sb(bitCount);
    bits.align();

    return rect;
}

Matrix readMatrix(BitReader& bits) {
    Matrix matrix;
    if (bits.ub(1)) {  // HasScale
        const u32 scaleBitCount = bits.ub(kMatrixScaleBitCountBits);
        matrix.a = bits.sb(scaleBitCount);
        matrix.d = bits.sb(scaleBitCount);
    }

    if (bits.ub(1)) {  // HasRotate
        const u32 rotateBitCount = bits.ub(kMatrixRotateBitCountBits);
        matrix.b = bits.sb(rotateBitCount);
        matrix.c = bits.sb(rotateBitCount);
    }

    const u32 translateBitCount = bits.ub(kMatrixTranslateBitCountBits);
    matrix.tx = bits.sb(translateBitCount);
    matrix.ty = bits.sb(translateBitCount);
    bits.align();

    return matrix;
}

ColorTransform readColorTransform(BitReader& bits, bool withAlpha) {
    ColorTransform transform;
    const bool hasAdd = bits.ub(1), hasMult = bits.ub(1);
    const u32 bitCount = bits.ub(kColorTransformBitCountBits);
    const int channelCount = withAlpha ? kChannelsWithAlpha : kChannelsWithoutAlpha;

    if (hasMult)
        for (int i = 0; i < channelCount; i++) transform.mult[i] = bits.sb(bitCount);
    if (hasAdd)
        for (int i = 0; i < channelCount; i++) transform.add[i] = bits.sb(bitCount);
    bits.align();

    return transform;
}

u8 TagReader::u8_() {
    if (pos_ + 1 > data_.size()) throw Gear::LoadError("fire: tag too short");
    return data_[pos_++];
}

u16 TagReader::u16_() {
    if (pos_ + 2 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const u16 value = Gear::readU16(data_.data() + pos_);
    pos_ += 2;
    return value;
}

u32 TagReader::u32_() {
    if (pos_ + 4 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const u32 value = Gear::readU32(data_.data() + pos_);
    pos_ += 4;
    return value;
}

f32 TagReader::f32_() {
    if (pos_ + 4 > data_.size()) throw Gear::LoadError("fire: tag too short");
    const f32 value = Gear::readF32(data_.data() + pos_);
    pos_ += 4;
    return value;
}

std::string TagReader::cstr() {
    std::string text;
    while (true) {
        const u8 character = u8_();
        if (!character) break;
        text += char(character);
    }

    return text;
}

Rgba TagReader::rgb() {
    Rgba color;
    color.r = u8_();
    color.g = u8_();
    color.b = u8_();

    return color;
}

Rgba TagReader::rgba() {
    Rgba color = rgb();
    color.a = u8_();
    return color;
}

void TagReader::skip(size_t byteCount) {
    if (pos_ + byteCount > data_.size()) throw Gear::LoadError("fire: tag too short");
    pos_ += byteCount;
}

EditTextDef parseEditText(std::span<const u8> payload) {
    EditTextDef def;
    TagReader reader(payload);
    def.id = reader.u16_();
    {
        BitReader bits(payload, reader.pos());
        def.bounds = readRect(bits);
        reader.seek(bits.bytePos());
    }

    // the two flag bytes, the first's high bit HasText
    const u8 flagsHigh = reader.u8_(), flagsLow = reader.u8_();
    def.flags = u16(flagsHigh << kByteBits | flagsLow);
    if (def.has(EditTextDef::kHasFont)) def.fontId = reader.u16_();
    if (def.has(EditTextDef::kHasFontClass)) def.fontClass = reader.cstr();
    if (def.has(EditTextDef::kHasFont) || def.has(EditTextDef::kHasFontClass)) def.height = reader.u16_();
    if (def.has(EditTextDef::kHasTextColor)) def.color = reader.rgba();
    if (def.has(EditTextDef::kHasMaxLength)) def.maxLength = reader.u16_();
    if (def.has(EditTextDef::kHasLayout)) {
        def.align = reader.u8_();
        def.leftMargin = reader.u16_();
        def.rightMargin = reader.u16_();
        def.indent = reader.u16_();
        def.leading = reader.i16_();
    }

    def.variableName = reader.cstr();
    if (def.has(EditTextDef::kHasText)) def.initialText = reader.cstr();
    return def;
}

PlaceObject parsePlaceObject(u16 tagCode, std::span<const u8> payload) {
    PlaceObject place;
    TagReader reader(payload);
    const bool isPlaceObject3 = tagCode == kPlaceObject3TagCode;
    const u8 flags = reader.u8_();
    const u8 flags3 = isPlaceObject3 ? reader.u8_() : 0;

    place.move = flags & kPlaceFlagMove;
    place.depth = reader.u16_();
    if (isPlaceObject3 &&
        ((flags3 & kPlaceFlag3HasClassName) || ((flags3 & kPlaceFlag3HasImage) && (flags & kPlaceFlagHasCharacter))))
        place.className = reader.cstr();
    if (flags & kPlaceFlagHasCharacter) place.character = reader.u16_();
    if (flags & kPlaceFlagHasMatrix) {
        BitReader bits(payload, reader.pos());
        place.matrix = readMatrix(bits);
        reader.seek(bits.bytePos());
    }

    if (flags & kPlaceFlagHasColorTransform) {
        BitReader bits(payload, reader.pos());
        place.colorTransform = readColorTransform(bits, true);
        reader.seek(bits.bytePos());
    }

    if (flags & kPlaceFlagHasRatio) place.ratio = reader.u16_();
    if (flags & kPlaceFlagHasName) place.name = reader.cstr();
    if (flags & kPlaceFlagHasClipDepth) place.clipDepth = reader.u16_();
    if (isPlaceObject3) {
        if (flags3 & kPlaceFlag3HasFilterList) {
            const u8 filterCount = reader.u8_();
            for (u32 i = 0; i < filterCount; i++) {
                PlaceObject::Filter filter;
                filter.id = reader.u8_();
                const size_t size = filterSize(filter.id, payload, reader.pos());
                filter.data = payload.subspan(reader.pos(), std::min(size, payload.size() - reader.pos()));
                reader.skip(size);
                place.filters.push_back(filter);
            }
        }

        if (flags3 & kPlaceFlag3HasBlendMode) place.blendMode = reader.u8_();
        if (flags3 & kPlaceFlag3HasCacheAsBitmap) place.cacheAsBitmap = reader.u8_() != 0;
    }

    if (flags & kPlaceFlagHasClipActions) place.clipActions = reader.rest();
    return place;
}

}  // namespace LyN::FIRe
