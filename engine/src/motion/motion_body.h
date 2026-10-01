#pragma once

#include "core/math.h"
#include "motion/file.h"

// A .mtn body at run time (0x73C050, vtable 0xCA2E84 and its type's: static 0xCA2EA0, dynamic
// 0xCA2EBC, the zones 0xCA2ED8 / 0xCA2EF4 / 0xCA2F10; docs/formats/motion.md 1c, 4.3): its data,
// its modifier, its body wrapper (+0x10), and what the engine does with it each frame: its target
// (the object or its bone), the drive toward it, the evolutions.
namespace mot {
class ShapeMesh;
}

namespace motion {

class Modifier;
class PhysicsBody;
class PhysicsEntity;
struct MeshGeometry;

class MotionBody {
public:
    MotionBody(Modifier& owner, const Body& data, u32 index) : owner_(owner), data_(data), index_(index) {}
    MotionBody(const MotionBody&) = delete;
    MotionBody& operator=(const MotionBody&) = delete;

    const Body& data() const { return data_; }
    u32 index() const { return index_; }
    Modifier& owner() const { return owner_; }
    PhysicsBody* wrapper() const { return wrapper_; }  // +0x10

    // vt+0xC: the library body of its type (static 0x73EAB0, dynamic 0x73E5C0, floating zone
    // 0x73E630, repulsive zone 0x73E8C0, door zone 0x73E4E0) and its wrapper in the entity, bound
    // (0x741160), its shapes made and its properties applied (0x73E0F0)
    void create(PhysicsEntity& entity);
    // 0x73F200: the matrix it follows: linked 0 its object's, linked 1 its bone's in the world
    // (0x637A70: skeleton[bone] × object); without a skeleton or an unknown channel the identity;
    // then orthonormalised (0xB6B760)
    core::Mat4 target() const;
    // 0x740350: placed on its target (vt+0x78); a body that isn't static has its velocities zeroed
    void resetToTarget();
    // 0x741220: the frame's drive (the pre-frame list, with the frame dt). [I] A body in move mode 1
    // (keyframed) is placed on its target (vt+0x78) instead of driven toward it by velocity
    // (0x7267B0), and mode 2's motor targets (0x7264D0) aren't set: the engine's ragdoll's package
    // (docs/deviations.md T50)
    void prePhysics(f32 dt);

    // +0x48: the evolution's type (−1 none, 0 a pose blend, 1 a motor evolution)
    i32 evolutionType = -1;

private:
    void applyProperties();  // 0x73E0F0
    void createShapes();     // each shape's vt+8 (0x7A75D0, 0x7A71F0, 0x7A72A0, 0x7A7430, 0x7A7360)
    void setTriangleMaterials(mot::ShapeMesh& mesh, const MeshGeometry& geometry);  // 0x7A7A10

    Modifier& owner_;   // +0x14
    const Body& data_;
    u32 index_;
    PhysicsBody* wrapper_ = nullptr;
};

}  // namespace motion
