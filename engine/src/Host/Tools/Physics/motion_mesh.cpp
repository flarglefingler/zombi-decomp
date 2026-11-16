#include "Tools/Physics/motion_mesh.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/overlap_mesh_box.h"
#include "MotionLibrary/Collision/overlap_mesh_sphere.h"
#include "MotionLibrary/Collision/overlap_tests.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/Shapes/mesh_data.h"
#include "MotionLibrary/Shapes/MeshTree.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace Host::Tools {

namespace {

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }

LyN::MotionLibrary::Frame readFrame(const std::vector<std::string>& t, size_t at) {
    auto row = [&](size_t i) {
        return LyN::MotionLibrary::V4{asFloat(t[at + i]), asFloat(t[at + i + 1]), asFloat(t[at + i + 2]),
                                      asFloat(t[at + i + 3])};
    };

    LyN::MotionLibrary::Frame f;
    f.r0 = row(0), f.r1 = row(4), f.r2 = row(8), f.t = row(12);
    return f;
}

// The group (low, high words) and the rules (low, high) at t[at .. at + 3]
void readGroups(const std::vector<std::string>& t, size_t at, LyN::MotionLibrary::Material& m) {
    m.group = u64(asBits(t[at])) | u64(asBits(t[at + 1])) << 32;
    m.rules = u64(asBits(t[at + 2])) | u64(asBits(t[at + 3])) << 32;
}

struct Mesh {
    std::shared_ptr<LyN::MotionLibrary::MeshData> data;
    std::vector<std::unique_ptr<LyN::MotionLibrary::Material>> materials;
    std::unique_ptr<LyN::MotionLibrary::ShapeMesh> shape;
};

// A line's groups of words, split at its "|" separators
std::vector<std::vector<std::string>> groups(const std::string& line) {
    std::vector<std::vector<std::string>> out(1);
    std::istringstream words(line);
    for (std::string w; words >> w;) {
        if (w == "|")
            out.emplace_back();
        else
            out.back().push_back(w);
    }

    return out;
}

// M <id> <points> <triangles> <kept> <scale x y z> <materials> | <the materials, 5 words each: queries' flags,
// group, rules> | <point words> | <indices> | <picks>
bool readMesh(const std::vector<std::vector<std::string>>& g, Mesh& m, u32& id, u32& keptExpected) {
    const auto& h = g[0];
    if (h.size() != 9 || g.size() != 5) return false;
    id = u32(std::stoul(h[1]));
    const size_t np = std::stoul(h[2]), nt = std::stoul(h[3]);
    keptExpected = u32(std::stoul(h[4]));
    std::vector<Gear::Vec3> points(np);
    for (size_t i = 0; i < np; i++)
        points[i] = {asFloat(g[2][i * 3]), asFloat(g[2][i * 3 + 1]), asFloat(g[2][i * 3 + 2])};
    std::vector<u16> indices(nt * 3);
    for (size_t i = 0; i < nt * 3; i++) indices[i] = u16(std::stoul(g[3][i]));
    m.data = std::make_shared<LyN::MotionLibrary::MeshData>(std::move(points), indices);
    m.shape = std::make_unique<LyN::MotionLibrary::ShapeMesh>(m.data);
    m.shape->scale = {asFloat(h[5]), asFloat(h[6]), asFloat(h[7])};
    if (!g[1].empty() && g[1][0] != "-") {
        for (size_t i = 0; i + 4 < g[1].size(); i += 5) {
            m.materials.push_back(std::make_unique<LyN::MotionLibrary::Material>());
            m.materials.back()->queriesFlags = asBits(g[1][i]);
            readGroups(g[1], i + 1, *m.materials.back());
            m.shape->triangleMaterials.push_back(m.materials.back().get());
        }

        for (const auto& w : g[4]) m.shape->triangleMaterial.push_back(u8(std::stoul(w)));
    }

    return true;
}

}  // namespace

int motionMeshCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "motion mesh: cannot read %s\n", path);
        return 2;
    }

    std::map<u32, Mesh> meshes;
    std::string line;
    int lineNo = 0, failures = 0;
    int meshesRead = 0, keptDiffer = 0, spheres = 0, sphereHits = 0, boxes = 0, boxHits = 0;
    int trees = 0, treesDiffer = 0, queries = 0, queriesDiffer = 0, segments = 0, segmentsDiffer = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        if (line.empty()) continue;
        const auto g = groups(line);
        const std::string& kind = g[0][0];
        if (kind == "M") {
            Mesh m;
            u32 id = 0, kept = 0;
            if (!readMesh(g, m, id, kept)) {
                std::fprintf(stderr, "motion mesh: bad mesh line %d\n", lineNo);
                return 2;
            }

            if (m.data->triangles().size() != kept && ++keptDiffer <= 10)
                std::fprintf(stderr, "mesh %u: the exe kept %u triangles, the engine %zu\n", id, kept,
                             m.data->triangles().size());
            meshes[id] = std::move(m);
            ++meshesRead;
        } else if (kind == "S" || kind == "B") {
            // S <id> <frame A> | <frame B> | <radius> <any> <all> <its group, rules: 4 words> | <q8> <q4>
            // B <id> <frame A> | <frame B> | <half x y z> <any> <all> <its group, rules> | <q8> <q4>
            // q8: the pair's vt+8 (the query's overlap), q4 its vt+4 (the zones')
            const bool sphereLine = kind == "S";
            const size_t shapeWords = sphereLine ? 1 : 3;
            auto it = meshes.find(u32(std::stoul(g[0][1])));

            if (it == meshes.end() || g.size() != 4 || g[0].size() != 18 || g[1].size() != 16 ||
                g[2].size() != shapeWords + 6 || g[3].size() != 2) {
                std::fprintf(stderr, "motion mesh: bad %s line %d\n", sphereLine ? "sphere" : "box", lineNo);
                return 2;
            }

            LyN::MotionLibrary::Material material;
            readGroups(g[2], shapeWords + 2, material);
            std::unique_ptr<LyN::MotionLibrary::Shape> shape;
            if (sphereLine)
                shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(g[2][0]));
            else
                shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(
                    Gear::Vec3{asFloat(g[2][0]), asFloat(g[2][1]), asFloat(g[2][2])});
            shape->material = &material;
            LyN::MotionLibrary::CollisionPair pair;
            pair.frameA = readFrame(g[0], 2);
            pair.frameB = readFrame(g[1], 0);
            pair.shapeA = it->second.shape.get();
            pair.shapeB = shape.get();
            const auto filter =
                LyN::MotionLibrary::MeshOverlapFilter::query(asBits(g[2][shapeWords]), asBits(g[2][shapeWords + 1]));
            const bool query = sphereLine ? LyN::MotionLibrary::overlapMeshSphere(pair, filter)
                                          : LyN::MotionLibrary::overlapMeshBox(pair, filter);
            const bool zone = LyN::MotionLibrary::overlapShapes(pair);
            const bool expectedQuery = g[3][0] == "1", expectedZone = g[3][1] == "1";

            if (sphereLine) {
                ++spheres;
                sphereHits += expectedQuery;
            } else {
                ++boxes;
                boxHits += expectedQuery;
            }

            if ((query != expectedQuery || zone != expectedZone) && ++failures <= 10)
                std::fprintf(stderr, "mesh %s, line %d: exe vt+8 %d vt+4 %d, engine %d %d\n",
                             sphereLine ? "sphere" : "box", lineNo, int(expectedQuery), int(expectedZone), int(query),
                             int(zone));
        } else if (kind == "R") {
            // R <id> <size 3> <minimum 3> <nodes> | <the nodes' bytes 0..6 and 8..11, 22 hex digits each>
            auto it = meshes.find(u32(std::stoul(g[0][1])));
            if (it == meshes.end() || g.size() != 2 || g[0].size() != 9) {
                std::fprintf(stderr, "motion mesh: bad tree line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = it->second.data->tree();
            ++trees;
            bool ok = tree && tree->nodes().size() == std::stoul(g[0][8]) && g[1].size() == tree->nodes().size();
            if (ok) {
                const Gear::Vec3 size = tree->size(), origin = tree->origin();
                const f32 want[6] = {asFloat(g[0][2]), asFloat(g[0][3]), asFloat(g[0][4]),
                                     asFloat(g[0][5]), asFloat(g[0][6]), asFloat(g[0][7])};
                const f32 have[6] = {size.x, size.y, size.z, origin.x, origin.y, origin.z};

                for (int k = 0; k < 6; k++) ok = ok && std::bit_cast<u32>(want[k]) == std::bit_cast<u32>(have[k]);
                for (size_t i = 0; ok && i < g[1].size(); i++) {
                    const LyN::MotionLibrary::MeshTreeNode& n = tree->nodes()[i];
                    char hex[24];
                    std::snprintf(hex, sizeof hex, "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X", n.low[0], n.low[1],
                                  n.low[2], n.flags, n.high[0], n.high[1], n.high[2], n.child[0] & 0xFF,
                                  n.child[0] >> 8, n.child[1] & 0xFF, n.child[1] >> 8);
                    if (g[1][i] != hex) {
                        ok = false;
                        if (++failures <= 10)
                            std::fprintf(stderr, "tree line %d: node %zu, exe %s engine %s\n", lineNo, i,
                                         g[1][i].c_str(), hex);
                    }
                }
            }

            if (!ok) {
                ++treesDiffer;
                if (++failures <= 10)
                    std::fprintf(stderr, "tree line %d: the tree (its bounds, its nodes) differs\n", lineNo);
            }
        } else if (kind == "Q") {
            // Q <id> <box 6 words> <limit> | <count> <triangle indices>
            auto it = meshes.find(u32(std::stoul(g[0][1])));
            if (it == meshes.end() || g.size() != 2 || g[0].size() != 9 || g[1].empty()) {
                std::fprintf(stderr, "motion mesh: bad query line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = it->second.data->tree();
            const LyN::MotionLibrary::Aabb box{{asFloat(g[0][2]), asFloat(g[0][3]), asFloat(g[0][4])},
                                               {asFloat(g[0][5]), asFloat(g[0][6]), asFloat(g[0][7])}};
            const u32 limit = u32(std::stoul(g[0][8]));
            std::vector<u16> got(limit + 1);

            got.resize(tree ? tree->query(box, limit, got.data()) : 0);
            bool ok = got.size() == std::stoul(g[1][0]) && g[1].size() == got.size() + 1;
            for (size_t i = 0; ok && i < got.size(); i++) ok = std::stoul(g[1][i + 1]) == got[i];
            ++queries;
            if (!ok) {
                ++queriesDiffer;
                if (++failures <= 10)
                    std::fprintf(stderr, "tree query, line %d: exe %s triangles, engine %zu\n", lineNo, g[1][0].c_str(),
                                 got.size());
            }
        } else if (kind == "W") {
            // W <id> <origin 3> <direction 3> <length> <extents 3> <scale 3> <limit> | <count> <triangle indices>
            auto it = meshes.find(u32(std::stoul(g[0][1])));
            if (it == meshes.end() || g.size() != 2 || g[0].size() != 16 || g[1].empty()) {
                std::fprintf(stderr, "motion mesh: bad segment line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = it->second.data->tree();
            auto v3 = [&](size_t i) {
                return Gear::Vec3{asFloat(g[0][i]), asFloat(g[0][i + 1]), asFloat(g[0][i + 2])};
            };

            const u32 limit = u32(std::stoul(g[0][15]));
            std::vector<u16> got(limit + 1);
            got.resize(tree ? tree->querySegment(v3(2), v3(5), asFloat(g[0][8]), v3(9), v3(12), limit, got.data()) : 0);
            bool ok = got.size() == std::stoul(g[1][0]) && g[1].size() == got.size() + 1;
            for (size_t i = 0; ok && i < got.size(); i++) ok = std::stoul(g[1][i + 1]) == got[i];
            ++segments;
            if (!ok) {
                ++segmentsDiffer;
                if (++failures <= 10)
                    std::fprintf(stderr, "segment query, line %d: exe %s triangles, engine %zu\n", lineNo,
                                 g[1][0].c_str(), got.size());
            }
        } else {
            std::fprintf(stderr, "motion mesh: unknown line %d\n", lineNo);
            return 2;
        }
    }

    failures += keptDiffer;
    std::printf("mesh: %d meshes (%d differ in the triangles kept), %d trees (%d differ), %d box queries (%d differ), "
                "%d segment queries (%d differ), %d sphere and %d box cases (%d and %d overlapping), %d differ%s\n",
                meshesRead, keptDiffer, trees, treesDiffer, queries, queriesDiffer, segments, segmentsDiffer, spheres,
                boxes, sphereHits, boxHits, failures, failures ? " FAIL" : " ok");

    return failures ? 1 : 0;
}

}  // namespace Host::Tools
