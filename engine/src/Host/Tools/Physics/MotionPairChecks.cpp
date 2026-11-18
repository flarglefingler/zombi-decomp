#include "Tools/Physics/MotionPairChecks.h"


#include <bit>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <map>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Collision/Overlaps.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/MeshTree.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Physics/Queries.h"

// MotionPairChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   motion_pairs.cpp              (no class of its own)
//   motion_tribox.cpp             (no class of its own)
//   motion_mesh.cpp               (no class of its own)
//   motion_ignore.cpp             (no class of its own)

namespace Host::Tools {

namespace {

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
u32 bitsOf(f32 v) { return std::bit_cast<u32>(v); }

LyN::MotionLibrary::Frame readFrame(const std::vector<std::string>& t, size_t at) {
    auto row = [&](size_t i) {
        return LyN::MotionLibrary::V4{asFloat(t[at + i]), asFloat(t[at + i + 1]), asFloat(t[at + i + 2]),
                                      asFloat(t[at + i + 3])};
    };

    LyN::MotionLibrary::Frame f;
    f.r0 = row(0), f.r1 = row(4), f.r2 = row(8), f.t = row(12);
    return f;
}

// A shape from its parameters at t[i], advancing i: 's' a sphere (radius), 'c' a capsule (half length,
// radius)
std::unique_ptr<LyN::MotionLibrary::Shape> readShape(char kind, const std::vector<std::string>& t, size_t& i) {
    if (kind == 's') {
        auto s = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(t[i]));
        i += 1;
        return s;
    }

    auto c = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(asFloat(t[i]), asFloat(t[i + 1]));
    i += 2;
    return c;
}

// A round shape dropped onto another in a library world of their own, to rest: the bodies of two
// entities (so the pair filter passes), the lower one static. The upper body's rest height must be the
// two shapes' reach added, within the allowed penetration and the solver's slack: a pair without
// contacts lets it fall through.
struct Settle {
    const char* name;
    std::function<std::unique_ptr<LyN::MotionLibrary::Shape>()> lowerShape, upperShape;
    LyN::MotionLibrary::Transform lower, upper;
    f32 expected;
};

bool settles(const Settle& c) {
    LyN::MotionLibrary::World world("pairs settle");
    LyN::MotionLibrary::Entity lowerEntity("lower"), upperEntity("upper");
    LyN::MotionLibrary::Body lower(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::RigidBody upper;

    lower.addShape(c.lowerShape(), LyN::MotionLibrary::Transform{});
    lower.setTransform(c.lower);
    upper.addShape(c.upperShape(), LyN::MotionLibrary::Transform{});
    upper.setTransform(c.upper);
    lowerEntity.addBody(lower);
    upperEntity.addBody(upper);
    world.addEntity(lowerEntity);
    world.addEntity(upperEntity);
    for (int i = 0; i < 480; i++) world.step(1.0f / 120.0f);
    const f32 z = upper.transform().t.z;
    const bool ok = std::fabs(z - c.expected) < 0.03f;
    std::printf("settle %s: z %.3f (expect %.3f) %s\n", c.name, z, c.expected, ok ? "ok" : "FAIL");
    world.removeEntity(upperEntity);
    world.removeEntity(lowerEntity);
    upperEntity.removeBody(upper);
    lowerEntity.removeBody(lower);

    return ok;
}

LyN::MotionLibrary::Transform at(f32 x, f32 y, f32 z) {
    LyN::MotionLibrary::Transform t;
    t.t = {x, y, z};
    return t;
}

// A capsule's axis (local Y) along the world X: rows X = (0, -1, 0), Y = (1, 0, 0), Z = (0, 0, 1)
LyN::MotionLibrary::Transform alongX(f32 x, f32 y, f32 z) {
    LyN::MotionLibrary::Transform t;
    t.x = {0, -1, 0};
    t.y = {1, 0, 0};
    t.z = {0, 0, 1};
    t.t = {x, y, z};

    return t;
}

}  // namespace

int motionPairsSettle() {
    auto sphere = [](f32 r) {
        return [r] { return std::unique_ptr<LyN::MotionLibrary::Shape>(new LyN::MotionLibrary::ShapeSphere(r)); };
    };
    auto capsule = [](f32 h, f32 r) {
        return
            [h, r] { return std::unique_ptr<LyN::MotionLibrary::Shape>(new LyN::MotionLibrary::ShapeCapsule(h, r)); };
    };

    const std::vector<Settle> cases = {
        {"sphere on sphere (0x925C90)", sphere(0.5f), sphere(0.25f), at(0, 0, 0), at(0, 0, 1.5f), 0.75f},
        {"sphere on capsule (0x926680)", capsule(0.8f, 0.3f), sphere(0.2f), alongX(0, 0, 0), at(0.2f, 0, 1.2f), 0.5f},
        {"capsule on sphere (0x926680 swapped)", sphere(0.3f), capsule(0.4f, 0.1f), at(0, 0, 0), at(0, 0, 1.2f), 0.4f},
        {"capsule across capsule (0x92D100)", capsule(0.8f, 0.3f), capsule(0.4f, 0.1f), alongX(0, 0, 0), at(0, 0, 1.2f),
         0.4f},
        {"capsule along capsule (0x92D100, two contacts)", capsule(0.8f, 0.3f), capsule(0.4f, 0.1f), alongX(0, 0, 0),
         alongX(0.5f, 0, 1.2f), 0.4f},
    };
    int failures = 0;
    for (const Settle& c : cases)
        if (!settles(c)) failures++;

    return failures ? 1 : 0;
}

int motionPairsCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "no %s\n", file);
        return 2;
    }

    std::string line;
    size_t cases = 0, failures = 0, contactCount = 0;
    std::vector<size_t> perRoutine(3, 0);
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::vector<std::string> t;
        for (std::string w; words >> w;) t.push_back(w);
        if (t.empty()) continue;
        cases++;

        // name, shape A's parameters, shape B's, "|", frame A (16), "|", frame B (16), "|", count, contacts
        const std::string& name = t[0];
        const char kindA = name[0] == 's' ? 's' : 'c';
        const char kindB = name[1] == 's' ? 's' : 'c';
        size_t i = 1;
        const std::unique_ptr<LyN::MotionLibrary::Shape> a = readShape(kindA, t, i);
        const std::unique_ptr<LyN::MotionLibrary::Shape> b = readShape(kindB, t, i);
        const LyN::MotionLibrary::Frame fa = readFrame(t, i + 1);
        const LyN::MotionLibrary::Frame fb = readFrame(t, i + 1 + 16 + 1);

        i += 1 + 16 + 1 + 16 + 1;
        const u32 expected = asBits(t[i++]);
        LyN::MotionLibrary::CollisionPair pair;
        pair.frameA = fa, pair.frameB = fb;
        pair.shapeA = a.get(), pair.shapeB = b.get();
        std::vector<LyN::MotionLibrary::Contact> got(LyN::MotionLibrary::kMaxContacts);
        const u32 n = LyN::MotionLibrary::collideShapes(pair, got.data(), LyN::MotionLibrary::kMaxContacts);
        bool ok = n == expected;

        for (u32 c = 0; ok && c < n; c++) {
            const u32 want[12] = {asBits(t[i + 12 * c + 0]), asBits(t[i + 12 * c + 1]),  asBits(t[i + 12 * c + 2]),
                                  asBits(t[i + 12 * c + 3]), asBits(t[i + 12 * c + 4]),  asBits(t[i + 12 * c + 5]),
                                  asBits(t[i + 12 * c + 6]), asBits(t[i + 12 * c + 7]),  asBits(t[i + 12 * c + 8]),
                                  asBits(t[i + 12 * c + 9]), asBits(t[i + 12 * c + 10]), asBits(t[i + 12 * c + 11])};
            const LyN::MotionLibrary::Contact& k = got[c];
            const u32 have[12] = {bitsOf(k.normal.x), bitsOf(k.normal.y), bitsOf(k.normal.z), bitsOf(k.separation),
                                  bitsOf(k.pointA.x), bitsOf(k.pointA.y), bitsOf(k.pointA.z), k.featureId,
                                  bitsOf(k.pointB.x), bitsOf(k.pointB.y), bitsOf(k.pointB.z), k.key};

            for (int f = 0; f < 12; f++) {
                // Feature ids and keys are integers; the exe leaves a contact's first lane of a
                // normal that is not a number as it computes it, so compare bits throughout
                if (want[f] != have[f]) {
                    ok = false;
                    std::printf("  %s case %zu contact %u field %d: exe %08X engine %08X\n", name.c_str(), cases, c, f,
                                want[f], have[f]);
                    break;
                }
            }
        }

        if (n != expected) std::printf("  %s case %zu: exe %u contacts, engine %u\n", name.c_str(), cases, expected, n);
        if (!ok) failures++;
        contactCount += n;
        const size_t kind = name == "ss" ? 0 : name == "sc" ? 1 : 2;
        perRoutine[kind]++;
    }

    std::printf(
        "motion pairs: %zu cases (sphere-sphere %zu, sphere-capsule %zu, capsule-capsule %zu), %zu contacts, %zu failures\n",
        cases, perRoutine[0], perRoutine[1], perRoutine[2], contactCount, failures);
    return failures ? 1 : 0;
}

namespace {}  // namespace

int motionTriboxCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "motion tribox: cannot read %s\n", path);
        return 2;
    }

    std::string line;
    int cases = 0, failures = 0, overlapping = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        std::vector<std::string> t;
        for (std::string w; words >> w;) t.push_back(w);

        // 12 words (three points, the half extents), '|', the exe's answer
        if (t.size() != 14 || t[12] != "|") {
            std::fprintf(stderr, "motion tribox: bad line %d\n", cases + 1);
            return 2;
        }

        auto v = [&](size_t i) { return Gear::Vec3{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])}; };
        const bool expected = t[13] == "1";
        const bool got = LyN::MotionLibrary::overlapTriangleBox(v(0), v(3), v(6), v(9));

        overlapping += expected;
        if (got != expected && ++failures <= 10)
            std::fprintf(stderr, "tribox case %d: exe %d engine %d | %s\n", cases + 1, int(expected), int(got),
                         line.c_str());
        ++cases;
    }

    std::printf("tribox: %d cases (%d overlapping), %d differ%s\n", cases, overlapping, failures,
                failures ? " FAIL" : " ok");
    return failures ? 1 : 0;
}

namespace {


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

namespace {

// A prop of the check: an entity of the Main World with one box body. The query flags are the
// shape's (the box query's mask, 0x1000, or 0x20000 with a shape in group 12 or 1, picks the
// shapes that share one of them); `ignore` is the wrapper's flag 0x2000 (the .mtn flag 0x800)
struct Prop {
    std::unique_ptr<LyN::Motion::PhysicsEntity> entity;
    LyN::Motion::PhysicsBody* body = nullptr;
};

Prop makeProp(const char* name, Gear::Vec3 half, Gear::Vec3 at, bool ignore, u64 queryFlags) {
    Prop p;
    p.entity = std::make_unique<LyN::Motion::PhysicsEntity>(name, 0);
    auto library = std::make_unique<LyN::MotionLibrary::RigidBody>();
    const u32 entry =
        library->addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(half), LyN::MotionLibrary::Transform{});
    LyN::MotionLibrary::Transform t;

    t.t = at;
    library->setTransform(t);
    p.body = &p.entity->addBody(std::move(library));
    p.body->shapes().push_back(std::make_unique<LyN::Motion::PhysicsShape>(*p.body, entry, nullptr));
    p.body->shapes().back()->setQueryFlags(queryFlags);
    p.body->setIgnoreOverlapOnUnkeyframe(ignore);
    p.entity->addToWorld();

    return p;
}

int failures = 0;

void expect(const char* what, bool ok) {
    std::printf("ignore %s: %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++failures;
}

}  // namespace

int motionIgnoreCheck() {
    LyN::Motion::Physics physics;
    LyN::Physics::Queries queries;
    physics.queries = &queries;
    LyN::Motion::Physics::setInstance(&physics);
    LyN::Motion::PhysicsWorld& world = physics.world(0);
    world.library().setGravity({0, 0, 0});
    const f32 dt = 1.0f / 60.0f;
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f}, small{0.4f, 0.4f, 0.4f};
    constexpr u64 kQuery = 0x1000;

    // A door body released while a zombie's body overlaps it: keyframed, then dynamic. The zombie's
    // moves away along x at 1 m/s, its box meeting the door's until it has cleared it
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->setKeyframed(true);
        expect("a keyframed body records nothing", world.disabledPairs().empty());
        zombie.body->setLinearVelocity({1, 0, 0}, true);
        door.body->setKeyframed(false);
        expect("released over the zombie: the pair is recorded", world.disabledPairs().size() == 1);
        expect("... and kept apart in the library", world.pairDisabled(*door.body, *zombie.body));
        expect("... in either order", world.pairDisabled(*zombie.body, *door.body));

        // While it overlaps, no contact between them: the door isn't pushed
        world.step(dt);
        world.step(dt);
        const Gear::Vec3 doorV = door.body->linearVelocity();
        expect("overlapping, the door isn't pushed (v = 0)", std::fabs(doorV.x) < 1e-6f && std::fabs(doorV.y) < 1e-6f);

        // The post-frame's re-test lets the pair go once the zombie's box has cleared the door's
        int cleared = -1;
        for (int f = 0; f < 120 && cleared < 0; f++) {
            world.step(dt);
            if (world.disabledPairs().empty()) cleared = f;
        }

        expect("the pair is let go once apart", cleared > 0 && !world.pairDisabled(*door.body, *zombie.body));
        std::printf("  (let go after %d more frames, the zombie at x = %.3f)\n", cleared,
                    double(zombie.body->library().transform().t.x));

        // Apart, they collide again: the zombie sent back at the door pushes it
        zombie.body->setLinearVelocity({-3, 0, 0}, true);
        for (int f = 0; f < 60; f++) world.step(dt);
        expect("apart, they collide again (the door is pushed)", door.body->linearVelocity().x < -0.1f);
    }

    // The same without the .mtn flag: the bodies overlap and the contact pushes them apart
    {
        Prop door = makeProp("door", half, {0, 0, 5}, false, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("without the flag nothing is recorded", world.disabledPairs().empty());
        world.step(dt);
        world.step(dt);
        expect("... and the overlap is pushed apart", door.body->linearVelocity().x < -0.01f);
    }

    // Switching collision detection on over a body: its shapes' detection off (a ragdoll before its
    // release), the zombie overlapping, then on
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->collisionSet(false);
        expect("collision off records nothing", world.disabledPairs().empty());
        door.body->collisionSet(true);
        expect("collision on over the zombie: the pair is recorded", world.disabledPairs().size() == 1);
        door.body->collisionSet(true);
        expect("... once", world.disabledPairs().size() == 1);

        // The zombie's entity destroyed: its pairs go from the list (the exe keeps the pointers)
        zombie.entity.reset();
        expect("a destroyed entity's pairs are dropped", world.disabledPairs().empty());
        world.step(dt);
    }

    // The box query's mask: 0x1000, and 0x20000 with a shape in group 12 or 1
    {
        Prop part = makeProp("ragdoll part", small, {0.7f, 0, 5}, false, 0x20000);
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a shape answering only 0x20000 isn't asked for", world.disabledPairs().empty());
        door.body->shapes().front()->setGroup(12, false);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a body with a shape in group 12 asks for it too", world.disabledPairs().size() == 1);
    }

    LyN::Motion::Physics::setInstance(nullptr);
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
