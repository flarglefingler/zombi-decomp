#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "core/math.h"

namespace big {
class Library;
}
namespace k3d {
struct SceneMotionObject;
}

// [I] A stand-in for the static mesh bodies of "Physics Main World", which the capsule sweep's
// stand-in reads its collision objects' contacts' surfaces from (docs/deviations.md T16, T37 (1);
// the rays are the library's since MOTION package 7). The mesh shapes (type 3) of the level's MOTION components, in their objects'
// transforms, with the surface a hit reads (0x7347D0 -> 0x645540): the MOTION component's .mat
// (+0x48), the material of the hit triangle's .geo element (the element's u16 at +4, the triangle
// found by 0x6456A0 / 0x6457C0), its .mta's sound id (+0x20, MAT_SoundTypeIdGet); and its game
// material (vt+0x10, 0x645210 -> 0x645280): the triangle's layer-0 id in the .geo's per-triangle
// game materials (+0x8C), 0 without them. Other shapes, whose sound id and game material are their
// own (+0x14, +0x10), aren't hit here.
namespace motion {

class World {
public:
    struct Hit {
        f32 fraction = 1;       // along the segment
        core::Vec3 point;
        core::Vec3 normal;      // the triangle's, normalize((P1 − P0) × (P2 − P1)) (0x888910)
        u32 objectKey = 0;      // the body's object (body vt+4 -> the modifier's +0x20)
        u32 soundMaterial = 0;  // 0x645540
        u32 gameMaterial = 0;   // 0x645280
        const void* shape = nullptr;  // the shape hit
    };
    // The nearest triangle the segment origin → origin + delta crosses from its front (the
    // library's rays, docs/formats/motion_library.md 9.3), among the mesh shapes whose query flags
    // (motion/collision_group.h) share a bit with `mask`. [I] The stand-in's (docs/deviations.md
    // T16).
    bool rayCast(core::Vec3 origin, core::Vec3 delta, u64 mask, Hit& hit) const;
    size_t shapeCount() const { return shapes_.size(); }
    // An object's world transform (as the scene placed it)
    const core::Mat4* objectTransform(u32 objectKey) const {
        auto it = objects_.find(objectKey);
        return it != objects_.end() ? &it->second.transform : nullptr;
    }

private:
    friend World buildWorld(const big::Library&, const std::vector<k3d::SceneMotionObject>&);
    struct Element {
        u16 materialId = 0;  // +4
        std::vector<u32> triangles;  // 3 point indices each
        std::vector<u16> gameMaterials;  // per triangle, layer 0 (geo+0x8C; empty: none)
    };
    struct Mesh {  // a .geo's triangles as MOTION reads them (0x4CC020: the first index triplet)
        std::vector<core::Vec3> points;
        std::vector<Element> elements;
    };
    struct MeshShape {
        u32 objectKey = 0;
        std::shared_ptr<const Mesh> mesh;
        std::vector<core::Vec3> points;  // world space
        core::Vec3 boxMin, boxMax;
        u64 queryFlags = 0;
        std::shared_ptr<const std::vector<u32>> sounds;  // the .mat's materials' sound ids, by slot (0 empty)
    };
    struct Object {
        core::Mat4 transform;
    };
    std::vector<MeshShape> shapes_;
    std::unordered_map<u32, Object> objects_;
};

// Reads the objects' MOTION components, their bodies' mesh shapes and the materials' sound ids;
// what can't be read is logged and left out.
World buildWorld(const big::Library& library, const std::vector<k3d::SceneMotionObject>& objects);

}  // namespace motion
