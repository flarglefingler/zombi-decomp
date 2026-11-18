#include "DataPack/TextureLayout.h"

#include <algorithm>
#include <cstring>

namespace Host::DataPack {

namespace {

constexpr size_t kBlockPixels = 4;
constexpr size_t kAstcBlockBytes = 16;
constexpr size_t kLevelPrefixBytes = 4;  // u16 width, u16 height before every level but the first

// The .tdt header's fields, from the start of the data section
constexpr size_t kTdtFormatOffset = 4;
constexpr size_t kTdtMipsOffset = 5;
constexpr size_t kTdtRepeatedFormatOffset = 8;
constexpr size_t kTdtKindOffset = 9;
constexpr size_t kTdtWidthOffset = 10;
constexpr size_t kTdtHeightOffset = 12;

// The resource header's two copies of the data-section size and the reference table's size
constexpr size_t kSection1SizeOffset = 0;
constexpr size_t kSection1SizeAgainOffset = 4;
constexpr size_t kSection2SizeOffset = 8;
constexpr size_t kTagOffset = 0x14;

}  // namespace

u8 astcFormatCode(u32 blockSize, bool normalLayout) {
    return u8(kAstcFormatFirst + (normalLayout ? kAstcNormalFlag : 0) + blockSize);
}

bool isAstcFormat(u8 format) {
    if (format < kAstcFormatFirst) return false;
    const u32 block = astcBlockSize(format);
    return block == 4 || block == 5 || block == 6 || block == 8;
}

u32 astcBlockSize(u8 format) { return u32(format - kAstcFormatFirst) & 0x0F; }

bool isAstcNormal(u8 format) { return (u32(format - kAstcFormatFirst) & kAstcNormalFlag) != 0; }

bool knownTextureFormat(u8 format) {
    switch (format) {
        case kFormatA8R8G8B8:
        case kFormatDxt1:
        case kFormatDxt3:
        case kFormatDxt5:
        case kFormatL8:
        case kFormatA8L8:
        case kFormatBc4:
        case kFormatBc5:
            return true;
        default:
            return isAstcFormat(format);
    }
}

bool isBlockCompressedFormat(u8 format) {
    return format == kFormatDxt1 || format == kFormatDxt3 || format == kFormatDxt5 || format == kFormatBc4 ||
           format == kFormatBc5;
}

size_t textureLevelSize(u8 format, u32 width, u32 height) {
    if (isAstcFormat(format)) {
        const u32 block = astcBlockSize(format);
        return size_t((width + block - 1) / block) * ((height + block - 1) / block) * kAstcBlockBytes;
    }

    const size_t blocks = std::max<size_t>(1, (width + kBlockPixels - 1) / kBlockPixels) *
                          std::max<size_t>(1, (height + kBlockPixels - 1) / kBlockPixels);
    switch (format) {
        case kFormatDxt1:
        case kFormatBc4:
            return blocks * 8;
        case kFormatDxt3:
        case kFormatDxt5:
        case kFormatBc5:
            return blocks * 16;
        case kFormatA8R8G8B8:
            return size_t(width) * height * 4;
        case kFormatL8:
            return size_t(width) * height;
        case kFormatA8L8:
            return size_t(width) * height * 2;
        default:
            return 0;
    }
}

std::optional<TextureLayout> parseTextureLayout(std::span<const u8> file) {
    if (file.size() < kResourceHeaderBytes + kTdtHeaderBytes) return std::nullopt;
    if (std::memcmp(file.data() + kTagOffset, "TDT_", 4) != 0) return std::nullopt;

    const u32 section1 = Gear::readU32(file.data() + kSection1SizeOffset);
    const u32 section2 = Gear::readU32(file.data() + kSection2SizeOffset);
    if (section1 != Gear::readU32(file.data() + kSection1SizeAgainOffset)) return std::nullopt;
    if (kResourceHeaderBytes + u64(section1) + section2 != file.size()) return std::nullopt;

    const u8* data = file.data() + kResourceHeaderBytes;
    TextureLayout layout;
    layout.format = data[kTdtFormatOffset];
    layout.mips = data[kTdtMipsOffset];
    layout.kind = data[kTdtKindOffset];
    if (!knownTextureFormat(layout.format) || data[kTdtRepeatedFormatOffset] != layout.format) return std::nullopt;
    if (layout.kind != kTdtKindFlat && layout.kind != kTdtKindCube) return std::nullopt;
    if (layout.mips == 0) return std::nullopt;

    layout.faces = layout.kind == kTdtKindCube ? 6 : 1;
    layout.headerSize = kResourceHeaderBytes + kTdtHeaderBytes;
    u32 width = Gear::readU16(data + kTdtWidthOffset);
    u32 height = Gear::readU16(data + kTdtHeightOffset);
    size_t position = layout.headerSize;
    const size_t section1End = kResourceHeaderBytes + section1;

    for (u32 face = 0; face < layout.faces; face++) {
        for (u32 level = 0; level < layout.mips; level++) {
            TextureLevelPiece piece;
            piece.face = face;
            piece.level = level;
            piece.offset = position;
            if (face > 0 || level > 0) {
                if (position + kLevelPrefixBytes > section1End) return std::nullopt;
                width = Gear::readU16(file.data() + position);
                height = Gear::readU16(file.data() + position + 2);
                position += kLevelPrefixBytes;
            }

            piece.width = width;
            piece.height = height;
            piece.pixelOffset = position;
            piece.pixelSize = textureLevelSize(layout.format, width, height);
            position += piece.pixelSize;
            if (position > section1End) return std::nullopt;
            piece.size = position - piece.offset;
            layout.levels.push_back(piece);
        }
    }

    if (position != section1End) return std::nullopt;
    layout.tailOffset = position;
    layout.tailSize = file.size() - position;
    return layout;
}

std::vector<u8> rewriteTextureHeader(std::span<const u8> header, u8 format, u32 section1Size) {
    std::vector<u8> out(header.begin(), header.end());
    for (size_t offset : {kSection1SizeOffset, kSection1SizeAgainOffset}) {
        for (int i = 0; i < 4; i++) out[offset + i] = u8(section1Size >> (8 * i));
    }

    out[kResourceHeaderBytes + kTdtFormatOffset] = format;
    out[kResourceHeaderBytes + kTdtRepeatedFormatOffset] = format;
    return out;
}

}  // namespace Host::DataPack
