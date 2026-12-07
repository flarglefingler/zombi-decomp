// The screen-space AO's constants (AmbientOcclusion.h): the sample pattern, the target sizes and the block's fields.
// Moved without a change of arithmetic out of Renderer::Impl::encodeAmbientOcclusion and its anonymous namespace
// (Render/Metal/AmbientOcclusionBloom.mm).

#include "Render/AmbientOcclusion/AmbientOcclusion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace Host::Render {

namespace {

// The sample pattern (0x51B320): 32 offsets, drawn 16 at a time by the 16-tap technique.
constexpr int kAoSampleCount = 32;
constexpr int kAoCandidateCount = 5 * kAoSampleCount;  // 0x51B320 starts with 5*N random points in [-1, 1]^2
// [I] the fixed seed that replaces the game's random table: the routine's own address
constexpr u32 kAoPatternSeed = 0x51B320u;

// The xorshift32 generator that makes the candidate points from that seed (ours, not the game's).
constexpr u32 kXorshiftLeftFirst = 13;
constexpr u32 kXorshiftRight = 17;
constexpr u32 kXorshiftLeftSecond = 5;
constexpr u32 kRandomMantissaMask = 0xFFFFFFu;  // 24 bits of the state ...
constexpr f32 kRandomScale = 2.0f / 16777216.0f;  // ... over 2^24, times 2, minus 1: [-1, 1)

// The AO's render targets (0x51A6B0): the quarter-size ones round each dimension up to a multiple of 16.
constexpr f32 kAoQuarterScale = 0.25f;
constexpr u32 kAoMinimumQuarterSize = 16u;
constexpr u32 kAoSizeRoundMask = 15u;

// The constants the apply reads: the PC exe's AO constant block at 0xC6F080..0xC6F0B0.
constexpr f32 kAoOffsetFactor = 0.36f;  // ps_AOParam.f4_OffsetFactor: the offsets' scale (x; y is scaled by the aspect)
// [I] f4_Param.x and .y: -1/16 (the 16 taps' weight) and 1; our shader does not read them
constexpr f32 kAoParameterX = -0.0625f;
constexpr f32 kAoParameterY = 1.0f;
constexpr f32 kAoFalloffScale = -0.69444442f;  // f4_Param.z: the distance weight is saturate(dist^2 * z + w) ...
constexpr f32 kAoFalloffBias = 1.0f;  // ... f4_Param.w
constexpr f32 kAoBlurDepthThreshold = 0.1f;  // ps_BlurParam.f4_Threshold.x: depth steps past 0.1 m have weight zero
constexpr f32 kAoBlurDepthScale = 10.0f;  // ... .y
constexpr f32 kAoBlurShiftPixels = 1.5f;  // the first blur's pixel shift in quarter-size pixels (zw)

// 0x51B320 starts with 5*N random points in [-1, 1]^2, repeatedly merges the closest pair,
// centres the result, sorts by Y, and sorts each half by X. A fixed seed replaces its run-time
// random table; the frame draws the 16-tap technique with each half of the 32 offsets.
std::array<std::array<f32, 2>, kAoSampleCount> samplePattern() {
    std::vector<std::array<f32, 2>> points;
    points.reserve(kAoCandidateCount);
    u32 state = kAoPatternSeed;
    auto random = [&]() {
        state ^= state << kXorshiftLeftFirst;
        state ^= state >> kXorshiftRight;
        state ^= state << kXorshiftLeftSecond;
        return f32(state & kRandomMantissaMask) * kRandomScale - 1.0f;
    };

    // 0x51B3BD..0x51B3C7 has a radius check, but its two comparisons amount to accepting
    // every finite point; it does not restrict these candidates to a disk.
    for (int i = 0; i < kAoCandidateCount; i++) points.push_back({random(), random()});
    while (points.size() > kAoSampleCount) {
        f32 closest = std::numeric_limits<f32>::infinity();
        size_t closestA = 0;
        size_t closestB = 1;

        for (size_t i = 0; i < points.size(); i++) {
            for (size_t j = i + 1; j < points.size(); j++) {
                const f32 deltaX = points[i][0] - points[j][0];
                const f32 deltaY = points[i][1] - points[j][1];
                const f32 distanceSquared = deltaX * deltaX + deltaY * deltaY;

                if (distanceSquared < closest) closest = distanceSquared, closestA = i, closestB = j;
            }
        }

        points[closestA][0] = (points[closestA][0] + points[closestB][0]) * 0.5f;
        points[closestA][1] = (points[closestA][1] + points[closestB][1]) * 0.5f;
        points.erase(points.begin() + closestB);
    }

    f32 mean[2] = {};
    for (const auto& point : points) mean[0] += point[0], mean[1] += point[1];
    mean[0] /= f32(kAoSampleCount), mean[1] /= f32(kAoSampleCount);
    std::array<std::array<f32, 2>, kAoSampleCount> pattern{};
    for (int i = 0; i < kAoSampleCount; i++) pattern[i] = {points[i][0] - mean[0], points[i][1] - mean[1]};

    // 0x51B320 calls qsort once on Y, then on X in each 16-point half. 0x51A6B0 draws the
    // 16-tap technique once with each half.
    std::sort(pattern.begin(), pattern.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
    std::sort(pattern.begin(), pattern.begin() + kAoHalfSampleCount,
              [](const auto& a, const auto& b) { return a[0] < b[0]; });
    std::sort(pattern.begin() + kAoHalfSampleCount, pattern.end(),
              [](const auto& a, const auto& b) { return a[0] < b[0]; });

    return pattern;
}

}  // namespace

AoQuarterSize aoQuarterSize(u32 width, u32 height) {
    // 0x51A6B0 rounds each quarter-size dimension up to a multiple of 16. The final
    // AOResult target has the full view dimensions.
    const u32 quarterWidth = std::max(
        kAoMinimumQuarterSize, (u32(std::lround(f32(width) * kAoQuarterScale)) + kAoSizeRoundMask) & ~kAoSizeRoundMask);
    const u32 quarterHeight =
        std::max(kAoMinimumQuarterSize,
                 (u32(std::lround(f32(height) * kAoQuarterScale)) + kAoSizeRoundMask) & ~kAoSizeRoundMask);

    return {quarterWidth, quarterHeight};
}

AoUniforms buildAoUniforms(f32 fovY, const Gear::Mat4& view, u32 width, u32 height, AoQuarterSize quarter) {
    AoUniforms ao{};
    const f32 halfFov = std::tan(fovY * 0.5f);
    ao.projection[0] = halfFov * f32(width) / f32(height);
    ao.projection[1] = halfFov;
    ao.projection[2] = 1.0f / f32(quarter.width);
    ao.projection[3] = 1.0f / f32(quarter.height);
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) ao.viewRows[row][col] = view.at(row, col) * (row == 2 ? -1.0f : 1.0f);

    // Constants from the PC exe's AO constant block at 0xC6F080..0xC6F0B0.
    ao.offsetFactor[0] = kAoOffsetFactor;
    ao.offsetFactor[1] = kAoOffsetFactor * f32(width) / f32(height);
    ao.parameters[0] = kAoParameterX;
    ao.parameters[1] = kAoParameterY;
    ao.parameters[2] = kAoFalloffScale;
    ao.parameters[3] = kAoFalloffBias;
    ao.blur[0] = kAoBlurDepthThreshold;
    ao.blur[1] = kAoBlurDepthScale;
    ao.blur[2] = kAoBlurShiftPixels / f32(quarter.width);
    ao.blur[3] = kAoBlurShiftPixels / f32(quarter.height);

    return ao;
}

void aoSetSampleOffsets(AoUniforms& ao, int first) {
    static const auto offsets = samplePattern();
    for (int i = 0; i < kAoHalfSampleCount; i++)
        ao.sampleOffset[i][0] = offsets[first + i][0], ao.sampleOffset[i][1] = offsets[first + i][1];
}

void aoSetBlurShift(AoUniforms& ao, f32 pixels, AoQuarterSize quarter) {
    ao.blur[2] = pixels / f32(quarter.width);
    ao.blur[3] = pixels / f32(quarter.height);
}

}  // namespace Host::Render
