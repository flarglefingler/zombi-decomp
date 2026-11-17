#pragma once

#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/Math.h"

// A sweep against one shape, in the shape's frame (docs/formats/motion_library.md 9.3): the
// dispatch on the shape's type to its pair routine (MotionLibrary/Queries/sweep_convex.h for the convex
// shapes, MotionLibrary/Queries/sweep_mesh.cpp for a triangle mesh). The hits go into `hits` (cleared
// first); without a list it's the any-hit test. The flags' 0x4 (every triangle of a mesh,
// 0x8C3250 / 0x8C3BF0) isn't transcribed: the engine's queries leave the flags 0; library type 7
// (0x8BECF0 / 0x8C0760, 0x8C7010 ...) has no shape in the data.
namespace LyN::MotionLibrary {

class Shape;
class ShapeMesh;

// 0x8C6AF0: a sphere of `radius` at `centre` swept along the record's sphere descriptor
bool sweepSphereShape(const QueryRecord& q, const Shape& s, V4 centre, f32 radius, ShapeHits* hits);

// 0x8C6D50: a capsule (its axis' ends p0, p1 and its radius) swept along the record's capsule
// descriptor
bool sweepCapsuleShape(const QueryRecord& q, const Shape& s, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

// 0x8C5230 / 0x8C5D10: the same against a triangle mesh (its nearest triangle's hit)
bool sweepSphereMesh(const QueryRecord& q, const ShapeMesh& m, V4 centre, f32 radius, ShapeHits* hits);
bool sweepCapsuleMesh(const QueryRecord& q, const ShapeMesh& m, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

}  // namespace LyN::MotionLibrary
