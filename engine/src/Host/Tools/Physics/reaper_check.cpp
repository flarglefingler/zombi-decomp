#include "Tools/Physics/reaper_check.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "CollisionObject/COB.h"
#include "CollisionObject/Reaper.h"
#include "Math/Wml.h"

namespace Host::Tools {

namespace {

u32 bits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(bits(hex)); }
u32 bitsOf(f32 v) { return std::bit_cast<u32>(v); }
Gear::Vec3 readVec(const std::vector<std::string>& t, size_t at) {
    return {asFloat(t[at]), asFloat(t[at + 1]), asFloat(t[at + 2])};
}

// One invented mesh as tools/reaper_golden.py wrote it, with the exe's adjacency for it
struct Mesh {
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
    Mesh mesh;
    size_t sweeps = 0, sweepHits = 0, sweepFailures = 0;
    size_t cases = 0, failures = 0, meshes = 0, adjacencyFailures = 0, adjacencyEdges = 0, completed = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::vector<std::string> t;
        for (std::string w; words >> w;) t.push_back(w);
        if (t.empty()) continue;
        if (t[0] == "mesh") {
            mesh = Mesh{};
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
