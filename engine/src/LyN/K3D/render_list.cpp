#include "K3D/render_list.h"

#include <bit>
#include <utility>

namespace LyN::K3D {

// 0x4D10D0: `(uint)fVar3 >> 3 | (uint)bVar1 << 0x1d`, the float read as its bits (MOVSS into the
// compared register, no conversion).
u32 renderListKey(f32 depth, u8 zList) { return (std::bit_cast<u32>(depth) >> 3) | (u32(zList) << 29); }

f32 renderListDepth(Gear::Vec3 centre, Gear::Vec3 forward, f32 translation, bool backToFront, f32 farTwice) {
    // 0x4D10D0: MULSS e8 * x, MULSS f8 * y, ADDSS, MULSS 108 * z, ADDSS, ADDSS 118
    volatile f32 byX = forward.x * centre.x;
    volatile f32 byY = forward.y * centre.y;
    volatile f32 sum = byY + byX;
    volatile f32 byZ = forward.z * centre.z;

    sum = sum + byZ;
    f32 depth = sum + translation;
    if (backToFront) depth = farTwice - depth;
    return depth;
}

namespace {

// 0x4A6C30: the keys and their indices as pairs; for each position, every later pair is compared
// with it and exchanged when its key is smaller. Not stable.
std::vector<u32> exchangeSort(const std::vector<u32>& keys) {
    const size_t n = keys.size();
    std::vector<std::pair<u32, u32>> pairs(n);
    for (size_t i = 0; i < n; i++) pairs[i] = {keys[i], u32(i)};
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i + 1; j < n; j++) {
            if (pairs[j].first < pairs[i].first) std::swap(pairs[i], pairs[j]);
        }
    }

    std::vector<u32> order(n);
    for (size_t i = 0; i < n; i++) order[i] = pairs[i].second;
    return order;
}

// One counting pass over byte `shift / 8` of the key (0x4A7860 for the lowest byte, 0x4A7790,
// 0x4A7930 and 0x4A7A00 for the next three): each entry goes to the slot after the entries whose
// byte is smaller, in the order it is met.
void radixPass(const std::vector<std::pair<u32, u32>>& from, std::vector<std::pair<u32, u32>>& to, int shift) {
    u32 counts[256] = {};
    for (const auto& e : from) counts[(e.first >> shift) & 0xFF]++;
    u32 sum = 0;
    for (u32& c : counts) {
        const u32 here = c;
        c = sum;
        sum += here;
    }

    for (const auto& e : from) to[counts[(e.first >> shift) & 0xFF]++] = e;
}

// 0x4A7860, 0x4A7790, 0x4A7930, 0x4A7A00: the byte passes from the lowest to the highest, entries
// going to the scratch array and back: stable.
std::vector<u32> radixSort(const std::vector<u32>& keys) {
    const size_t n = keys.size();
    std::vector<std::pair<u32, u32>> a(n), b(n);
    for (size_t i = 0; i < n; i++) a[i] = {keys[i], u32(i)};
    radixPass(a, b, 0);
    radixPass(b, a, 8);
    radixPass(a, b, 16);
    radixPass(b, a, 24);
    std::vector<u32> order(n);
    for (size_t i = 0; i < n; i++) order[i] = a[i].second;

    return order;
}

}  // namespace

// 0x4A6BA0: nothing to do below two entries, the exchange sort below 60 (0x3C), the radix sort from
// there.
std::vector<u32> renderListSort(const std::vector<u32>& keys) {
    if (keys.size() < 2) {
        std::vector<u32> order(keys.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = u32(i);
        return order;
    }

    return keys.size() < 60 ? exchangeSort(keys) : radixSort(keys);
}

}  // namespace LyN::K3D
