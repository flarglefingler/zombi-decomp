#pragma once

#include <vector>

#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

// The triangles of a mesh a cast may meet: the rays' (0x8881A0, 0x8883A0), the sweeps' (0x8C5230,
// 0x8C5D10, 0x8C3250, 0x8C3BF0, 0x8C2750, 0x8C4610) and the contact queries' (0x8C1A00, 0x8C1E70,
// 0x8C22E0), which all ask the mesh's tree (0x886F60) the same way: the segment from `origin` along
// `dir` x `length`, grown by `extents`, in the shape's scaled frame (mesh_tree.h). The tree's own order
// is the order they are tested in, which the contact queries' limit on their contacts and the
// sweeps' equal keys show.
namespace LyN::MotionLibrary {

// The first call's room is 0x80 and the second's every triangle when the first fills (0x8881A0's
// pattern): the second call gives the same list, longer, so one call for all of them
inline std::vector<u16> segmentCandidates(const ShapeMesh& m, Vec3 origin, Vec3 dir, f32 length, Vec3 extents) {
    const MeshData& data = *m.data;
    std::vector<u16> list(data.triangles().size());
    if (const MeshTree* tree = data.tree()) {
        list.resize(tree->querySegment(origin, dir, length, extents, m.scale, u32(list.size()), list.data()));
        return list;
    }

    // [I] A mesh of fewer than two triangles has no tree (the exe's build reads past its arrays for
    // one): its triangle, if it has one, is the candidate
    for (size_t i = 0; i < list.size(); i++) list[i] = u16(i);
    return list;
}

template <class Fn>
inline void sweptCandidates(const ShapeMesh& m, Vec3 c, Vec3 d, f32 length, Vec3 e, Fn&& fn) {
    for (u16 k : segmentCandidates(m, c, d, length, e)) fn(u32(k));
}

}  // namespace LyN::MotionLibrary
