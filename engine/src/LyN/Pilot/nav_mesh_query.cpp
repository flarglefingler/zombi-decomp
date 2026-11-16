// Pilot::NavMesh's box query (vt+0x8C, 0x42DB60, the box shape the segment links ask for): the
// triangles of the mesh that meet an oriented box and that the request's area bytes let through.
// docs/formats/nav.md 3.7.
#include <algorithm>
#include <cmath>

#include "Pilot/EdgeLinkGeometry.h"
#include "Pilot/NavMesh.h"

namespace LyN::Pilot {

namespace {

f32 lane(const Vec4& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

// The box's axis-aligned bounds: the sum of its half extents' projections on each world axis
void boxBounds(const BoxQuery& q, Vec4* lo, Vec4* hi) {
    f32 mn[3], mx[3];
    for (int i = 0; i < 3; i++) {
        const f32 ext = std::fabs(lane(q.axis[0], i)) * q.half.x + std::fabs(lane(q.axis[1], i)) * q.half.y +
                        std::fabs(lane(q.axis[2], i)) * q.half.z;
        mn[i] = lane(q.centre, i) - ext;
        mx[i] = lane(q.centre, i) + ext;
    }

    *lo = {mn[0], mn[1], mn[2], 0};
    *hi = {mx[0], mx[1], mx[2], 0};
}

}  // namespace

bool NavMesh::meetsBox(const BoxQuery& q) const {
    // 0x424340: the mesh's kind shares a bit with the request's surface, its layer is the
    // request's, and the box's bounds meet the mesh's
    if (!(u32(kind_) & q.surface) || layer_ != q.layer) return false;
    Vec4 lo, hi;
    boxBounds(q, &lo, &hi);
    const auto [mlo, mhi] = worldBounds();

    return !(hi.x < mlo.x || lo.x > mhi.x || hi.y < mlo.y || lo.y > mhi.y || hi.z < mlo.z || lo.z > mhi.z);
}

void NavMesh::queryBox(const BoxQuery& q, std::vector<u32>* hits) const {
    // 0x42DB60. The triangles: not impassable (flag 8); an area-tested one (flag 0x10) whose area
    // type is within the patch type; its mask byte sharing a bit with the request's
    Vec4 lo, hi;
    boxBounds(q, &lo, &hi);
    for (u32 i = 0; i < triangles_.size(); i++) {
        const Triangle& t = triangles_[i];
        if (t.flags & 8) continue;
        if ((t.flags & 0x10) && u8(~q.patchType & (t.areaType ^ q.patchType))) continue;
        if (!(t.mask & q.areaMask)) continue;
        const Vec4& a = vertices_[t.v[0]].pos;
        const Vec4& b = vertices_[t.v[1]].pos;
        const Vec4& c = vertices_[t.v[2]].pos;
        Vec4 va = a, vb = b, vc = c;

        if (isMoving()) {  // [I] the exe moves the box into the mesh's frame instead
            va = toWorld(a);
            vb = toWorld(b);
            vc = toWorld(c);
        }

        // the triangle's bounds against the box's, then the box test
        const f32 minX = std::min({va.x, vb.x, vc.x}), maxX = std::max({va.x, vb.x, vc.x});
        const f32 minY = std::min({va.y, vb.y, vc.y}), maxY = std::max({va.y, vb.y, vc.y});
        const f32 minZ = std::min({va.z, vb.z, vc.z}), maxZ = std::max({va.z, vb.z, vc.z});

        if (maxX < lo.x || minX > hi.x || maxY < lo.y || minY > hi.y || maxZ < lo.z || minZ > hi.z) continue;
        if (boxMeetsTriangle(q, va, vb, vc)) hits->push_back((u32(index_) << 16) | i);
    }
}

}  // namespace LyN::Pilot
