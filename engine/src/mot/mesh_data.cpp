#include "mot/mesh_data.h"

#include <algorithm>

namespace mot {

MeshData::MeshData(std::vector<Vec3> points, const std::vector<u16>& indices) : points_(std::move(points)) {
    for (size_t i = 0; i + 2 < indices.size(); i += 3) triangles_.push_back({indices[i], indices[i + 1], indices[i + 2]});
    // [I] The bounds the tree's build keeps (0x889880): the points' box
    if (points_.empty()) return;
    Vec3 lo = points_[0], hi = points_[0];
    for (const Vec3& p : points_) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    min_ = lo;
    size_ = hi - lo;
}

}  // namespace mot
