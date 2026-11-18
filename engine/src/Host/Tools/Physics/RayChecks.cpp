// RayChecks (source): the two ray-and-reaper golden checks of zd_physics.
//   geoRayCheck (--geo-ray-check): the engine's K3D ray cast (LyN::K3D::GeometricRay) against the exe's own cast
//     (K3D_geometric::b_RayCast, 0x512940) on invented meshes, to the bit.
//   reaperCheck (--reaper-check): the mesh reaper (LyN::CollisionObject::reaperStartOnDynCol), the collision
//     mesh's edge adjacency and the sphere-triangle sweep (Wml::FindIntersection, 0xBBA750) against the exe's own.
// The cases come from tools/geo_ray_golden.py and tools/reaper_golden.py (the exe run under an x86 emulator, outside
// the repository); the headers say what each file holds. Each part keeps its own comments, addresses and markers.
// Was: geo_ray_check.cpp, reaper_check.cpp.

#include "Tools/Physics/RayChecks.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "CollisionObject/COB.h"
#include "CollisionObject/Reaper.h"
#include "K3D/Visual/GeometricRay.h"
#include "Math/Trmatrix.h"
#include "Math/Wml.h"

namespace Host::Tools {

namespace {

// The words of a golden line are hexadecimal float bits ("3F800000"), or plain decimal numbers where a count
// or an index is meant.
f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
u32 bitsOf(f32 value) { return std::bit_cast<u32>(value); }

// The words of a line, split at white space
std::vector<std::string> tokens(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    std::string word;

    while (in >> word) out.push_back(word);

    return out;
}

// Three float words at words[at .. at + 2] as a vector
Gear::Vec3 readVec(const std::vector<std::string>& words, size_t at) {
    return {asFloat(words[at]), asFloat(words[at + 1]), asFloat(words[at + 2])};
}

// --- geoRayCheck --------------------------------------------------------------------------------------------

// The most mismatching casts the check prints in full
constexpr int kMaxMismatchesShown = 12;

// The words of a cast's result that the golden file pins: position (3), normal (3), distance, element, triangle,
// the cached element and the cached triangle
constexpr int kRayResultWords = 11;

// The words of a transform matrix: the 16 floats of its m rows and of its r rows
constexpr int kMatrixWords = 16;

// The corners of a triangle, the axes of a point or a box
constexpr int kTriangleCorners = 3;
constexpr int kAxes = 3;

// One invented mesh of the geometry file, and the engine's ray caster built over it (made at its first cast)
struct Mesh {
    LyN::K3D::GeometricMesh mesh;
    std::unique_ptr<LyN::K3D::GeometricRay> ray;
};

// M id points elements kind(1 sphere, 0 box) volume(6 words: the centre, then the radius or the half extents) nodes:
// the mesh's bounding volume
void readMeshLine(const std::vector<std::string>& words, Mesh& entry, size_t& pointsExpected) {
    pointsExpected = std::stoul(words[2]);
    const bool sphere = words[4] == "1";

    entry.mesh.hasGpu = true;
    entry.mesh.gpu.boundsType = sphere ? 0 : 1;
    entry.mesh.gpu.boundsCenter = {asFloat(words[5]), asFloat(words[6]), asFloat(words[7])};

    if (sphere)
        entry.mesh.gpu.boundsRadius = asFloat(words[8]);
    else
        entry.mesh.gpu.boundsHalf = {asFloat(words[8]), asFloat(words[9]), asFloat(words[10])};
}

// P x y z ...: points of the current mesh, up to the count its M line announced
void readPointsLine(const std::vector<std::string>& words, Mesh& entry, size_t pointsExpected) {
    for (size_t i = 0; i + 2 < words.size() && entry.mesh.points.size() < pointsExpected; i += 3)
        entry.mesh.points.push_back({asFloat(words[1 + i]), asFloat(words[2 + i]), asFloat(words[3 + i])});
}

// E count then three point indices per triangle: one element of the current mesh
void readElementLine(const std::vector<std::string>& words, Mesh& entry) {
    LyN::K3D::Element element;
    const size_t triangleCount = std::stoul(words[1]);

    for (size_t i = 0; i < triangleCount; i++) {
        LyN::K3D::Triangle triangle{};

        for (int k = 0; k < kTriangleCorners; k++) triangle.point[k] = u16(std::stoul(words[2 + 3 * i + size_t(k)]));

        element.triangles.push_back(triangle);
    }

    entry.mesh.elements.push_back(std::move(element));
}

// O min(3) max(3): the octree's box
void readOctreeBoxLine(const std::vector<std::string>& words, Mesh& entry) {
    entry.mesh.octree.min = {asFloat(words[1]), asFloat(words[2]), asFloat(words[3])};
    entry.mesh.octree.max = {asFloat(words[4]), asFloat(words[5]), asFloat(words[6])};
}

// N qmin(3) qmax(3) info lists, then per list: element count triangles...: one node of the octree
void readOctreeNodeLine(const std::vector<std::string>& words, Mesh& entry) {
    LyN::K3D::Octree::Node node;

    for (int k = 0; k < kAxes; k++) node.qmin[k] = u8(std::stoul(words[1 + size_t(k)]));

    for (int k = 0; k < kAxes; k++) node.qmax[k] = u8(std::stoul(words[4 + size_t(k)]));

    node.info = u16(std::stoul(words[7]));

    const size_t listCount = std::stoul(words[8]);
    size_t at = 9;

    for (size_t l = 0; l < listCount; l++) {
        LyN::K3D::Octree::List list;
        list.element = u16(std::stoul(words[at++]));
        const size_t count = std::stoul(words[at++]);

        for (size_t k = 0; k < count; k++) list.triangles.push_back(u16(std::stoul(words[at++])));

        node.lists.push_back(std::move(list));
    }

    entry.mesh.octree.nodes.push_back(std::move(node));
}

}  // namespace

int geoRayCheck(const char* file) {
    std::ifstream in(file);

    if (!in) {
        std::fprintf(stderr, "geo-ray-check: can't open %s\n", file);
        return 1;
    }

    std::map<u32, Mesh> meshes;
    u32 current = 0;
    size_t pointsExpected = 0;
    int cases = 0;
    int hits = 0;
    int mismatches = 0;

    std::string line;

    while (std::getline(in, line)) {
        const std::vector<std::string> words = tokens(line);

        if (words.empty()) continue;

        if (words[0] == "M") {
            current = u32(std::stoul(words[1]));
            Mesh& entry = meshes[current];
            readMeshLine(words, entry, pointsExpected);
        } else if (words[0] == "P") {
            Mesh& entry = meshes[current];
            readPointsLine(words, entry, pointsExpected);
        } else if (words[0] == "E") {
            Mesh& entry = meshes[current];
            readElementLine(words, entry);
        } else if (words[0] == "O") {
            Mesh& entry = meshes[current];
            readOctreeBoxLine(words, entry);
        } else if (words[0] == "N") {
            Mesh& entry = meshes[current];
            readOctreeNodeLine(words, entry);
        } else if (words[0] == "R") {
            Mesh& entry = meshes[u32(std::stoul(words[1]))];

            if (!entry.ray) entry.ray = std::make_unique<LyN::K3D::GeometricRay>(entry.mesh);

            // R id flags cachedElement cachedTriangle | vector | origin | direction | m r t flags | result
            size_t i = 2;
            const u32 flags = u32(std::stoul(words[i++]));
            const u32 cachedElement = u32(std::stoul(words[i++]));
            const u32 cachedTriangle = u32(std::stoul(words[i++]));

            i++;  // |
            const Gear::Vec3 vector = readVec(words, i);
            i += 4;  // the three words and the "|"
            const Gear::Vec3 origin = readVec(words, i);
            i += 4;  // the three words and the "|"
            const Gear::Vec3 direction = readVec(words, i);
            i += 4;  // the three words and the "|"

            LyN::Math::TrMatrix matrix;

            for (int k = 0; k < kMatrixWords; k++) matrix.m[k] = asFloat(words[i++]);

            for (int k = 0; k < kMatrixWords; k++) matrix.r[k] = asFloat(words[i++]);

            matrix.t = {asFloat(words[i]), asFloat(words[i + 1]), asFloat(words[i + 2])};
            i += 3;
            matrix.flags = u32(std::stoul(words[i++]));

            i++;  // |
            const bool wantHit = words[i++] == "1";
            const u32 want[kRayResultWords] = {asBits(words[i]),
                                               asBits(words[i + 1]),
                                               asBits(words[i + 2]),
                                               asBits(words[i + 3]),
                                               asBits(words[i + 4]),
                                               asBits(words[i + 5]),
                                               asBits(words[i + 6]),
                                               u32(std::stoul(words[i + 7])),
                                               u32(std::stoul(words[i + 8])),
                                               u32(std::stoul(words[i + 9])),
                                               u32(std::stoul(words[i + 10]))};

            LyN::K3D::RayRecord ray = LyN::K3D::RayRecord::start(flags, vector);
            ray.cachedElement = cachedElement;
            ray.cachedTriangle = cachedTriangle;

            const bool hit = entry.ray->cast(matrix, origin, direction, ray);
            const u32 got[kRayResultWords] = {
                bitsOf(ray.position.x), bitsOf(ray.position.y), bitsOf(ray.position.z), bitsOf(ray.normal.x),
                bitsOf(ray.normal.y),   bitsOf(ray.normal.z),   bitsOf(ray.distance),   ray.element,
                ray.triangle,           ray.cachedElement,      ray.cachedTriangle};

            cases++;

            if (hit) hits++;

            bool same = hit == wantHit;

            for (int k = 0; k < kRayResultWords; k++) same = same && got[k] == want[k];

            if (!same) {
                if (mismatches++ < kMaxMismatchesShown) {
                    std::printf("MISMATCH mesh %s case %d flags %u: hit %d/%d\n", words[1].c_str(), cases, flags, hit,
                                wantHit);

                    static const char* names[kRayResultWords] = {"px",   "py",   "pz",  "nx",     "ny",    "nz",
                                                                 "dist", "elem", "tri", "cacheE", "cacheT"};

                    for (int k = 0; k < kRayResultWords; k++)
                        if (got[k] != want[k]) std::printf("  %s got %08X want %08X\n", names[k], got[k], want[k]);
                }
            }
        }
    }

    std::printf("geo ray: %d casts (%d hits), %d differ\n", cases, hits, mismatches);

    return mismatches == 0 && cases > 0 ? 0 : 1;
}

namespace {

// --- reaperCheck --------------------------------------------------------------------------------------------

// The most failures of each kind the check prints in full
constexpr size_t kMaxSweepFailuresShown = 8;
constexpr size_t kMaxWalkFailuresShown = 8;

// The 12 floats of a mesh's matrix line (three rows of four), each written to both the m and r arrays; the
// translation follows as three more words
constexpr int kReaperMatrixElements = 12;

// Wml::FindIntersection's output holds up to six points (Math/Wml.h)
constexpr int kMaxSweepPoints = 6;

// The sweep's tMax (0x7F7FFFF8, the largest float the DYN passes: LyN/Dynamics/Dyn.cpp)
constexpr f32 kSweepTimeLimit = 3.4028222e+38f;

// One invented mesh as tools/reaper_golden.py wrote it, with the exe's adjacency for it
struct ReaperMesh {
    LyN::CollisionObject::Geometry geometry;
    LyN::Math::TrMatrix matrix;
    std::vector<std::vector<LyN::CollisionObject::Geometry::Adjacent>> exeAdjacency;
    bool adjacencyChecked = false;
    u32 id = 0;
};

}  // namespace

int reaperCheck(const char* file) {
    std::ifstream in(file);

    if (!in) {
        std::fprintf(stderr, "no %s\n", file);
        return 2;
    }

    std::string line;
    ReaperMesh mesh;
    size_t sweeps = 0;
    size_t sweepHits = 0;
    size_t sweepFailures = 0;
    size_t cases = 0;
    size_t failures = 0;
    size_t meshes = 0;
    size_t adjacencyFailures = 0;
    size_t adjacencyEdges = 0;
    size_t completed = 0;

    while (std::getline(in, line)) {
        std::istringstream wordStream(line);
        std::vector<std::string> words;

        for (std::string word; wordStream >> word;) words.push_back(word);

        if (words.empty()) continue;

        if (words[0] == "mesh") {
            mesh = ReaperMesh{};
            mesh.id = u32(std::stoul(words[1]));
            meshes++;
        } else if (words[0] == "p") {
            mesh.geometry.points.push_back(readVec(words, 1));
        } else if (words[0] == "e") {
            mesh.geometry.elements.emplace_back();
            mesh.exeAdjacency.emplace_back();
        } else if (words[0] == "t") {
            LyN::CollisionObject::Geometry::Element& element = mesh.geometry.elements.back();
            element.triangles.push_back(
                {u16(std::stoul(words[1])), u16(std::stoul(words[2])), u16(std::stoul(words[3]))});
            element.normals.push_back(readVec(words, 4));

            LyN::CollisionObject::Geometry::Adjacent adjacent;

            for (int k = 0; k < kTriangleCorners; k++) {
                adjacent.tri[k] = asBits(words[7 + 2 * k]);
                adjacent.elem[k] = u16(asBits(words[8 + 2 * k]));
            }

            mesh.exeAdjacency.back().push_back(adjacent);
        } else if (words[0] == "m") {
            LyN::Math::TrMatrix matrix;

            for (int i = 0; i < kReaperMatrixElements; i++) matrix.m[i] = matrix.r[i] = asFloat(words[1 + i]);

            matrix.t = readVec(words, 13);
            mesh.matrix = matrix;

            // The adjacency, against the exe's, once per mesh
            if (!mesh.adjacencyChecked) {
                mesh.adjacencyChecked = true;
                const auto& mine = mesh.geometry.adjacency();
                bool ok = mine.size() == mesh.exeAdjacency.size();

                for (size_t e = 0; ok && e < mine.size(); e++) {
                    ok = mine[e].size() == mesh.exeAdjacency[e].size();

                    for (size_t j = 0; ok && j < mine[e].size(); j++) {
                        for (int k = 0; k < kTriangleCorners; k++) {
                            adjacencyEdges++;

                            if (mine[e][j].tri[k] != mesh.exeAdjacency[e][j].tri[k] ||
                                mine[e][j].elem[k] != mesh.exeAdjacency[e][j].elem[k]) {
                                std::printf(
                                    "  mesh %u element %zu triangle %zu edge %d: exe (%u, %u) engine (%u, %u)\n",
                                    mesh.id, e, j, k, mesh.exeAdjacency[e][j].tri[k], mesh.exeAdjacency[e][j].elem[k],
                                    mine[e][j].tri[k], mine[e][j].elem[k]);
                                ok = false;
                            }
                        }
                    }
                }

                if (!ok) adjacencyFailures++;
            }
        } else if (words[0] == "w") {
            // w a b c centre radius velocity | hit [time quantity points]: Wml::FindIntersection (0xBBA750) as the DYN calls it
            sweeps++;
            const Gear::Vec3 a = readVec(words, 1);
            const Gear::Vec3 b = readVec(words, 4);
            const Gear::Vec3 c = readVec(words, 7);
            const Gear::Vec3 centre = readVec(words, 10);
            const Gear::Vec3 velocity = readVec(words, 14);

            const LyN::Math::Wml::Triangle triangle{
                a, {b.x - a.x, b.y - a.y, b.z - a.z}, {c.x - a.x, c.y - a.y, c.z - a.z}};
            const LyN::Math::Wml::Sphere sphere{centre, asFloat(words[13])};
            f32 time = 0;
            int quantity = 0;
            Gear::Vec3 points[kMaxSweepPoints];
            const bool hit = LyN::Math::Wml::findIntersection(triangle, {0, 0, 0}, sphere, velocity, time,
                                                              kSweepTimeLimit, quantity, points);
            const bool wantHit = words[18] == "1";
            bool ok = hit == wantHit;

            if (ok && hit) {
                sweepHits++;
                const int wantQuantity = int(asBits(words[20]));
                ok = bitsOf(time) == asBits(words[19]) && quantity == wantQuantity;

                // How many of the points the golden line lists: one for the 666 and 667 codes (the sphere
                // starting embedded in the face or an edge), else the quantity clamped to 0 .. 6
                int pointCount;

                if (wantQuantity == LyN::Math::Wml::kEmbedded || wantQuantity == LyN::Math::Wml::kEdge)
                    pointCount = 1;
                else if (wantQuantity < 0)
                    pointCount = 0;
                else if (wantQuantity > kMaxSweepPoints)
                    pointCount = kMaxSweepPoints;
                else
                    pointCount = wantQuantity;

                for (int k = 0; ok && k < pointCount; k++)
                    ok = bitsOf(points[k].x) == asBits(words[21 + 3 * k]) &&
                         bitsOf(points[k].y) == asBits(words[22 + 3 * k]) &&
                         bitsOf(points[k].z) == asBits(words[23 + 3 * k]);
            }

            if (!ok) {
                sweepFailures++;

                if (sweepFailures <= kMaxSweepFailuresShown)
                    std::printf("  sweep %zu: exe hit %d, engine hit %d (time %08X vs %08X, quantity %d)\n", sweeps,
                                wantHit, hit, wantHit ? asBits(words[19]) : 0u, bitsOf(time), quantity);
            }
        } else if (words[0] == "c") {
            cases++;

            // c element triangle start(3) directionA(3) directionB(3) parameters(15) | result
            const u32 element = u32(std::stoul(words[1]));
            const u32 triangle = u32(std::stoul(words[2]));
            const Gear::Vec3 start = readVec(words, 3);
            const Gear::Vec3 directionA = readVec(words, 6);
            const Gear::Vec3 directionB = readVec(words, 9);
            size_t i = 12;
            LyN::CollisionObject::ReaperParams params;

            params.elementValue = asBits(words[i++]);
            params.elementFlag = asBits(words[i++]);
            params.wallValue = asBits(words[i++]);
            params.wallFlag = asBits(words[i++]);
            params.floorValue = asBits(words[i++]);
            params.floorFlag = asBits(words[i++]);
            params.floorCos = asFloat(words[i++]);
            params.ceilingCos = asFloat(words[i++]);
            params.creaseCos = asFloat(words[i++]);
            params.creaseFlag = asBits(words[i++]);
            params.maxDistance = asFloat(words[i++]);
            params.maxDistanceFlag = asBits(words[i++]);
            params.maxHeight = asFloat(words[i++]);
            params.maxHeightFlag = asBits(words[i++]);
            params.maxIterations = asBits(words[i++]);
            i++;  // "|"

            const u32 wantReturn = asBits(words[i++]);
            const Gear::Vec3 wantPoint = readVec(words, i);
            const Gear::Vec3 wantNormal = readVec(words, i + 3);
            const Gear::Vec3 wantNext = readVec(words, i + 6);

            i += 9;
            const u32 wantElement = asBits(words[i++]);
            const u32 wantTriangle = asBits(words[i++]);

            LyN::CollisionObject::ReaperResult result;
            const u32 ret = LyN::CollisionObject::reaperStartOnDynCol(mesh.matrix, start, directionA, directionB,
                                                                      mesh.geometry, element, triangle, params, result);

            const auto sameBits = [](Gear::Vec3 left, Gear::Vec3 right) {
                return bitsOf(left.x) == bitsOf(right.x) && bitsOf(left.y) == bitsOf(right.y) &&
                       bitsOf(left.z) == bitsOf(right.z);
            };

            const bool ok = ret == wantReturn && sameBits(result.point, wantPoint) &&
                            sameBits(result.normal, wantNormal) && sameBits(result.nextNormal, wantNext) &&
                            result.element == wantElement && result.triangle == wantTriangle;

            if (wantReturn) completed++;

            if (!ok) {
                failures++;

                if (failures <= kMaxWalkFailuresShown)
                    std::printf(
                        "  mesh %u case %zu (element %u triangle %u): exe ret %u point %g %g %g element %08X triangle %08X; engine ret %u "
                        "point %g %g %g element %08X triangle %08X\n",
                        mesh.id, cases, element, triangle, wantReturn, wantPoint.x, wantPoint.y, wantPoint.z,
                        wantElement, wantTriangle, ret, result.point.x, result.point.y, result.point.z, result.element,
                        result.triangle);
            }
        }
    }

    std::printf("reaper: %zu meshes (%zu edges' adjacency, %zu differ), %zu walks (%zu returning 1), %zu failures\n",
                meshes, adjacencyEdges, adjacencyFailures, cases, completed, failures);
    std::printf("sweep: %zu sphere-triangle sweeps (%zu hits), %zu failures\n", sweeps, sweepHits, sweepFailures);

    return failures || adjacencyFailures || sweepFailures ? 1 : 0;
}

}  // namespace Host::Tools
