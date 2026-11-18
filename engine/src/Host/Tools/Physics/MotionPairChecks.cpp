// MotionPairChecks (source): the golden checks of zd_physics for the MOTION library's pairs, meshes and bodies.
//   motionPairsCheck (--motion-pairs-check): the narrowphase's sphere/capsule pair routines against the exe's contacts.
//   motionPairsSettle (--motion-pairs-settle): round shapes dropped onto each other in a library world, to rest.
//   motionTriboxCheck (--motion-tribox-check): the triangle-against-box overlap test (0x8CD280).
//   motionMeshCheck (--motion-mesh-check): the triangle-mesh overlaps (0x91CF20), its tree's nodes and box queries
//     (0x886F40) and segment queries.
//   motionIgnoreCheck (--motion-ignore-check): the pairs a body ignores while it overlaps (0x726080, 0x72A600) in a
//     MOTION world of the manager's classes.
// The goldens come from tools/motion_pairs_golden.py, tools/motion_tribox_golden.py and tools/motion_mesh_golden.py
// (the exe run under an x86 emulator, outside the repository); the header says what each check compares.
// Was: motion_pairs.cpp, motion_tribox.cpp, motion_mesh.cpp, motion_ignore.cpp.

#include "Tools/Physics/MotionPairChecks.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Overlaps.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/MeshTree.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "Physics/Queries.h"

namespace Host::Tools {

namespace {

// The words of a golden line are hexadecimal float bits ("3F800000"), or plain decimal numbers where a count
// or an index is meant.
f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
u32 bitsOf(f32 value) { return std::bit_cast<u32>(value); }

// --- motionPairsCheck and motionPairsSettle -----------------------------------------------------------------

// A frame is its four rows X, Y, Z and T of four floats each
constexpr size_t kFrameWords = 16;

// The words of one contact the exe wrote: normal (3), separation, point A (3), feature id, point B (3), key
constexpr int kContactWords = 12;

// The pair routines the check knows: sphere-sphere, sphere-capsule and capsule-capsule
constexpr size_t kPairRoutines = 3;

// Settling: the steps (at 120 Hz) a dropped shape gets to come to rest, and how far its rest height may be from the
// two reaches added (3 cm)
constexpr int kSettleSteps = 480;
constexpr f32 kSettleTimeStep = 1.0f / 120.0f;
constexpr f32 kSettleTolerance = 0.03f;

LyN::MotionLibrary::Frame readFrame(const std::vector<std::string>& words, size_t at) {
    auto row = [&](size_t i) {
        return LyN::MotionLibrary::V4{asFloat(words[at + i]), asFloat(words[at + i + 1]), asFloat(words[at + i + 2]),
                                      asFloat(words[at + i + 3])};
    };

    LyN::MotionLibrary::Frame frame;
    frame.r0 = row(0);
    frame.r1 = row(4);
    frame.r2 = row(8);
    frame.t = row(12);

    return frame;
}

// A shape from its parameters at words[i], advancing i: 's' a sphere (radius), 'c' a capsule (half length,
// radius)
std::unique_ptr<LyN::MotionLibrary::Shape> readShape(char kind, const std::vector<std::string>& words, size_t& i) {
    if (kind == 's') {
        auto sphere = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(words[i]));
        i += 1;
        return sphere;
    }

    auto capsule = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(asFloat(words[i]), asFloat(words[i + 1]));
    i += 2;
    return capsule;
}

// A round shape dropped onto another in a library world of their own, to rest: the bodies of two
// entities (so the pair filter passes), the lower one static. The upper body's rest height must be the
// two shapes' reach added, within the allowed penetration and the solver's slack: a pair without
// contacts lets it fall through.
struct Settle {
    const char* name;
    std::function<std::unique_ptr<LyN::MotionLibrary::Shape>()> lowerShape;
    std::function<std::unique_ptr<LyN::MotionLibrary::Shape>()> upperShape;
    LyN::MotionLibrary::Transform lower;
    LyN::MotionLibrary::Transform upper;
    f32 expected;
};

bool settles(const Settle& scenario) {
    LyN::MotionLibrary::World world("pairs settle");
    LyN::MotionLibrary::Entity lowerEntity("lower");
    LyN::MotionLibrary::Entity upperEntity("upper");
    LyN::MotionLibrary::Body lower(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::RigidBody upper;

    lower.addShape(scenario.lowerShape(), LyN::MotionLibrary::Transform{});
    lower.setTransform(scenario.lower);
    upper.addShape(scenario.upperShape(), LyN::MotionLibrary::Transform{});
    upper.setTransform(scenario.upper);
    lowerEntity.addBody(lower);
    upperEntity.addBody(upper);
    world.addEntity(lowerEntity);
    world.addEntity(upperEntity);

    for (int i = 0; i < kSettleSteps; i++) world.step(kSettleTimeStep);

    const f32 restHeight = upper.transform().t.z;
    const bool ok = std::fabs(restHeight - scenario.expected) < kSettleTolerance;
    std::printf("settle %s: z %.3f (expect %.3f) %s\n", scenario.name, restHeight, scenario.expected,
                ok ? "ok" : "FAIL");

    world.removeEntity(upperEntity);
    world.removeEntity(lowerEntity);
    upperEntity.removeBody(upper);
    lowerEntity.removeBody(lower);

    return ok;
}

LyN::MotionLibrary::Transform at(f32 x, f32 y, f32 z) {
    LyN::MotionLibrary::Transform transform;
    transform.t = {x, y, z};

    return transform;
}

// A capsule's axis (local Y) along the world X: rows X = (0, -1, 0), Y = (1, 0, 0), Z = (0, 0, 1)
LyN::MotionLibrary::Transform alongX(f32 x, f32 y, f32 z) {
    LyN::MotionLibrary::Transform transform;
    transform.x = {0, -1, 0};
    transform.y = {1, 0, 0};
    transform.z = {0, 0, 1};
    transform.t = {x, y, z};

    return transform;
}

// --- motionTriboxCheck --------------------------------------------------------------------------------------

// A tribox line: 12 words (three points, the half extents), '|', the exe's answer
constexpr size_t kTriboxInputWords = 12;
constexpr size_t kTriboxAnswerWord = 13;
constexpr size_t kTriboxLineWords = 14;

// The most failing cases the check prints
constexpr int kMaxTriboxFailuresShown = 10;

// --- motionMeshCheck ----------------------------------------------------------------------------------------

// The most failures of all kinds the check prints (the count goes on)
constexpr int kMaxMeshFailuresShown = 10;

// The words of the lines' heads: M (the kind, id, points, triangles, kept, scale of three, and the material count),
// S and B (the kind, the id and frame A's 16 words), R (the kind, id, size of three, minimum of three, nodes), Q (the
// kind, id, box of six, limit) and W (the kind, id, origin, direction, length, extents, scale, limit)
constexpr size_t kMeshHeadWords = 9;
constexpr size_t kOverlapHeadWords = 18;
constexpr size_t kTreeHeadWords = 9;
constexpr size_t kBoxQueryHeadWords = 9;
constexpr size_t kSegmentQueryHeadWords = 16;

// A mesh line's groups: the head, the materials, the points, the indices and the picks
constexpr size_t kMeshLineGroups = 5;

// A material's words on an M line: the queries' flags, then the group and rules (two words each)
constexpr size_t kMaterialWords = 5;

// The words of an overlap line besides its shape: any, all, and the shape's group and rules (4 words)
constexpr size_t kOverlapFilterWords = 6;

// The tree's bounds: its size (3 floats) and its origin (3 floats)
constexpr int kTreeBoundsWords = 6;

// The room for a tree node's 11 bytes (low 3, flags, high 3, the two children's two bytes each) written as hex digits
// (22 digits and the end of the string)
constexpr size_t kNodeHexSize = 24;

// A child index's low byte
constexpr int kByteMask = 0xFF;

// The group (low, high words) and the rules (low, high) at words[at .. at + 3]
void readGroups(const std::vector<std::string>& words, size_t at, LyN::MotionLibrary::Material& material) {
    material.group = u64(asBits(words[at])) | u64(asBits(words[at + 1])) << 32;
    material.rules = u64(asBits(words[at + 2])) | u64(asBits(words[at + 3])) << 32;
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

    for (std::string word; words >> word;) {
        if (word == "|")
            out.emplace_back();
        else
            out.back().push_back(word);
    }

    return out;
}

// M <id> <points> <triangles> <kept> <scale x y z> <materials> | <the materials, 5 words each: queries' flags,
// group, rules> | <point words> | <indices> | <picks>
bool readMesh(const std::vector<std::vector<std::string>>& sections, Mesh& mesh, u32& id, u32& keptExpected) {
    const auto& head = sections[0];

    if (head.size() != kMeshHeadWords || sections.size() != kMeshLineGroups) return false;

    id = u32(std::stoul(head[1]));
    const size_t pointCount = std::stoul(head[2]);
    const size_t triangleCount = std::stoul(head[3]);
    keptExpected = u32(std::stoul(head[4]));

    std::vector<Gear::Vec3> points(pointCount);

    for (size_t i = 0; i < pointCount; i++)
        points[i] = {asFloat(sections[2][i * 3]), asFloat(sections[2][i * 3 + 1]), asFloat(sections[2][i * 3 + 2])};

    std::vector<u16> indices(triangleCount * 3);

    for (size_t i = 0; i < triangleCount * 3; i++) indices[i] = u16(std::stoul(sections[3][i]));

    mesh.data = std::make_shared<LyN::MotionLibrary::MeshData>(std::move(points), indices);
    mesh.shape = std::make_unique<LyN::MotionLibrary::ShapeMesh>(mesh.data);
    mesh.shape->scale = {asFloat(head[5]), asFloat(head[6]), asFloat(head[7])};

    if (!sections[1].empty() && sections[1][0] != "-") {
        for (size_t i = 0; i + 4 < sections[1].size(); i += kMaterialWords) {
            mesh.materials.push_back(std::make_unique<LyN::MotionLibrary::Material>());
            mesh.materials.back()->queriesFlags = asBits(sections[1][i]);
            readGroups(sections[1], i + 1, *mesh.materials.back());
            mesh.shape->triangleMaterials.push_back(mesh.materials.back().get());
        }

        for (const auto& word : sections[4]) mesh.shape->triangleMaterial.push_back(u8(std::stoul(word)));
    }

    return true;
}

// --- motionIgnoreCheck --------------------------------------------------------------------------------------

// A prop of the check: an entity of the Main World with one box body. The query flags are the
// shape's (the box query's mask, 0x1000, or 0x20000 with a shape in group 12 or 1, picks the
// shapes that share one of them); `ignore` is the wrapper's flag 0x2000 (the .mtn flag 0x800)
struct Prop {
    std::unique_ptr<LyN::Motion::PhysicsEntity> entity;
    LyN::Motion::PhysicsBody* body = nullptr;
};

Prop makeProp(const char* name, Gear::Vec3 half, Gear::Vec3 at, bool ignore, u64 queryFlags) {
    Prop prop;
    prop.entity = std::make_unique<LyN::Motion::PhysicsEntity>(name, 0);

    auto library = std::make_unique<LyN::MotionLibrary::RigidBody>();
    const u32 entry =
        library->addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(half), LyN::MotionLibrary::Transform{});
    LyN::MotionLibrary::Transform transform;

    transform.t = at;
    library->setTransform(transform);
    prop.body = &prop.entity->addBody(std::move(library));
    prop.body->shapes().push_back(std::make_unique<LyN::Motion::PhysicsShape>(*prop.body, entry, nullptr));
    prop.body->shapes().back()->setQueryFlags(queryFlags);
    prop.body->setIgnoreOverlapOnUnkeyframe(ignore);
    prop.entity->addToWorld();

    return prop;
}

int failures = 0;

void expect(const char* what, bool ok) {
    std::printf("ignore %s: %s\n", what, ok ? "ok" : "FAIL");

    if (!ok) ++failures;
}

// The box query's mask, and the one a ragdoll part answers (asked for only by a body with a shape in group 12 or 1)
constexpr u64 kBoxQueryFlags = 0x1000;
constexpr u64 kRagdollQueryFlags = 0x20000;
constexpr u32 kRagdollGroup = 12;

// The frames of the ignore check: the longest wait for the zombie's box to clear the door's, and the time the
// zombie sent back at the door gets to push it
constexpr int kClearFrames = 120;
constexpr int kPushFrames = 60;

// The velocity components below which the door counts as not pushed, and above which it counts as pushed
constexpr f32 kStillSpeed = 1e-6f;
constexpr f32 kPushedBackSpeed = -0.1f;
constexpr f32 kPushedApartSpeed = -0.01f;

}  // namespace

int motionPairsSettle() {
    auto sphere = [](f32 radius) {
        return [radius] {
            return std::unique_ptr<LyN::MotionLibrary::Shape>(new LyN::MotionLibrary::ShapeSphere(radius));
        };
    };

    auto capsule = [](f32 halfLength, f32 radius) {
        return [halfLength, radius] {
            return std::unique_ptr<LyN::MotionLibrary::Shape>(new LyN::MotionLibrary::ShapeCapsule(halfLength, radius));
        };
    };

    // name, lower shape, upper shape, lower transform, upper transform, expected rest height
    const std::vector<Settle> cases = {
        {"sphere on sphere (0x925C90)", sphere(0.5f), sphere(0.25f), at(0, 0, 0), at(0, 0, 1.5f), 0.75f},
        {"sphere on capsule (0x926680)", capsule(0.8f, 0.3f), sphere(0.2f), alongX(0, 0, 0), at(0.2f, 0, 1.2f), 0.5f},
        {"capsule on sphere (0x926680 swapped)", sphere(0.3f), capsule(0.4f, 0.1f), at(0, 0, 0), at(0, 0, 1.2f), 0.4f},
        {"capsule across capsule (0x92D100)", capsule(0.8f, 0.3f), capsule(0.4f, 0.1f), alongX(0, 0, 0), at(0, 0, 1.2f),
         0.4f},
        {"capsule along capsule (0x92D100, two contacts)", capsule(0.8f, 0.3f), capsule(0.4f, 0.1f), alongX(0, 0, 0),
         alongX(0.5f, 0, 1.2f), 0.4f},
    };

    int failureCount = 0;

    for (const Settle& scenario : cases)
        if (!settles(scenario)) failureCount++;

    return failureCount ? 1 : 0;
}

int motionPairsCheck(const char* file) {
    std::ifstream in(file);

    if (!in) {
        std::fprintf(stderr, "no %s\n", file);
        return 2;
    }

    std::string line;
    size_t cases = 0;
    size_t failureCount = 0;
    size_t contactCount = 0;
    std::vector<size_t> perRoutine(kPairRoutines, 0);

    while (std::getline(in, line)) {
        std::istringstream wordStream(line);
        std::vector<std::string> words;

        for (std::string word; wordStream >> word;) words.push_back(word);

        if (words.empty()) continue;

        cases++;

        // name, shape A's parameters, shape B's, "|", frame A (16), "|", frame B (16), "|", count, contacts
        const std::string& name = words[0];
        const char kindA = name[0] == 's' ? 's' : 'c';
        const char kindB = name[1] == 's' ? 's' : 'c';
        size_t i = 1;
        const std::unique_ptr<LyN::MotionLibrary::Shape> shapeA = readShape(kindA, words, i);
        const std::unique_ptr<LyN::MotionLibrary::Shape> shapeB = readShape(kindB, words, i);
        const LyN::MotionLibrary::Frame frameA = readFrame(words, i + 1);
        const LyN::MotionLibrary::Frame frameB = readFrame(words, i + 1 + kFrameWords + 1);

        i += 1 + kFrameWords + 1 + kFrameWords + 1;
        const u32 expected = asBits(words[i++]);

        LyN::MotionLibrary::CollisionPair pair;
        pair.frameA = frameA;
        pair.frameB = frameB;
        pair.shapeA = shapeA.get();
        pair.shapeB = shapeB.get();

        std::vector<LyN::MotionLibrary::Contact> got(LyN::MotionLibrary::kMaxContacts);
        const u32 contactsMade = LyN::MotionLibrary::collideShapes(pair, got.data(), LyN::MotionLibrary::kMaxContacts);
        bool ok = contactsMade == expected;

        for (u32 contactIndex = 0; ok && contactIndex < contactsMade; contactIndex++) {
            const size_t first = i + kContactWords * contactIndex;
            const u32 want[kContactWords] = {
                asBits(words[first + 0]), asBits(words[first + 1]),  asBits(words[first + 2]),
                asBits(words[first + 3]), asBits(words[first + 4]),  asBits(words[first + 5]),
                asBits(words[first + 6]), asBits(words[first + 7]),  asBits(words[first + 8]),
                asBits(words[first + 9]), asBits(words[first + 10]), asBits(words[first + 11])};
            const LyN::MotionLibrary::Contact& contact = got[contactIndex];
            const u32 have[kContactWords] = {
                bitsOf(contact.normal.x),   bitsOf(contact.normal.y), bitsOf(contact.normal.z),
                bitsOf(contact.separation), bitsOf(contact.pointA.x), bitsOf(contact.pointA.y),
                bitsOf(contact.pointA.z),   contact.featureId,        bitsOf(contact.pointB.x),
                bitsOf(contact.pointB.y),   bitsOf(contact.pointB.z), contact.key};

            for (int field = 0; field < kContactWords; field++) {
                // Feature ids and keys are integers; the exe leaves a contact's first lane of a
                // normal that is not a number as it computes it, so compare bits throughout
                if (want[field] != have[field]) {
                    ok = false;
                    std::printf("  %s case %zu contact %u field %d: exe %08X engine %08X\n", name.c_str(), cases,
                                contactIndex, field, want[field], have[field]);
                    break;
                }
            }
        }

        if (contactsMade != expected)
            std::printf("  %s case %zu: exe %u contacts, engine %u\n", name.c_str(), cases, expected, contactsMade);

        if (!ok) failureCount++;

        contactCount += contactsMade;

        size_t routine;

        if (name == "ss")
            routine = 0;
        else if (name == "sc")
            routine = 1;
        else
            routine = 2;

        perRoutine[routine]++;
    }

    std::printf("motion pairs: %zu cases (sphere-sphere %zu, sphere-capsule %zu, capsule-capsule %zu), "
                "%zu contacts, %zu failures\n",
                cases, perRoutine[0], perRoutine[1], perRoutine[2], contactCount, failureCount);

    return failureCount ? 1 : 0;
}

int motionTriboxCheck(const char* path) {
    std::ifstream in(path);

    if (!in) {
        std::fprintf(stderr, "motion tribox: cannot read %s\n", path);
        return 2;
    }

    std::string line;
    int cases = 0;
    int failureCount = 0;
    int overlapping = 0;

    while (std::getline(in, line)) {
        if (line.empty()) continue;

        std::istringstream wordStream(line);
        std::vector<std::string> words;

        for (std::string word; wordStream >> word;) words.push_back(word);

        // 12 words (three points, the half extents), '|', the exe's answer
        if (words.size() != kTriboxLineWords || words[kTriboxInputWords] != "|") {
            std::fprintf(stderr, "motion tribox: bad line %d\n", cases + 1);
            return 2;
        }

        auto vec3 = [&](size_t i) {
            return Gear::Vec3{asFloat(words[i]), asFloat(words[i + 1]), asFloat(words[i + 2])};
        };

        const bool expected = words[kTriboxAnswerWord] == "1";
        const bool got = LyN::MotionLibrary::overlapTriangleBox(vec3(0), vec3(3), vec3(6), vec3(9));

        overlapping += expected;

        if (got != expected && ++failureCount <= kMaxTriboxFailuresShown)
            std::fprintf(stderr, "tribox case %d: exe %d engine %d | %s\n", cases + 1, int(expected), int(got),
                         line.c_str());

        ++cases;
    }

    std::printf("tribox: %d cases (%d overlapping), %d differ%s\n", cases, overlapping, failureCount,
                failureCount ? " FAIL" : " ok");

    return failureCount ? 1 : 0;
}

// The sphere and box overlaps, the tree's nodes, box queries and segment queries of the mesh golden. This stays one
// function with a section per line kind: cutting each section into a function of its own made the compiler inline them
// differently (about 4000 assembly lines of the original differed), which tools/cleanup_asm_compare.py could not
// vouch for, so the original's structure is kept.
int motionMeshCheck(const char* path) {
    std::ifstream in(path);

    if (!in) {
        std::fprintf(stderr, "motion mesh: cannot read %s\n", path);
        return 2;
    }

    std::map<u32, Mesh> meshes;
    std::string line;
    int lineNo = 0;
    int failures = 0;
    int meshesRead = 0;
    int keptDiffer = 0;
    int spheres = 0;
    int sphereHits = 0;
    int boxes = 0;
    int boxHits = 0;
    int trees = 0;
    int treesDiffer = 0;
    int queries = 0;
    int queriesDiffer = 0;
    int segments = 0;
    int segmentsDiffer = 0;

    while (std::getline(in, line)) {
        ++lineNo;

        if (line.empty()) continue;

        const auto sections = groups(line);
        const std::string& kind = sections[0][0];

        if (kind == "M") {
            Mesh mesh;
            u32 id = 0;
            u32 kept = 0;

            if (!readMesh(sections, mesh, id, kept)) {
                std::fprintf(stderr, "motion mesh: bad mesh line %d\n", lineNo);
                return 2;
            }

            if (mesh.data->triangles().size() != kept && ++keptDiffer <= kMaxMeshFailuresShown)
                std::fprintf(stderr, "mesh %u: the exe kept %u triangles, the engine %zu\n", id, kept,
                             mesh.data->triangles().size());

            meshes[id] = std::move(mesh);
            ++meshesRead;
        } else if (kind == "S" || kind == "B") {
            // S <id> <frame A> | <frame B> | <radius> <any> <all> <its group, rules: 4 words> | <q8> <q4>
            // B <id> <frame A> | <frame B> | <half x y z> <any> <all> <its group, rules> | <q8> <q4>
            // q8: the pair's vt+8 (the query's overlap), q4 its vt+4 (the zones')
            const bool sphereLine = kind == "S";
            const size_t shapeWords = sphereLine ? 1 : 3;
            auto found = meshes.find(u32(std::stoul(sections[0][1])));

            if (found == meshes.end() || sections.size() != 4 || sections[0].size() != kOverlapHeadWords ||
                sections[1].size() != kFrameWords || sections[2].size() != shapeWords + kOverlapFilterWords ||
                sections[3].size() != 2) {
                std::fprintf(stderr, "motion mesh: bad %s line %d\n", sphereLine ? "sphere" : "box", lineNo);
                return 2;
            }

            LyN::MotionLibrary::Material material;
            readGroups(sections[2], shapeWords + 2, material);

            std::unique_ptr<LyN::MotionLibrary::Shape> shape;

            if (sphereLine)
                shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(sections[2][0]));
            else
                shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(
                    Gear::Vec3{asFloat(sections[2][0]), asFloat(sections[2][1]), asFloat(sections[2][2])});

            shape->material = &material;

            LyN::MotionLibrary::CollisionPair pair;
            pair.frameA = readFrame(sections[0], 2);
            pair.frameB = readFrame(sections[1], 0);
            pair.shapeA = found->second.shape.get();
            pair.shapeB = shape.get();

            const auto filter = LyN::MotionLibrary::MeshOverlapFilter::query(asBits(sections[2][shapeWords]),
                                                                             asBits(sections[2][shapeWords + 1]));
            const bool query = sphereLine ? LyN::MotionLibrary::overlapMeshSphere(pair, filter)
                                          : LyN::MotionLibrary::overlapMeshBox(pair, filter);
            const bool zone = LyN::MotionLibrary::overlapShapes(pair);
            const bool expectedQuery = sections[3][0] == "1";
            const bool expectedZone = sections[3][1] == "1";

            if (sphereLine) {
                ++spheres;
                sphereHits += expectedQuery;
            } else {
                ++boxes;
                boxHits += expectedQuery;
            }

            if ((query != expectedQuery || zone != expectedZone) && ++failures <= kMaxMeshFailuresShown)
                std::fprintf(stderr, "mesh %s, line %d: exe vt+8 %d vt+4 %d, engine %d %d\n",
                             sphereLine ? "sphere" : "box", lineNo, int(expectedQuery), int(expectedZone), int(query),
                             int(zone));
        } else if (kind == "R") {
            // R <id> <size 3> <minimum 3> <nodes> | <the nodes' bytes 0..6 and 8..11, 22 hex digits each>
            auto found = meshes.find(u32(std::stoul(sections[0][1])));

            if (found == meshes.end() || sections.size() != 2 || sections[0].size() != kTreeHeadWords) {
                std::fprintf(stderr, "motion mesh: bad tree line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = found->second.data->tree();
            ++trees;
            bool ok = tree && tree->nodes().size() == std::stoul(sections[0][8]) &&
                      sections[1].size() == tree->nodes().size();

            if (ok) {
                const Gear::Vec3 size = tree->size();
                const Gear::Vec3 origin = tree->origin();
                const f32 want[kTreeBoundsWords] = {asFloat(sections[0][2]), asFloat(sections[0][3]),
                                                    asFloat(sections[0][4]), asFloat(sections[0][5]),
                                                    asFloat(sections[0][6]), asFloat(sections[0][7])};
                const f32 have[kTreeBoundsWords] = {size.x, size.y, size.z, origin.x, origin.y, origin.z};

                for (int k = 0; k < kTreeBoundsWords; k++)
                    ok = ok && std::bit_cast<u32>(want[k]) == std::bit_cast<u32>(have[k]);

                for (size_t i = 0; ok && i < sections[1].size(); i++) {
                    const LyN::MotionLibrary::MeshTreeNode& node = tree->nodes()[i];
                    char hex[kNodeHexSize];
                    std::snprintf(hex, sizeof hex, "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X", node.low[0],
                                  node.low[1], node.low[2], node.flags, node.high[0], node.high[1], node.high[2],
                                  node.child[0] & kByteMask, node.child[0] >> 8, node.child[1] & kByteMask,
                                  node.child[1] >> 8);

                    if (sections[1][i] != hex) {
                        ok = false;

                        if (++failures <= kMaxMeshFailuresShown)
                            std::fprintf(stderr, "tree line %d: node %zu, exe %s engine %s\n", lineNo, i,
                                         sections[1][i].c_str(), hex);
                    }
                }
            }

            if (!ok) {
                ++treesDiffer;

                if (++failures <= kMaxMeshFailuresShown)
                    std::fprintf(stderr, "tree line %d: the tree (its bounds, its nodes) differs\n", lineNo);
            }
        } else if (kind == "Q") {
            // Q <id> <box 6 words> <limit> | <count> <triangle indices>
            auto found = meshes.find(u32(std::stoul(sections[0][1])));

            if (found == meshes.end() || sections.size() != 2 || sections[0].size() != kBoxQueryHeadWords ||
                sections[1].empty()) {
                std::fprintf(stderr, "motion mesh: bad query line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = found->second.data->tree();
            const LyN::MotionLibrary::Aabb box{
                {asFloat(sections[0][2]), asFloat(sections[0][3]), asFloat(sections[0][4])},
                {asFloat(sections[0][5]), asFloat(sections[0][6]), asFloat(sections[0][7])}};
            const u32 limit = u32(std::stoul(sections[0][8]));
            std::vector<u16> got(limit + 1);

            got.resize(tree ? tree->query(box, limit, got.data()) : 0);
            bool ok = got.size() == std::stoul(sections[1][0]) && sections[1].size() == got.size() + 1;

            for (size_t i = 0; ok && i < got.size(); i++) ok = std::stoul(sections[1][i + 1]) == got[i];

            ++queries;

            if (!ok) {
                ++queriesDiffer;

                if (++failures <= kMaxMeshFailuresShown)
                    std::fprintf(stderr, "tree query, line %d: exe %s triangles, engine %zu\n", lineNo,
                                 sections[1][0].c_str(), got.size());
            }
        } else if (kind == "W") {
            // W <id> <origin 3> <direction 3> <length> <extents 3> <scale 3> <limit> | <count> <triangle indices>
            auto found = meshes.find(u32(std::stoul(sections[0][1])));

            if (found == meshes.end() || sections.size() != 2 || sections[0].size() != kSegmentQueryHeadWords ||
                sections[1].empty()) {
                std::fprintf(stderr, "motion mesh: bad segment line %d\n", lineNo);
                return 2;
            }

            const LyN::MotionLibrary::MeshTree* tree = found->second.data->tree();
            auto vec3 = [&](size_t i) {
                return Gear::Vec3{asFloat(sections[0][i]), asFloat(sections[0][i + 1]), asFloat(sections[0][i + 2])};
            };

            const u32 limit = u32(std::stoul(sections[0][15]));
            std::vector<u16> got(limit + 1);

            got.resize(tree ? tree->querySegment(vec3(2), vec3(5), asFloat(sections[0][8]), vec3(9), vec3(12), limit,
                                                 got.data())
                            : 0);
            bool ok = got.size() == std::stoul(sections[1][0]) && sections[1].size() == got.size() + 1;

            for (size_t i = 0; ok && i < got.size(); i++) ok = std::stoul(sections[1][i + 1]) == got[i];

            ++segments;

            if (!ok) {
                ++segmentsDiffer;

                if (++failures <= kMaxMeshFailuresShown)
                    std::fprintf(stderr, "segment query, line %d: exe %s triangles, engine %zu\n", lineNo,
                                 sections[1][0].c_str(), got.size());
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

int motionIgnoreCheck() {
    LyN::Motion::Physics physics;
    LyN::Physics::Queries queries;
    physics.queries = &queries;
    LyN::Motion::Physics::setInstance(&physics);

    LyN::Motion::PhysicsWorld& world = physics.world(0);
    world.library().setGravity({0, 0, 0});

    const f32 dt = 1.0f / 60.0f;
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f};
    const Gear::Vec3 small{0.4f, 0.4f, 0.4f};

    // A door body released while a zombie's body overlaps it: keyframed, then dynamic. The zombie's
    // moves away along x at 1 m/s, its box meeting the door's until it has cleared it
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kBoxQueryFlags);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kBoxQueryFlags);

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
        const Gear::Vec3 doorVelocity = door.body->linearVelocity();
        expect("overlapping, the door isn't pushed (v = 0)",
               std::fabs(doorVelocity.x) < kStillSpeed && std::fabs(doorVelocity.y) < kStillSpeed);

        // The post-frame's re-test lets the pair go once the zombie's box has cleared the door's
        int cleared = -1;

        for (int frame = 0; frame < kClearFrames && cleared < 0; frame++) {
            world.step(dt);

            if (world.disabledPairs().empty()) cleared = frame;
        }

        expect("the pair is let go once apart", cleared > 0 && !world.pairDisabled(*door.body, *zombie.body));
        std::printf("  (let go after %d more frames, the zombie at x = %.3f)\n", cleared,
                    double(zombie.body->library().transform().t.x));

        // Apart, they collide again: the zombie sent back at the door pushes it
        zombie.body->setLinearVelocity({-3, 0, 0}, true);

        for (int frame = 0; frame < kPushFrames; frame++) world.step(dt);

        expect("apart, they collide again (the door is pushed)", door.body->linearVelocity().x < kPushedBackSpeed);
    }

    // The same without the .mtn flag: the bodies overlap and the contact pushes them apart
    {
        Prop door = makeProp("door", half, {0, 0, 5}, false, kBoxQueryFlags);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kBoxQueryFlags);

        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("without the flag nothing is recorded", world.disabledPairs().empty());
        world.step(dt);
        world.step(dt);
        expect("... and the overlap is pushed apart", door.body->linearVelocity().x < kPushedApartSpeed);
    }

    // Switching collision detection on over a body: its shapes' detection off (a ragdoll before its
    // release), the zombie overlapping, then on
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kBoxQueryFlags);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kBoxQueryFlags);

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
        Prop part = makeProp("ragdoll part", small, {0.7f, 0, 5}, false, kRagdollQueryFlags);
        Prop door = makeProp("door", half, {0, 0, 5}, true, kBoxQueryFlags);

        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a shape answering only 0x20000 isn't asked for", world.disabledPairs().empty());
        door.body->shapes().front()->setGroup(kRagdollGroup, false);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a body with a shape in group 12 asks for it too", world.disabledPairs().size() == 1);
    }

    LyN::Motion::Physics::setInstance(nullptr);

    return failures ? 1 : 0;
}

}  // namespace Host::Tools
