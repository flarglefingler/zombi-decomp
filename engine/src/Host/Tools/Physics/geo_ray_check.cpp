#include "Tools/Physics/geo_ray_check.h"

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

}  // namespace Host::Tools
