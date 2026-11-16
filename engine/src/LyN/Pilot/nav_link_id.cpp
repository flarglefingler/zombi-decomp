#include "Pilot/nav_link_id.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "Pilot/NavMesh.h"

namespace LyN::Pilot {

namespace {

// CRC-32 (the reflected 0xEDB88320 polynomial, 0x59EEB0 with seed 0)
u32 crc32(const u8* data, size_t n) {
    u32 c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }

    return ~c;
}

// 0x406250: a coordinate × 100 (pow(10, 2)), its integer part; a fraction beyond 0.99 rounds the
// part away from zero; the integer by truncation
i32 scaled(f32 f) {
    const f32 scale = 100.0f;
    double whole = 0;
    const double frac = std::modf(double(scale * f), &whole);
    f32 r = f32(whole);

    if (1.0f - scale * 0.0001f < std::fabs(f32(frac))) r = f32((0.0 < f32(frac) ? 1 : 0) * 2 - 1) + r;
    return i32(r);
}

// 0x406220 (qsort's comparison of two points)
int compare(const i32* a, const i32* b) { return ((((a[0] - b[0]) * 10 - b[1]) + a[1]) * 10 - b[2]) + a[2]; }

template <class T>
void put(std::vector<u8>& out, T v) {
    u8 b[sizeof(T)];
    std::memcpy(b, &v, sizeof(T));
    out.insert(out.end(), b, b + sizeof(T));
}

}  // namespace

u32 navLinkHash(const NavLinkKey& key) {
    // 0x406370: the points' integers (a point link has two; the rest are zero)
    i32 p[4][3] = {};
    const int used = key.kind == 1 ? 4 : 2;
    for (int i = 0; i < used; i++) {
        p[i][0] = scaled(key.point[i].x);
        p[i][1] = scaled(key.point[i].y);
        p[i][2] = scaled(key.point[i].z);
    }

    // 0x406530: qsort(…, 4, 12, 0x406220); four elements go through the CRT's short sort: the
    // greatest moved to the end, repeatedly
    for (int hi = 3; hi > 0; hi--) {
        int max = 0;
        for (int i = 1; i <= hi; i++)
            if (compare(p[i], p[max]) > 0) max = i;
        if (max != hi)
            for (int k = 0; k < 3; k++) std::swap(p[max][k], p[hi][k]);
    }

    // 0x406440: the points, the type (8 bytes), the kind, the one-way flag, the layer, then the
    // meshes' two words each
    std::vector<u8> bytes;
    for (const auto& pt : p)
        for (i32 v : pt) put(bytes, v);
    put(bytes, key.typeLo);
    put(bytes, key.typeHi);
    put(bytes, key.kind);
    put(bytes, u8(key.oneWay ? 1 : 0));
    put(bytes, key.layer);
    const u32 w18[2] = {u32(key.mesh[0] ? key.mesh[0]->actorId() : 0), u32(key.mesh[1] ? key.mesh[1]->actorId() : 0)};
    const u32 w24[2] = {key.mesh[0] ? key.mesh[0]->word118() : 0, key.mesh[1] ? key.mesh[1]->word118() : 0};
    put(bytes, w18[0]);
    put(bytes, w18[1]);
    put(bytes, w24[0]);
    put(bytes, w24[1]);

    return crc32(bytes.data(), bytes.size());
}

}  // namespace LyN::Pilot
