#include "Tools/Physics/motion_pairs.h"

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

#include "MotionLibrary/body.h"
#include "MotionLibrary/Collision/collision_dispatcher.h"
#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Entity.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/world.h"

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

}  // namespace Host::Tools
