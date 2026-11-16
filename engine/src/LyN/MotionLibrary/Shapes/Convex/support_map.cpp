#include "MotionLibrary/Shapes/Convex/support_map.h"

#include <cmath>
#include <utility>

#include "CRuntime/Libm.h"

namespace LyN::MotionLibrary {

namespace {

// CVTTSS2SI: truncation, 0x80000000 for a NaN or out of range
i32 truncate(f32 v) { return (v >= -2147483648.0f && v < 2147483648.0f) ? i32(v) : i32(0x80000000u); }

std::vector<Vec3> outwardNormals(const Vec3* p, const HullTriangle* triangles, u32 count, Vec3 average) {
    // 0x8F8A30 (+0xFC, freed by 0x8FA480): (b − a) × (c − a), normalised unless every component
    // is within 1e−10, turned away from the vertices' average
    std::vector<Vec3> normals(count);
    for (u32 i = 0; i < count; i++) {
        const HullTriangle& t = triangles[i];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3 n = LyN::MotionLibrary::cross(e1, e2);

        if (!(std::fabs(n.x) <= 1e-10f) || !(std::fabs(n.y) <= 1e-10f) || !(std::fabs(n.z) <= 1e-10f)) {
            const f32 inv = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);
            n = {n.x * inv, n.y * inv, n.z * inv};
        }

        const f32 side = ((average.y - a.y) * n.y + (average.x - a.x) * n.x) + (average.z - a.z) * n.z;
        if (side > 0.0f) n = {-n.x, -n.y, -n.z};
        normals[i] = n;
    }

    return normals;
}

// 0x8FAC00's key: the normal's angle round the fan's axis in its frame (tangent t, bitangent b),
// (atan2(b·n, t·n) + π) × 10430.219 truncated to 16 bits. The first normal's angle comes from
// __libm_sse2_atan2, the others' from the x87's FPATAN, each rounded to a float; the double atan2
// stands in for both (CRuntime/Libm.h)
u16 angleKey(Vec3 n, Vec3 t, Vec3 b) {
    const f32 y = (b.x * n.x + b.y * n.y) + b.z * n.z;
    const f32 x = (t.x * n.x + t.y * n.y) + t.z * n.z;
    const f32 angle = f32(LyN::CRuntime::libm_sse2_atan2(f64(y), f64(x)));

    return u16(truncate((angle + 3.1415927f) * 10430.219f));
}

void sortByAngle(std::vector<Vec3>& fan, Vec3 t, Vec3 b) {
    // 0x8FAC00 (through 0x8FADC0, which always picks it): a bubble sort on the keys, stopping on a
    // pass without a swap
    const u32 n = u32(fan.size());
    if (n - 1 == 0) return;
    for (u32 pass = 0;;) {
        u16 previous = angleKey(fan[0], t, b);
        if (n - pass <= 1) return;
        bool swapped = false;
        for (u32 i = 1; i < n - pass; i++) {
            const u16 key = angleKey(fan[i], t, b);
            if (key < previous) {
                std::swap(fan[i - 1], fan[i]);
                swapped = true;
            } else {
                previous = key;
            }
        }

        if (!swapped) return;
        pass++;
        if (pass >= n - 1) return;
    }
}

bool cornerVertex(std::vector<Vec3> fan) {
    // 0x8F9B20 up to the rasterisation: a vertex in at least three triangles, its normals' average
    // the fan's axis, a tangent across it (the axis × the world axis it leans on least), the fan
    // sorted round the axis and consecutive normals within 1e−6 per component merged; at least
    // three distinct normals left make it a support candidate
    const u32 n = u32(fan.size());
    if (n == 0) return false;
    f32 sx = 0.0f, sy = 0.0f, sz = 0.0f;
    for (const Vec3& v : fan) {
        sx = sx + v.x;
        sy = sy + v.y;
        sz = sz + v.z;
    }

    if (n < 3) return false;
    const f32 invCount = 1.0f / f32(f64(n));
    Vec3 a{invCount * sx, invCount * sy, invCount * sz};
    const f32 inv = 1.0f / std::sqrt((a.y * a.y + a.x * a.x) + a.z * a.z);

    a = {a.x * inv, a.y * inv, a.z * inv};
    const f32 ax = std::fabs(a.x), ay = std::fabs(a.y), az = std::fabs(a.z);
    Vec3 t;
    if (!(ax >= ay) || !(ax >= az)) {
        if (!(ay >= az) || !(ay >= ax))
            t = {a.y * 0.0f - a.z * 0.0f, a.z - a.x * 0.0f, a.x * 0.0f - a.y};  // a × X
        else
            t = {a.y - a.z * 0.0f, a.z * 0.0f - a.x, a.x * 0.0f - a.y * 0.0f};  // a × Z
    } else {
        t = {a.y * 0.0f - a.z, a.z * 0.0f - a.x * 0.0f, a.x - a.y * 0.0f};  // a × Y
    }

    const f32 it = 1.0f / std::sqrt((t.x * t.x + t.y * t.y) + t.z * t.z);
    t = {t.x * it, t.y * it, t.z * it};
    Vec3 b = LyN::MotionLibrary::cross(a, t);
    const f32 ib = 1.0f / std::sqrt((b.y * b.y + b.x * b.x) + b.z * b.z);
    b = {b.x * ib, b.y * ib, b.z * ib};
    sortByAngle(fan, t, b);
    u32 m = n;
    for (u32 i = 0; i < m - 1; i++) {
        const Vec3 p = fan[i], q = fan[i + 1];
        if (std::fabs(p.x - q.x) <= 1e-6f && std::fabs(p.y - q.y) <= 1e-6f && std::fabs(p.z - q.z) <= 1e-6f) {
            fan.erase(fan.begin() + (i + 1));
            m--;
            i--;
        }
    }

    return m >= 3;
}

}  // namespace

void SupportMap::build(const Vec3* p, u16 count, const HullTriangle* triangles, u32 triangleCount, Vec3 average) {
    // 0x8FA840(1): the grid (+0xC0 ...), the outward normals (0x8F8A30), each vertex's triangles
    // (0x8F9FD0: a list per vertex, the latest triangle first), then each vertex's fan rasterised
    // into the cells (0x8F88E0 -> 0x8F9B20 -> 0x8F95B0) and the cells' lists compacted
    // (0x8FA0A0). With one cell every index clamps to it, so a candidate vertex (cornerVertex)
    // joins that cell's list (at its head, 0x8F7E10 / 0x8F7E60), whatever its normals; finer
    // grids, which nothing builds, aren't transcribed.
    resolution = 1;
    last = resolution - 1;
    half = f32(f64(resolution)) * 0.5f;
    const std::vector<Vec3> normals = outwardNormals(p, triangles, triangleCount, average);
    std::vector<std::vector<u32>> around(count);
    for (u32 i = 0; i < triangleCount; i++)
        for (u32 k = 0; k < 3; k++) around[triangles[i].v[k]].push_back(i);
    std::vector<u32> cell;  // newest first
    for (u32 v = 0; v < count; v++) {
        std::vector<Vec3> fan;
        for (auto it = around[v].rbegin(); it != around[v].rend(); ++it) fan.push_back(normals[*it]);
        if (cornerVertex(std::move(fan))) cell.insert(cell.begin(), v);
    }

    // 0x8FA0A0: a list of one is stored in the cell itself, longer ones in `lists`
    cells.assign(1, 0);
    lists.clear();
    if (cell.size() == 1) {
        cells[0] = cell[0] * 2;
    } else if (cell.size() > 1) {
        cells[0] = 1;
        for (u32 i = 0; i < cell.size(); i++) lists.push_back(cell[i] * 2 | (i + 1 == cell.size() ? 1u : 0u));
    }
}

u32 SupportMap::support(const Vec3* p, u32 count, Vec3 d) const {
    // 0x8F6720
    if (cells.empty()) {
        f32 best = -3.4028235e38f;
        u32 index = 0;
        for (u32 i = 0; i < count; i++) {
            const f32 s = (p[i].y * d.y + p[i].x * d.x) + p[i].z * d.z;
            if (s > best) {
                best = s;
                index = i;
            }
        }

        return index;
    }

    const f32 k = (1.0f / std::sqrt((d.x * d.x + d.y * d.y) + d.z * d.z)) * half;
    auto clampIndex = [this](f32 v) {
        i32 i = truncate(v);
        if (!(i > 0)) i = 0;
        return i < last ? i : last;
    };

    const i32 ix = clampIndex(half + d.x * k), iy = clampIndex(half + d.y * k), iz = clampIndex(half + d.z * k);
    const u32 cell = cells[u32((iz * resolution + iy) * resolution + ix)];
    if (!(cell & 1)) return cell >> 1;
    const u32* e = &lists[cell >> 1];
    u32 index = *e >> 1;
    f32 best = (p[index].y * d.y + p[index].x * d.x) + p[index].z * d.z;
    while (!(*e & 1)) {
        e++;
        const u32 v = *e >> 1;
        const f32 s = (p[v].y * d.y + d.x * p[v].x) + p[v].z * d.z;
        if (s > best) {
            best = s;
            index = v;
        }
    }

    return index;
}

}  // namespace LyN::MotionLibrary
