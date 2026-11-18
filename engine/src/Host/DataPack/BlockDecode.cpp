#include "DataPack/BlockDecode.h"

#include "DataPack/TextureLayout.h"

namespace Host::DataPack {

namespace {

constexpr u32 kBlock = 4;
constexpr u32 kChannels = 4;

struct Rgba {
    u8 r, g, b, a;
};

Rgba expand565(u16 colour) {
    const u32 r = (colour >> 11) & 31;
    const u32 g = (colour >> 5) & 63;
    const u32 b = colour & 31;
    return {u8((r << 3) | (r >> 2)), u8((g << 2) | (g >> 4)), u8((b << 3) | (b >> 2)), 255};
}

// A BC1 colour block: two 565 endpoints, then 2-bit indices. `allowTransparent` is false inside BC2/BC3, whose colour
// half always uses the four-colour mode.
void decodeColourBlock(const u8* block, bool allowTransparent, Rgba out[16]) {
    const u16 colour0 = Gear::readU16(block);
    const u16 colour1 = Gear::readU16(block + 2);
    const Rgba first = expand565(colour0);
    const Rgba second = expand565(colour1);
    Rgba palette[4] = {first, second, {}, {}};

    if (colour0 > colour1 || !allowTransparent) {
        palette[2] = {u8((2 * first.r + second.r) / 3), u8((2 * first.g + second.g) / 3),
                      u8((2 * first.b + second.b) / 3), 255};
        palette[3] = {u8((first.r + 2 * second.r) / 3), u8((first.g + 2 * second.g) / 3),
                      u8((first.b + 2 * second.b) / 3), 255};
    } else {
        palette[2] = {u8((first.r + second.r) / 2), u8((first.g + second.g) / 2), u8((first.b + second.b) / 2), 255};
        palette[3] = {0, 0, 0, 0};
    }

    const u32 indices = Gear::readU32(block + 4);
    for (u32 i = 0; i < 16; i++) out[i] = palette[(indices >> (2 * i)) & 3];
}

// A BC4 block: two 8-bit endpoints, then 3-bit indices (48 bits)
void decodeSingleChannelBlock(const u8* block, u8 out[16]) {
    const u32 end0 = block[0];
    const u32 end1 = block[1];
    u8 palette[8] = {u8(end0), u8(end1)};
    if (end0 > end1) {
        for (u32 i = 1; i < 7; i++) palette[i + 1] = u8(((7 - i) * end0 + i * end1) / 7);
    } else {
        for (u32 i = 1; i < 5; i++) palette[i + 1] = u8(((5 - i) * end0 + i * end1) / 5);
        palette[6] = 0;
        palette[7] = 255;
    }

    u64 bits = 0;
    for (int i = 0; i < 6; i++) bits |= u64(block[2 + i]) << (8 * i);
    for (u32 i = 0; i < 16; i++) out[i] = palette[(bits >> (3 * i)) & 7];
}

void put(std::vector<u8>& image, u32 width, u32 height, u32 x, u32 y, Rgba colour) {
    if (x >= width || y >= height) return;
    u8* pixel = &image[(size_t(y) * width + x) * kChannels];
    pixel[0] = colour.r;
    pixel[1] = colour.g;
    pixel[2] = colour.b;
    pixel[3] = colour.a;
}

}  // namespace

std::vector<u8> decodeTextureLevel(u8 format, u32 width, u32 height, std::span<const u8> pixels) {
    if (pixels.size() < textureLevelSize(format, width, height)) throw Gear::LoadError("texture level: short pixels");
    std::vector<u8> image(size_t(width) * height * kChannels);

    if (!isBlockCompressedFormat(format)) {
        for (u32 y = 0; y < height; y++) {
            for (u32 x = 0; x < width; x++) {
                const size_t index = size_t(y) * width + x;
                switch (format) {
                    case kFormatA8R8G8B8:  // stored B, G, R, A
                        put(image, width, height, x, y,
                            {pixels[index * 4 + 2], pixels[index * 4 + 1], pixels[index * 4], pixels[index * 4 + 3]});
                        break;
                    case kFormatL8:
                        put(image, width, height, x, y, {pixels[index], pixels[index], pixels[index], 255});
                        break;
                    case kFormatA8L8:
                        put(image, width, height, x, y,
                            {pixels[index * 2], pixels[index * 2], pixels[index * 2], pixels[index * 2 + 1]});
                        break;
                    default:
                        throw Gear::LoadError("texture level: format not decoded");
                }
            }
        }

        return image;
    }

    const u32 blocksX = std::max(1u, (width + kBlock - 1) / kBlock);
    const u32 blocksY = std::max(1u, (height + kBlock - 1) / kBlock);
    const size_t blockBytes = (format == kFormatDxt1 || format == kFormatBc4) ? 8 : 16;

    for (u32 by = 0; by < blocksY; by++) {
        for (u32 bx = 0; bx < blocksX; bx++) {
            const u8* block = pixels.data() + (size_t(by) * blocksX + bx) * blockBytes;
            Rgba texels[16];
            u8 first[16], second[16];

            switch (format) {
                case kFormatDxt1:
                    decodeColourBlock(block, true, texels);
                    break;
                case kFormatDxt3:
                    decodeColourBlock(block + 8, false, texels);
                    for (u32 i = 0; i < 16; i++) {
                        const u32 alpha = (block[i / 2] >> (4 * (i & 1))) & 15;
                        texels[i].a = u8(alpha * 17);
                    }
                    break;
                case kFormatDxt5:
                    decodeColourBlock(block + 8, false, texels);
                    decodeSingleChannelBlock(block, first);
                    for (u32 i = 0; i < 16; i++) texels[i].a = first[i];
                    break;
                case kFormatBc4:
                    decodeSingleChannelBlock(block, first);
                    for (u32 i = 0; i < 16; i++) texels[i] = {first[i], first[i], first[i], 255};
                    break;
                case kFormatBc5:
                    decodeSingleChannelBlock(block, first);
                    decodeSingleChannelBlock(block + 8, second);
                    for (u32 i = 0; i < 16; i++) texels[i] = {first[i], second[i], 0, 255};
                    break;
            }

            for (u32 i = 0; i < 16; i++) put(image, width, height, bx * kBlock + i % 4, by * kBlock + i / 4, texels[i]);
        }
    }

    return image;
}

}  // namespace Host::DataPack
