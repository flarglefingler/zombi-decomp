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

#include "K3D/Visual/GeometricRay.h"
#include "Math/Trmatrix.h"
#include "CollisionObject/COB.h"
#include "CollisionObject/Reaper.h"
#include "Math/Wml.h"

// RayChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   geo_ray_check.cpp             (no class of its own)
//   reaper_check.cpp              (no class of its own)

namespace Host::Tools {

namespace {

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
u32 bitsOf(f32 v) { return std::bit_cast<u32>(v); }

std::vector<std::string> tokens(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    std::string t;
    while (in >> t) out.push_back(t);

    return out;
}

struct Mesh {
    LyN::K3D::GeometricMesh mesh;
    std::unique_ptr<LyN::K3D::GeometricRay> ray;
};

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
    int cases = 0, hits = 0, bad = 0;

    std::string line;
    while (std::getline(in, line)) {
        const std::vector<std::string> t = tokens(line);
        if (t.empty()) continue;
        if (t[0] == "M") {
            current = u32(std::stoul(t[1]));
            Mesh& m = meshes[current];
            pointsExpected = std::stoul(t[2]);
            const bool sphere = t[4] == "1";
            m.mesh.hasGpu = true;
            m.mesh.gpu.boundsType = sphere ? 0 : 1;
            m.mesh.gpu.boundsCenter = {asFloat(t[5]), asFloat(t[6]), asFloat(t[7])};
            if (sphere)
                m.mesh.gpu.boundsRadius = asFloat(t[8]);
            else
                m.mesh.gpu.boundsHalf = {asFloat(t[8]), asFloat(t[9]), asFloat(t[10])};
        } else if (t[0] == "P") {
            Mesh& m = meshes[current];
            for (size_t i = 0; i + 2 < t.size() && m.mesh.points.size() < pointsExpected; i += 3)
                m.mesh.points.push_back({asFloat(t[1 + i]), asFloat(t[2 + i]), asFloat(t[3 + i])});
        } else if (t[0] == "E") {
            Mesh& m = meshes[current];
            LyN::K3D::Element e;
            const size_t n = std::stoul(t[1]);

            for (size_t i = 0; i < n; i++) {
                LyN::K3D::Triangle tri{};
                for (int k = 0; k < 3; k++) tri.point[k] = u16(std::stoul(t[2 + 3 * i + size_t(k)]));
                e.triangles.push_back(tri);
            }

            m.mesh.elements.push_back(std::move(e));
        } else if (t[0] == "O") {
            Mesh& m = meshes[current];
            m.mesh.octree.min = {asFloat(t[1]), asFloat(t[2]), asFloat(t[3])};
            m.mesh.octree.max = {asFloat(t[4]), asFloat(t[5]), asFloat(t[6])};
        } else if (t[0] == "N") {
            Mesh& m = meshes[current];
            LyN::K3D::Octree::Node node;
            for (int k = 0; k < 3; k++) node.qmin[k] = u8(std::stoul(t[1 + size_t(k)]));
            for (int k = 0; k < 3; k++) node.qmax[k] = u8(std::stoul(t[4 + size_t(k)]));
            node.info = u16(std::stoul(t[7]));
            const size_t lists = std::stoul(t[8]);
            size_t at = 9;
            for (size_t l = 0; l < lists; l++) {
                LyN::K3D::Octree::List list;
                list.element = u16(std::stoul(t[at++]));
                const size_t count = std::stoul(t[at++]);
                for (size_t k = 0; k < count; k++) list.triangles.push_back(u16(std::stoul(t[at++])));
                node.lists.push_back(std::move(list));
            }

            m.mesh.octree.nodes.push_back(std::move(node));
        } else if (t[0] == "R") {
            Mesh& m = meshes[u32(std::stoul(t[1]))];
            if (!m.ray) m.ray = std::make_unique<LyN::K3D::GeometricRay>(m.mesh);

            // R id flags cachedElement cachedTriangle | vector | origin | direction | m r t flags | result
            size_t i = 2;
            const u32 flags = u32(std::stoul(t[i++]));
            const u32 cachedElement = u32(std::stoul(t[i++]));
            const u32 cachedTriangle = u32(std::stoul(t[i++]));

            i++;  // |
            const Gear::Vec3 vector{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])};
            i += 4;
            const Gear::Vec3 origin{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])};
            i += 4;
            const Gear::Vec3 direction{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])};
            i += 4;
            LyN::Math::TrMatrix matrix;
            for (int k = 0; k < 16; k++) matrix.m[k] = asFloat(t[i++]);
            for (int k = 0; k < 16; k++) matrix.r[k] = asFloat(t[i++]);
            matrix.t = {asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])};
            i += 3;
            matrix.flags = u32(std::stoul(t[i++]));

            i++;  // |
            const bool wantHit = t[i++] == "1";
            const u32 want[11] = {asBits(t[i]),
                                  asBits(t[i + 1]),
                                  asBits(t[i + 2]),
                                  asBits(t[i + 3]),
                                  asBits(t[i + 4]),
                                  asBits(t[i + 5]),
                                  asBits(t[i + 6]),
                                  u32(std::stoul(t[i + 7])),
                                  u32(std::stoul(t[i + 8])),
                                  u32(std::stoul(t[i + 9])),
                                  u32(std::stoul(t[i + 10]))};

            LyN::K3D::RayRecord ray = LyN::K3D::RayRecord::start(flags, vector);
            ray.cachedElement = cachedElement;
            ray.cachedTriangle = cachedTriangle;
            const bool hit = m.ray->cast(matrix, origin, direction, ray);
            const u32 got[11] = {
                bitsOf(ray.position.x), bitsOf(ray.position.y), bitsOf(ray.position.z), bitsOf(ray.normal.x),
                bitsOf(ray.normal.y),   bitsOf(ray.normal.z),   bitsOf(ray.distance),   ray.element,
                ray.triangle,           ray.cachedElement,      ray.cachedTriangle};
            cases++;
            if (hit) hits++;
            bool same = hit == wantHit;
            for (int k = 0; k < 11; k++) same = same && got[k] == want[k];
            if (!same) {
                if (bad++ < 12) {
                    std::printf("MISMATCH mesh %s case %d flags %u: hit %d/%d\n", t[1].c_str(), cases, flags, hit,
                                wantHit);
                    static const char* names[11] = {"px",   "py",   "pz",  "nx",     "ny",    "nz",
                                                    "dist", "elem", "tri", "cacheE", "cacheT"};
                    for (int k = 0; k < 11; k++)
                        if (got[k] != want[k]) std::printf("  %s got %08X want %08X\n", names[k], got[k], want[k]);
                }
            }
        }
    }

    std::printf("geo ray: %d casts (%d hits), %d differ\n", cases, hits, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

namespace {

u32 bits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
Gear::Vec3 readVec(const std::vector<std::string>& t, size_t at) {
    return {asFloat(t[at]), asFloat(t[at + 1]), asFloat(t[at + 2])};
}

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
    size_t sweeps = 0, sweepHits = 0, sweepFailures = 0;
    size_t cases = 0, failures = 0, meshes = 0, adjacencyFailures = 0, adjacencyEdges = 0, completed = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::vector<std::string> t;
        for (std::string w; words >> w;) t.push_back(w);
        if (t.empty()) continue;
        if (t[0] == "mesh") {
            mesh = ReaperMesh{};
            mesh.id = u32(std::stoul(t[1]));
            meshes++;
        } else if (t[0] == "p") {
            mesh.geometry.points.push_back(readVec(t, 1));
        } else if (t[0] == "e") {
            mesh.geometry.elements.emplace_back();
            mesh.exeAdjacency.emplace_back();
        } else if (t[0] == "t") {
            LyN::CollisionObject::Geometry::Element& e = mesh.geometry.elements.back();
            e.triangles.push_back({u16(std::stoul(t[1])), u16(std::stoul(t[2])), u16(std::stoul(t[3]))});
            e.normals.push_back(readVec(t, 4));
            LyN::CollisionObject::Geometry::Adjacent a;
            for (int k = 0; k < 3; k++) {
                a.tri[k] = bits(t[7 + 2 * k]);
                a.elem[k] = u16(bits(t[8 + 2 * k]));
            }

            mesh.exeAdjacency.back().push_back(a);
        } else if (t[0] == "m") {
            LyN::Math::TrMatrix m;
            for (int i = 0; i < 12; i++) m.m[i] = m.r[i] = asFloat(t[1 + i]);
            m.t = readVec(t, 13);
            mesh.matrix = m;

            // The adjacency, against the exe's, once per mesh
            if (!mesh.adjacencyChecked) {
                mesh.adjacencyChecked = true;
                const auto& mine = mesh.geometry.adjacency();
                bool ok = mine.size() == mesh.exeAdjacency.size();
                for (size_t e = 0; ok && e < mine.size(); e++) {
                    ok = mine[e].size() == mesh.exeAdjacency[e].size();
                    for (size_t j = 0; ok && j < mine[e].size(); j++) {
                        for (int k = 0; k < 3; k++) {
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
        } else if (t[0] == "w") {
            // w a b c centre radius velocity | hit [time quantity points]: Wml::FindIntersection (0xBBA750) as the DYN calls it
            sweeps++;
            const Gear::Vec3 a = readVec(t, 1), b = readVec(t, 4), c = readVec(t, 7), centre = readVec(t, 10),
                             velocity = readVec(t, 14);
            const LyN::Math::Wml::Triangle triangle{
                a, {b.x - a.x, b.y - a.y, b.z - a.z}, {c.x - a.x, c.y - a.y, c.z - a.z}};
            const LyN::Math::Wml::Sphere sphere{centre, asFloat(t[13])};
            f32 time = 0;
            int quantity = 0;
            Gear::Vec3 points[6];
            const bool hit = LyN::Math::Wml::findIntersection(triangle, {0, 0, 0}, sphere, velocity, time,
                                                              3.4028222e+38f, quantity, points);
            const bool wantHit = t[18] == "1";
            bool ok = hit == wantHit;

            if (ok && hit) {
                sweepHits++;
                const int wantQuantity = int(bits(t[20]));
                ok = bitsOf(time) == bits(t[19]) && quantity == wantQuantity;
                const int n = wantQuantity == 666 || wantQuantity == 667 ? 1
                              : wantQuantity < 0                         ? 0
                              : wantQuantity > 6                         ? 6
                                                                         : wantQuantity;

                for (int k = 0; ok && k < n; k++)
                    ok = bitsOf(points[k].x) == bits(t[21 + 3 * k]) && bitsOf(points[k].y) == bits(t[22 + 3 * k]) &&
                         bitsOf(points[k].z) == bits(t[23 + 3 * k]);
            }

            if (!ok) {
                sweepFailures++;
                if (sweepFailures <= 8)
                    std::printf("  sweep %zu: exe hit %d, engine hit %d (time %08X vs %08X, quantity %d)\n", sweeps,
                                wantHit, hit, wantHit ? bits(t[19]) : 0u, bitsOf(time), quantity);
            }
        } else if (t[0] == "c") {
            cases++;
            const u32 element = u32(std::stoul(t[1])), triangle = u32(std::stoul(t[2]));
            const Gear::Vec3 start = readVec(t, 3), dirA = readVec(t, 6), dirB = readVec(t, 9);
            size_t i = 12;
            LyN::CollisionObject::ReaperParams p;

            p.elementValue = bits(t[i++]);
            p.elementFlag = bits(t[i++]);
            p.wallValue = bits(t[i++]);
            p.wallFlag = bits(t[i++]);
            p.floorValue = bits(t[i++]);
            p.floorFlag = bits(t[i++]);
            p.floorCos = asFloat(t[i++]);
            p.ceilingCos = asFloat(t[i++]);
            p.creaseCos = asFloat(t[i++]);
            p.creaseFlag = bits(t[i++]);
            p.maxDistance = asFloat(t[i++]);
            p.maxDistanceFlag = bits(t[i++]);
            p.maxHeight = asFloat(t[i++]);
            p.maxHeightFlag = bits(t[i++]);
            p.maxIterations = bits(t[i++]);
            i++;  // "|"
            const u32 wantRet = bits(t[i++]);
            const Gear::Vec3 wantPoint = readVec(t, i), wantNormal = readVec(t, i + 3), wantNext = readVec(t, i + 6);
            i += 9;
            const u32 wantElement = bits(t[i++]), wantTriangle = bits(t[i++]);
            LyN::CollisionObject::ReaperResult r;
            const u32 ret = LyN::CollisionObject::reaperStartOnDynCol(mesh.matrix, start, dirA, dirB, mesh.geometry,
                                                                      element, triangle, p, r);

            const auto same = [](Gear::Vec3 a, Gear::Vec3 b) {
                return bitsOf(a.x) == bitsOf(b.x) && bitsOf(a.y) == bitsOf(b.y) && bitsOf(a.z) == bitsOf(b.z);
            };

            const bool ok = ret == wantRet && same(r.point, wantPoint) && same(r.normal, wantNormal) &&
                            same(r.nextNormal, wantNext) && r.element == wantElement && r.triangle == wantTriangle;
            if (wantRet) completed++;
            if (!ok) {
                failures++;
                if (failures <= 8)
                    std::printf(
                        "  mesh %u case %zu (element %u triangle %u): exe ret %u point %g %g %g element %08X triangle %08X; engine ret %u "
                        "point %g %g %g element %08X triangle %08X\n",
                        mesh.id, cases, element, triangle, wantRet, wantPoint.x, wantPoint.y, wantPoint.z, wantElement,
                        wantTriangle, ret, r.point.x, r.point.y, r.point.z, r.element, r.triangle);
            }
        }
    }

    std::printf("reaper: %zu meshes (%zu edges' adjacency, %zu differ), %zu walks (%zu returning 1), %zu failures\n",
                meshes, adjacencyEdges, adjacencyFailures, cases, completed, failures);
    std::printf("sweep: %zu sphere-triangle sweeps (%zu hits), %zu failures\n", sweeps, sweepHits, sweepFailures);
    return failures || adjacencyFailures || sweepFailures ? 1 : 0;
}

}  // namespace Host::Tools
