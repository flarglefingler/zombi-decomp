#include "FIRe/Tessellator.h"

#include <array>
#include <map>

#include "FIRe/Swf/SwfShape.h"
#include "FIRe/Tessellation/mesh.h"
#include "FIRe/Tessellation/scale.h"
#include "FIRe/Tessellation/ShapePaths.h"
#include "FIRe/Tessellation/Stroke.h"
#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"

namespace LyN::FIRe {

namespace {

// a mesh's batches with the style id they belong to, to put the strokes among the fills
struct IdBatch {
    u32 id = 0;
    ShapeMesh::Batch batch;
};

// The most strokes (one per matrix) a shape keeps
constexpr size_t kMaxStrokeSets = 64;

}  // namespace

struct ShapeMeshes::Impl {
    const Shape& shape;
    Tessellation::ShapePaths paths;  // 0xB3E990: read once
    bool started = false;    // a mesh exists (the list +0x20)
    i32 cachedScale = 0;     // +0x34
    struct FillMesh {
        std::vector<IdBatch> batches;
        f32 toTwips = 1.0f;
    };

    std::unordered_map<int, FillMesh> fills;  // by exponent
    std::map<std::array<i32, 4>, std::vector<IdBatch>> strokes;  // by the matrix
    std::map<std::array<i32, 5>, ShapeMesh> composites;          // by the exponent and the matrix
    bool hasLines = false;

    explicit Impl(const Shape& s) : shape(s), paths(Tessellation::buildShapePaths(s)) {
        for (size_t i = 0; i < paths.records.size(); i++)
            if (paths.styles[i].line && !paths.records[i].paths.empty()) hasLines = true;
    }

    // 0xB3D1B0 -> 0xB3CDB0: the fills' meshes at a scale
    FillMesh buildFills(i32 scale) const {
        FillMesh mesh;
        const std::vector<std::vector<f32>> verts = Tessellation::tessellateFills(paths.records, u32(scale));
        for (size_t i = 0; i < verts.size(); i++) {
            if (verts[i].empty() || paths.styles[i].line) continue;
            IdBatch b;
            b.id = u32(i);
            b.batch.style = paths.styles[i].index;
            b.batch.xy = verts[i];
            mesh.batches.push_back(std::move(b));
        }

        mesh.toTwips = f32(i32(Tessellation::inverseScale(scale))) * 1.5258789e-05f;
        return mesh;
    }

    // 0xB3D270: the strokes' meshes for a matrix, an outline swept with the winding rule
    std::vector<IdBatch> buildStrokes(const i32 matrix[4]) const {
        std::vector<IdBatch> out;
        for (size_t i = 0; i < paths.records.size(); i++) {
            if (!paths.styles[i].line || paths.records[i].paths.empty()) continue;
            Tessellation::Arena arena;
            Tessellation::EdgeNode* edges =
                Tessellation::strokeEdges(arena, matrix, paths.records[i], shape.lines[paths.styles[i].index].width);

            if (!edges) continue;
            Tessellation::RegionList regions;
            if (!Tessellation::sweep(arena, edges, Tessellation::kTolerance, regions)) continue;
            IdBatch b;
            b.id = u32(i);
            b.batch.line = true;
            b.batch.style = paths.styles[i].index;
            Tessellation::triangulate(regions, nullptr, b.batch.xy);
            if (!b.batch.xy.empty()) out.push_back(std::move(b));
        }

        return out;
    }
};

ShapeMeshes::ShapeMeshes(const Shape& shape) : impl_(std::make_unique<Impl>(shape)) {}
ShapeMeshes::~ShapeMeshes() = default;
ShapeMeshes::ShapeMeshes(ShapeMeshes&&) noexcept = default;

const ShapeMesh* ShapeMeshes::at(const i32 matrix[4]) {
    Impl& s = *impl_;
    const i64 det = i64(matrix[3]) * i64(matrix[0]) - i64(matrix[2]) * i64(matrix[1]);
    if (det == 0) return nullptr;

    // 0xB3CCE0
    const i32 request = i32(Tessellation::matrixScale(matrix));
    int exponent = 0;
    if (!s.started)
        s.cachedScale = request;
    else
        exponent = Tessellation::scaleExponent(request, s.cachedScale);
    auto fill = s.fills.find(exponent);
    if (fill == s.fills.end()) {
        fill = s.fills.emplace(exponent, s.buildFills(Tessellation::scaleAtExponent(s.cachedScale, exponent))).first;
        s.started = true;
    }

    const std::array<i32, 5> key = {exponent, s.hasLines ? matrix[0] : 0, s.hasLines ? matrix[1] : 0,
                                    s.hasLines ? matrix[2] : 0, s.hasLines ? matrix[3] : 0};
    auto composite = s.composites.find(key);

    if (composite != s.composites.end()) return &composite->second;
    if (s.hasLines && s.composites.size() >= kMaxStrokeSets) s.composites.clear();

    // the fills at their scale, the strokes at the matrix, by style id
    std::vector<IdBatch> lines;
    if (s.hasLines) {
        const std::array<i32, 4> m = {matrix[0], matrix[1], matrix[2], matrix[3]};
        auto it = s.strokes.find(m);
        if (it == s.strokes.end()) {
            if (s.strokes.size() >= kMaxStrokeSets) s.strokes.clear();
            it = s.strokes.emplace(m, s.buildStrokes(matrix)).first;
        }

        lines = it->second;
    }

    ShapeMesh mesh;
    mesh.toTwips = fill->second.toTwips;
    size_t f = 0, l = 0;
    const auto& fb = fill->second.batches;
    while (f < fb.size() || l < lines.size()) {
        if (l >= lines.size() || (f < fb.size() && fb[f].id < lines[l].id))
            mesh.batches.push_back(fb[f++].batch);
        else
            mesh.batches.push_back(lines[l++].batch);
    }

    return &s.composites.emplace(key, std::move(mesh)).first->second;
}

}  // namespace LyN::FIRe
