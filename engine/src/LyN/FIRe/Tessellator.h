#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"

// A shape's fills and strokes as triangle lists, one batch per style in the order FIRe draws them
// (by style id: each table's fills, then its lines): the exe's own tessellation (docs/formats/fire.md
// 8.7).
namespace LyN::FIRe {

struct Shape;

struct ShapeMesh {
    struct Batch {
        bool line = false;    // a stroke (Shape::lines) or a fill (Shape::fills)
        u32 style = 0;        // 0-based index into the shape's fills or lines
        std::vector<f32> xy;  // triangle list, x y per vertex
    };

    std::vector<Batch> batches;

    // A fill's vertices are in integer units of the mesh's scale: toTwips takes them to twips
    // (0xB3DD30: the mesh's +0x34 / 65536, 2^32 / scale). A stroke's are in the units the matrix's
    // output has, quarter pixels, with the matrix applied already: drawn with its translation alone.
    f32 toTwips = 1.0f;
};

// FIRe tessellates a shape once for the scale it is drawn at: the square root of the placement
// matrix's determinant as 16.16 (0xB53950), the first one asked for kept as the shape's own, a
// mesh made at that scale doubled or halved as far as the request needs (0xB3CCE0, 0xB539F0,
// 0xB539B0), the curves flattened to the tolerance of the device's quarter pixels and the fills
// swept over integer rows (0xB3CDB0). A stroke is made for the matrix itself (0xB3D270,
// 0xB521E0).
class ShapeMeshes {
public:
    explicit ShapeMeshes(const Shape& shape);
    ~ShapeMeshes();
    ShapeMeshes(ShapeMeshes&&) noexcept;

    // The mesh for a draw with the matrix (twips to quarter pixels, a b c d in 16.16), or null where
    // the matrix has no determinant (0xB3DAB0 draws nothing)
    const ShapeMesh* at(const i32 matrix[4]);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace LyN::FIRe
