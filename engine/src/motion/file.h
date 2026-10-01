#pragma once

#include <vector>

#include "core/math.h"
#include "res/resource.h"

// MOTION, the rigid-body engine: its modifier file (.mtn, tag MOTI version 56, object reference
// role 68; loader 0x7C8320; docs/formats/motion.md 1). The engine doesn't simulate MOTION yet; the
// file is read up to its bodies and their shapes, which the rays' surface stand-in uses
// (motion/world.h).
namespace motion {

constexpr u32 kComponent = 0x44;  // role 68

// A shape (0x7A7BE0; its type data, vt+0x10: 0x7A7FC0, 0x7A7E50, 0x7A7EB0, 0x7A7F20).
struct Shape {
    enum Type : u32 { Sphere = 0, Box = 1, Capsule = 2, Mesh = 3, Hull = 4 };
    u32 type = 0;             // u32ShapeType
    u32 gameMaterialId = 0;   // +0x10 (in the .gml; −1 none)
    u32 soundMaterialId = 0;  // +0x14
    f32 radius = 0;           // sphere (+0x90), capsule (+0x94)
    f32 halfLength = 0;       // capsule (+0x90)
    core::Vec3 halfExtents;   // box (+0x90)
    u32 geoKey = 0;           // mesh, hull: the .geo (zd_VISU_LoadCallback into +0x90)
    u32 flags = 0;            // m_flags (+0x88): 0x8 rules and 0x10 query flags from the group table
    u32 editorFlags = 0;      // +0x8C
    u32 collisionGroup = 0;   // +0x68 (0..19)
    u64 collisionRules = 0;   // +0x70
    u32 localGroup = 0;       // +0x78
    u32 localRules = 0;       // +0x7C
    u64 queryFlags = 0;       // +0x80, as stored
    // m_transformInBody (+0x1C): the shape in its body, rows X, Y, Z, T as stored
    f32 transformInBody[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    core::Mat4 transform() const;  // the same as a matrix (columns the axes)
};

// A body (0x73F990, then its type's tail, vt+0x14).
struct Body {
    u32 type = 0;  // 0 static, 1 / 2 dynamic, 3 floating zone, 4 repulsive zone, 5 door zone
    u32 linkedEntityType = 0;  // m_linkedEntityType: 1 a ragdoll's bone body (docs/formats/motion.md 4)
    u32 boneChannel = 0;       // m_boneChannel: that bone's name hash (the skeleton's channel id)
    u32 flags = 0;  // m_flags (+0xD8)
    std::vector<Shape> shapes;
};

struct File {
    u32 gmlKey = 0;  // +0x44: the game materials (.gml)
    u32 matKey = 0;  // +0x48: the .mat whose materials a mesh shape's elements pick (0x645540)
    std::vector<Body> bodies;
};

// Reads the header, the keys and the bodies (the constraints and effectors after them aren't
// read). Throws core::LoadError.
File parseFile(const res::Resource& resource);

}  // namespace motion
