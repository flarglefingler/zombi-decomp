#include "Sound/SLib/Resources/RandomDraws.h"

#include <cmath>

namespace LyN::Sound {

namespace {

constexpr f32 kMinimumSum = 0.1f;        // DAT_00D25090
constexpr f32 kHalf = 0.5f;              // DAT_00D2509C
constexpr f32 kPitchSeparation = 0.03f;  // DAT_00C8DA0C

// The weight at an index, 0 past the end of the weights (the exe reads the heap there)
f32 weightAt(const std::vector<f32>& weights, u32 index) { return index < weights.size() ? weights[index] : 0.0f; }

// 0x5CA5E0's sum over [from, to)
f32 weightSum(const std::vector<f32>& w, u32 from, u32 to) {
    f32 sum = 0.0f;
    if (from >= to) return sum;
    u32 at = from;
    if (to - from > 7) {
        f32 p0 = 0, p1 = 0, p2 = 0, p3 = 0, p4 = 0, p5 = 0, p6 = 0, p7 = 0;
        const u32 stop = to - ((to - from) & 7);
        do {
            p0 += weightAt(w, at);
            p1 += weightAt(w, at + 1);
            p2 += weightAt(w, at + 2);
            p3 += weightAt(w, at + 3);
            p4 += weightAt(w, at + 4);
            p5 += weightAt(w, at + 5);
            p6 += weightAt(w, at + 6);
            p7 += weightAt(w, at + 7);
            at += 8;
        } while (at < stop);
        sum = p6 + p2 + p4 + p0 + p7 + p3 + p5 + p1;
    }

    if (at < to) {
        if (to - at > 3) {
            u32 groups = ((to - at - 4) >> 2) + 1;
            while (groups--) {
                sum = sum + weightAt(w, at) + weightAt(w, at + 1) + weightAt(w, at + 2) + weightAt(w, at + 3);
                at += 4;
            }
        }

        for (; at < to; at++) sum += weightAt(w, at);
    }

    return sum;
}

}  // namespace

i32 weightedDraw(const std::vector<f32>& weights, u32 from, u32 to, Gear::RandomTable& table) {
    const f32 sum = weightSum(weights, from, to);
    if (!(kMinimumSum < std::fabs(sum))) return -1;
    const f32 r = table.next();
    f32 cumulative = weightAt(weights, from);
    u32 slot = from;
    while (slot + 1 <= to) {
        if (r * sum < cumulative) return i32(slot);
        slot++;
        cumulative += weightAt(weights, slot);
    }

    if (r * sum < cumulative) return i32(to) - 1;
    return -1;
}

i32 multiPlayerPick(const std::vector<u16>& cumulative, Gear::RandomTable& table) {
    if (cumulative.empty() || cumulative.back() == 0) return 0;
    f32 value = f32(u32(cumulative.back()) + 1) * table.next();
    value = value <= 0.0f ? value - kHalf : value + kHalf;
    const i32 wanted = i32(value);
    for (size_t i = 0; i < cumulative.size(); i++)
        if (wanted <= i32(cumulative[i])) return i32(i);

    return 0;
}

f32 startDelayDraw(const FileDesc& file, Gear::RandomTable& table) {
    const f32 negated = -file.deltaDelay;
    const f32 value = (file.deltaDelay - negated) * table.next() + negated + file.delay;
    return value < 0.0f ? 0.0f : value;
}

i32 volumeDraw(const SoundSet& set, Gear::RandomTable& table) {
    const f32 value = (f32(set.volRandomMax + 1) - f32(set.volRandomMin)) * table.next() + f32(set.volRandomMin);
    return set.volume + (value <= 0.0f ? i32(value - kHalf) : i32(value + kHalf));
}

f32 pitchDraw(const Insert& pitch, f32 last, Gear::RandomTable& table) {
    const f32 span = pitch.pitchMax - pitch.pitchMin;
    const f32 half = span * kHalf;
    const f32 separation = half <= kPitchSeparation ? half : kPitchSeparation;
    f32 value = span * table.next() + pitch.pitchMin;

    if (std::fabs(last - value) <= separation) {
        value = span * table.next() + pitch.pitchMin;
        if (std::fabs(last - value) <= separation) {
            value = last + separation;
            if (pitch.pitchMax <= value && value != pitch.pitchMax) value = last - separation;
        }
    }

    return value;
}

}  // namespace LyN::Sound
