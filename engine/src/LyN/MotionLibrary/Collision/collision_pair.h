#pragma once

#include "MotionLibrary/Math.h"

// Two shapes as the narrowphase hands them to a pair routine (0x88D0B0's block at [EBP−0x150],
// 0x90 bytes): each shape's frame in the world (its body's transform composed with its entry's
// local one, 0x88C690), the shapes, and two switches: the coplanar-patch filter of the mesh
// routines (+0x88, always set) and the hulls' edge-edge axes (+0x89, from either body's +0x6E
// flag 0x40).
namespace LyN::MotionLibrary {

class Shape;

struct CollisionPair {
    Frame frameA, frameB;          // +0, +0x40
    const Shape* shapeA = nullptr;  // +0x80
    const Shape* shapeB = nullptr;  // +0x84
    bool patchFilter = true;        // +0x88
    bool edgeAxes = false;          // +0x89

    // A swapped routine's view: the frames and shapes exchanged, the switches kept (0x904B00)
    CollisionPair swapped() const { return {frameB, frameA, shapeB, shapeA, patchFilter, edgeAxes}; }
};

}  // namespace LyN::MotionLibrary
