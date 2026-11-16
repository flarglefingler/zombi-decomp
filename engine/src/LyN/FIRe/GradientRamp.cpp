#include "FIRe/GradientRamp.h"

#include <algorithm>
#include <cmath>

#include "FIRe/Tessellation/trig.h"

namespace LyN::FIRe {

namespace {

constexpr u32 kInitialTexel = 0xFF0000FF;  // 0xFF0000FF as FUN_00482130 fills the texture

// the next power of two by rotating a one up (the exe's loops: `v << 1 | (int)v < 0`)
u32 powerOfTwoAtLeast(u32 v) {
    u32 p = 1;
    while (p < v) p = p << 1 | (i32(p) < 0 ? 1u : 0u);
    return p;
}

u32 pack(const u8* t, u32 format) {  // t: R, G, B, A (0xB48650's three layouts)
    const u32 r = t[0], g = t[1], b = t[2], a = t[3];
    switch (format) {
        case 0:
            return (r << 24) | (g << 16) | (b << 8) | a;
        case 1:
            return (a << 24) | (r << 16) | (g << 8) | b;
        default:
            return (a << 24) | (b << 16) | (g << 8) | r;
    }
}

}  // namespace

u64 gradientKeyHash(const GradientKey& key) {
    u64 h = 0xCBF29CE484222325ull;
    auto add = [&](u8 b) {
        h ^= b;
        h *= 0x100000001B3ull;
    };

    for (u32 i = 0; i < key.count && i < 16; i++) {
        add(key.ratio[i]);
        for (int c = 0; c < 4; c++) add(key.rgba[i][c]);
    }

    add(key.count);
    add(key.mode);
    return h;
}

void gradientRampSize(const GradientKey& key, u32& width, u32& height) {
    f32 finest = 0;       // fVar1: the largest colour change per ratio step
    f32 smallest = 256;   // fVar4: the smallest positive ratio step (DAT_00c69828)
    const u32 count = key.count;
    bool fine = false;

    if (count > 1) {
        for (u32 i = 1; i < count; i++) {
            const f32 step = f32(i32(key.ratio[i]) - i32(key.ratio[i - 1]));
            if (0.0f < step) {
                for (int c = 0; c < 4; c++) {
                    const f32 change = f32(std::abs(i32(key.rgba[i][c]) - i32(key.rgba[i - 1][c]))) / step;
                    if (finest < change) finest = change;
                }

                if (step < smallest) smallest = step;
            }
        }

        fine = 1.0f <= finest;
    }

    if (fine) {
        // 2048 (0xCFC570) over the smallest step, rounded to the nearest, as a power of two; and at
        // least a power of two over 16 a stop
        const u32 wanted = u32(i64(std::nearbyint(2048.0f / smallest)));
        width = 1;
        if (wanted > 1) width = powerOfTwoAtLeast(wanted);
        const u32 perStop = count * 16;
        u32 least = 1;
        if (count != 0 && perStop != 1) least = powerOfTwoAtLeast(perStop);
        if (width < least) width = least;
    } else {
        width = 1;
        if (count * 8 > 1) width = powerOfTwoAtLeast(count * 8);
    }

    if (key.mode == 0) {
        height = 1;
    } else {
        height = width * 2;
        width = width * 2;
    }

    if (width > 0x400) {
        width = 0x400;
        if (key.mode != 0) height = 0x400;
    }
}

GradientRamp makeGradientRamp(const GradientKey& key, u32 format) {
    GradientRamp ramp;
    ramp.id = gradientKeyHash(key) ^ format;
    gradientRampSize(key, ramp.width, ramp.height);
    ramp.pixels.assign(size_t(ramp.width) * ramp.height, kInitialTexel);
    const u32 W = ramp.width, H = ramp.height;

    // 0xAB51D0's checks: the width at least 2 (0xFFFFFFF4 otherwise), the height at least 1 for a
    // row and 2 for a square, both powers of two up to 0x1000
    const u32 minHeight = (key.mode != 0) + 1;
    auto isPow2 = [](u32 v) { return (-v & v) == v; };
    if (W < 2 || !(minHeight <= H && W < 0x1001 && H < 0x1001 && isPow2(W) && isPow2(H))) {
        ramp.refused = true;
        return ramp;
    }

    // 0xB48650: the colour at each of N = max(W, H) steps along the ratios, a stop's colour
    // changing linearly to the next in 9.23 fixed point, and the first colour before the first
    // stop, the last after the last
    const u32 N = std::max(W, H);
    u32 log2N = 0;
    for (u32 v = N >> 1; v != 0; v >>= 1) log2N++;
    const u32 stops = std::min<u32>(key.count, N);
    auto toSteps = [&](i32 ratio) -> i32 {  // a ratio byte (a difference) in steps of N
        if (log2N < 9) return log2N < 8 ? ratio >> (8 - log2N) : ratio;
        return i32(u32(ratio) << (log2N - 8));
    };
    std::vector<u8> table(size_t(4) * 8192, 0);
    auto putColor = [&](u32 index, const u8* c) {
        for (int k = 0; k < 4; k++) table[index * 4 + k] = c[k];
    };

    u32 filled = 0;
    const u32 lead = u32(toSteps(key.ratio[0]));
    for (u32 i = 0; i < lead; i++) putColor(i, key.rgba[0]);
    filled = lead;
    u32 i = 1;
    if (stops > 1) {
        for (; i < stops; i++) {
            if (key.ratio[i - 1] == 0xFF) break;
            const i32 steps = toSteps(i32(key.ratio[i]) - i32(key.ratio[i - 1]));
            if (steps == 0) continue;
            const u8* p = key.rgba[i - 1];
            const u8* q = key.rgba[i];
            i32 acc[4], rate[4];

            for (int c = 0; c < 4; c++) {
                rate[c] = i32(u32(q[c]) * 0x800000u - u32(p[c]) * 0x800000u) / steps;
                acc[c] = i32(u32(p[c]) * 0x800000u + 0x400000u);
            }

            u8 texel[4];
            for (int c = 0; c < 4; c++) texel[c] = u8(acc[c] >> 23);
            putColor(filled++, texel);
            for (i32 k = steps - 1; k > 0; k--) {
                for (int c = 0; c < 4; c++) {
                    acc[c] = i32(u32(acc[c]) + u32(rate[c]));
                    texel[c] = u8(acc[c] >> 23);
                }

                putColor(filled++, texel);
            }
        }
    }

    // after the loop `i` is the stop past the last one used: the tail is the colour before it
    const u8* tail = key.rgba[i - 1];
    for (u32 k = filled; k < N; k++) putColor(k, tail);

    if (key.mode == 0) {
        for (u32 x = 0; x < W; x++) ramp.pixels[x] = pack(&table[x * 4], format);
        return ramp;
    }

    if (key.mode > 2) return ramp;

    // radial: a quarter of the circle by the length from the centre (0xB04130, in 16.16, doubled
    // for the index), mirrored into the other three
    f32 scaleX = 1.0f, scaleY = 1.0f;
    if (W != N) scaleX = f32(N) / f32(W);
    if (H != N) scaleY = f32(N) / f32(H);
    const u32 rows = H >> 1, half = W >> 1;
    if (rows == 0) return ramp;
    i32 lower = i32(W * H >> 1);
    i32 upper = lower - i32(W);
    i32 lowerLeft = lower - 1 + i32(half);
    i32 upperLeft = i32(half) - 1 + upper;

    for (u32 row = 1; row <= rows; row++) {
        const i32 y = i32(std::nearbyint(f32(row) * scaleY));
        const i32 yFix = (y - 1) * 0x10000;
        if (half != 0) {
            for (u32 col = 0; col < half; col++) {
                const i32 x = i32(std::nearbyint(scaleX * f32(col + 1)));
                const i32 distance = Tessellation::hypot16(x * 0x10000 - 0x10000, yFix);
                const u32 index = u32(distance >> 15);

                if (N - 1 <= index) {
                    // past the end of the ramp: the rest of the row, outward from here, is its last colour
                    const u32 texel = pack(&table[(N - 1) * 4], format);
                    for (u32 k = col; k < half; k++) {
                        ramp.pixels[size_t(lower) + half + k] = texel;
                        ramp.pixels[size_t(lower) + half - k - 1] = texel;
                        ramp.pixels[size_t(upper) + half + k] = texel;
                        ramp.pixels[size_t(upper) + half - k - 1] = texel;
                    }

                    break;
                }

                const u32 texel = pack(&table[index * 4], format);
                ramp.pixels[size_t(lower) + half + col] = texel;
                ramp.pixels[size_t(lowerLeft) - col] = texel;
                ramp.pixels[size_t(upper) + half + col] = texel;
                ramp.pixels[size_t(upperLeft) - col] = texel;
            }
        }

        upper -= i32(W);
        upperLeft -= i32(W);
        lower += i32(W);
        lowerLeft += i32(W);
    }

    return ramp;
}

}  // namespace LyN::FIRe
