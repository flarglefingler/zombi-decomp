// The difference between two renders (PixelDifference.h).
#include "Tools/VulkanSpike/PixelDifference.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace Host::Render::Vulkan::Spike {

PixelDifference comparePixels(const u8* a, const u8* b, u32 width, u32 height) {
    PixelDifference result;
    result.pixels = u64(width) * height;
    bool first = true;
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            const size_t at = (size_t(y) * width + x) * 4;
            u32 level = 0;
            for (int channel = 0; channel < 4; channel++)
                level = std::max<u32>(level, u32(std::abs(int(a[at + channel]) - int(b[at + channel]))));
            if (level == 0) continue;
            result.differing++;
            if (level > 1) result.aboveOne++;
            if (level > 2) result.aboveTwo++;
            result.maxLevel = std::max(result.maxLevel, level);
            if (first) {
                result.firstX = x;
                result.firstY = y;
                first = false;
            }
        }
    }
    return result;
}

PixelDifference compareHalfPixels(const u8* a, const u8* b, u32 width, u32 height) {
    PixelDifference result;
    result.pixels = u64(width) * height;
    bool first = true;
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            const size_t at = (size_t(y) * width + x) * 8;
            u32 level = 0;
            for (int channel = 0; channel < 4; channel++) {
                u16 left, right;
                std::memcpy(&left, a + at + channel * 2, 2);
                std::memcpy(&right, b + at + channel * 2, 2);
                level = std::max<u32>(level, u32(std::abs(int(left) - int(right))));
            }
            if (level == 0) continue;
            result.differing++;
            if (level > 1) result.aboveOne++;
            if (level > 2) result.aboveTwo++;
            result.maxLevel = std::max(result.maxLevel, level);
            if (first) {
                result.firstX = x;
                result.firstY = y;
                first = false;
            }
        }
    }
    return result;
}

std::string describe(const PixelDifference& difference) {
    return std::to_string(difference.differing) + " of " + std::to_string(difference.pixels) + " pixels differ (" +
           std::to_string(difference.aboveOne) + " by more than 1 level, " + std::to_string(difference.aboveTwo) +
           " by more than 2), the largest by " + std::to_string(difference.maxLevel) + " levels";
}

}  // namespace Host::Render::Vulkan::Spike
