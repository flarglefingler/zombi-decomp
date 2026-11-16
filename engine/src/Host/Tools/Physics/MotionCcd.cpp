#include "Tools/Physics/MotionCcd.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "MotionLibrary/body.h"
#include "MotionLibrary/Queries/CcdPass.h"
#include "MotionLibrary/Entity.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/world.h"
#include "MotionLibrary/Joints/joint_ccd.h"
#include "MotionLibrary/Queries/box_descriptor.h"
#include "MotionLibrary/Queries/contact_box.h"
#include "MotionLibrary/Queries/contact_query.h"
#include "MotionLibrary/Joints/joint_rows.h"
#include "MotionLibrary/Queries/contact_mesh.h"
#include "MotionLibrary/Queries/contact_shapes.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Solver/solver_rows.h"

namespace Host::Tools {

namespace {

using Tokens = std::vector<std::string>;

u32 bitsOf(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }
f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(bitsOf(hex)); }
u32 bits(f32 v) { return std::bit_cast<u32>(v); }

LyN::MotionLibrary::Transform readTransform(const Tokens& t, size_t at) {
    auto v = [&](size_t i) {
        return LyN::MotionLibrary::Vec3{asFloat(t[at + i]), asFloat(t[at + i + 1]), asFloat(t[at + i + 2])};
    };
    LyN::MotionLibrary::Transform f;
    f.x = v(0), f.y = v(4), f.z = v(8), f.t = v(12);
    return f;
}

LyN::MotionLibrary::V4 readV4(const Tokens& t, size_t at) {
    return {asFloat(t[at]), asFloat(t[at + 1]), asFloat(t[at + 2]), asFloat(t[at + 3])};
}

LyN::MotionLibrary::Vec3 readVec3(const Tokens& t, size_t at) {
    return {asFloat(t[at]), asFloat(t[at + 1]), asFloat(t[at + 2])};
}

// The expected words after the bar, 'XXXXXXXX' where the exe left its fill. Compares the engine's
// words with the expected ones, skipping the fill; returns the number of differing words
size_t compare(const char* what, size_t line, const Tokens& expected, size_t from, const std::vector<u32>& got) {
    size_t bad = 0;
    for (size_t i = 0; i < got.size() && from + i < expected.size(); i++) {
        if (expected[from + i] == "XXXXXXXX") continue;
        if (bitsOf(expected[from + i]) == got[i]) continue;
        if (bad++ < 3)
            std::printf("  %s line %zu word %zu: engine %08X exe %s\n", what, line, i, got[i],
                        expected[from + i].c_str());
    }

    return bad;
}

std::vector<u32> words(std::initializer_list<LyN::MotionLibrary::V4> vs) {
    std::vector<u32> w;
    for (const LyN::MotionLibrary::V4& v : vs) w.insert(w.end(), {bits(v.x), bits(v.y), bits(v.z), bits(v.w)});
    return w;
}

void setBody(LyN::MotionLibrary::Body& b, const LyN::MotionLibrary::Transform& t) { b.setTransform(t); }

// row <invH> <pen> <n2> <n3> <slot> <A: slot frame16 com4 v4 w4> <B: kind slot frame16 com4 v4 w4> <pA4 pB4 n4> | ...
size_t checkRow(const Tokens& t, size_t line) {
    const f32 invH = asFloat(t[1]), pen = asFloat(t[2]);
    const u32 slot0 = u32(std::strtoul(t[5].c_str(), nullptr, 10));
    size_t i = 6;
    LyN::MotionLibrary::RigidBody a;

    a.islandSlot = u16(std::strtoul(t[i++].c_str(), nullptr, 10));
    setBody(a, readTransform(t, i));
    i += 16;
    a.setLocalCenterOfMass(readVec3(t, i));
    i += 4;
    a.linearVelocity = readVec3(t, i);
    i += 4;
    a.angularVelocity = readVec3(t, i);
    i += 4;
    const bool bMoves = std::strtoul(t[i++].c_str(), nullptr, 16) == 0x8002;
    const u16 slotB = u16(std::strtoul(t[i++].c_str(), nullptr, 10));
    std::unique_ptr<LyN::MotionLibrary::Body> b;

    if (bMoves)
        b = std::make_unique<LyN::MotionLibrary::RigidBody>();
    else
        b = std::make_unique<LyN::MotionLibrary::Body>(LyN::MotionLibrary::Body::kStatic);
    b->islandSlot = slotB;
    setBody(*b, readTransform(t, i));
    i += 16;
    LyN::MotionLibrary::V4 pA, pB, n;
    if (bMoves) {
        auto& rb = static_cast<LyN::MotionLibrary::RigidBody&>(*b);
        rb.setLocalCenterOfMass(readVec3(t, i));
        i += 4;
        rb.linearVelocity = readVec3(t, i);
        i += 4;
        rb.angularVelocity = readVec3(t, i);
        i += 4;
    } else {
        i += 12;
    }

    pA = readV4(t, i);
    pB = readV4(t, i + 4);
    n = readV4(t, i + 8);
    i += 12;

    // after the bar: the counters and the row
    const size_t bar = i;
    LyN::MotionLibrary::CcdConstraint c(a, *b, {0, 0, 0}, {0, 0, 1}, 0.0f);
    if (c.bodyA != &a) {
        std::printf("  row line %zu: the pair is not in the pass' order\n", line);
        return 1;
    }

    c.pointA = pA;
    c.pointB = pB;
    c.normal = n;
    LyN::MotionLibrary::SolverState s;
    s.nextSlot = slot0;
    s.lambda.resize(slot0);
    LyN::MotionLibrary::SolverRows rows;
    LyN::MotionLibrary::JointRowContext jc{s, rows, invH, 1.0f / invH, LyN::MotionLibrary::V4::splat(0.4f), pen};
    c.setupRows(jc);
    size_t bad = 0;
    std::vector<u32> got;

    if (bMoves) {
        const LyN::MotionLibrary::NormalRow2& r = rows.ccd2.front();
        got = {u32(r.body) | (u32(r.other) << 16), r.slot, 0, 0};
        const auto w1 = words({r.bias, r.jl, r.jaA, LyN::MotionLibrary::V4{}, LyN::MotionLibrary::V4{}, r.jaB});
        got.insert(got.end(), w1.begin(), w1.begin() + 4);   // +0x10 bias
        got.insert(got.end(), w1.begin() + 4, w1.begin() + 8);   // +0x20 Jl
        got.insert(got.end(), w1.begin() + 8, w1.begin() + 12);  // +0x30 JaA
        got.insert(got.end(), 4, 0u);                            // +0x40 (the effective mass, made later)
        got.insert(got.end(), {r.patch ? 1u : 0u, 0u, 0u, 0u});  // +0x50 the patch pointer, +0x54
        got.insert(got.end(), w1.begin() + 20, w1.begin() + 24);  // +0x60 JaB
    } else {
        const LyN::MotionLibrary::NormalRow& r = rows.ccd.front();
        got = {u32(r.body) | (u32(r.other) << 16), r.slot, 0, 0};
        const auto w1 = words({r.bias, r.jl, r.ja});
        got.insert(got.end(), w1.begin(), w1.end());
        got.insert(got.end(), 4, 0u);
        got.insert(got.end(), {r.patch ? 1u : 0u, 0u, 0u, 0u});
    }

    // t[bar] is the bar, then n2', n3', slot' (the next λ block), the words
    if (std::strtoul(t[bar + 3].c_str(), nullptr, 10) != s.nextSlot) bad++;
    bad += compare("row", line, t, bar + 4, got);
    return bad;
}

// ctor <fa16> <fb16> <P4 N4 d firstIsA hitMoves> | <pA4> <pB4> <n4>
size_t checkCtor(const Tokens& t, size_t line) {
    const LyN::MotionLibrary::Transform fa = readTransform(t, 1), fb = readTransform(t, 17);
    const LyN::MotionLibrary::Vec3 P = readVec3(t, 33), N = readVec3(t, 37);
    const f32 d = asFloat(t[41]);
    const bool firstIsA = t[42] == "1", hitMoves = t[43] == "1";

    // The bodies' serials are their creation order: the lower is the pair's A when both move
    std::unique_ptr<LyN::MotionLibrary::Body> hit, body;
    auto makeHit = [&] {
        hit = hitMoves ? std::unique_ptr<LyN::MotionLibrary::Body>(new LyN::MotionLibrary::RigidBody())
                       : std::make_unique<LyN::MotionLibrary::Body>(LyN::MotionLibrary::Body::kStatic);
    };

    if (firstIsA) {
        body = std::make_unique<LyN::MotionLibrary::RigidBody>();
        makeHit();
    } else {
        makeHit();
        body = std::make_unique<LyN::MotionLibrary::RigidBody>();
    }

    body->setTransform(fa);
    hit->setTransform(fb);
    LyN::MotionLibrary::CcdConstraint c(*body, *hit, P, N, d);
    const std::vector<u32> got = words({c.pointA, c.pointB, c.normal});

    return compare("ctor", line, t, 45, got);
}

// rs/rc/rb <target params> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>
size_t checkContact(const Tokens& t, size_t line) {
    size_t i = 1;
    std::unique_ptr<LyN::MotionLibrary::Shape> target;
    if (t[0] == "rs") {
        target = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(t[i]));
        i += 1;
    } else if (t[0] == "rc") {
        target = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(asFloat(t[i]), asFloat(t[i + 1]));
        i += 2;
    } else {
        target = std::make_unique<LyN::MotionLibrary::ShapeBox>(
            LyN::MotionLibrary::Vec3{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])});
        i += 3;
    }

    const bool sphere = t[i] == "s";
    const size_t queryAt = i;
    i += sphere ? 6 : 10;
    const LyN::MotionLibrary::CastMotion motion{
        LyN::MotionLibrary::V4{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2]), 0.0f}, asFloat(t[i + 3])};
    i += 4;
    std::vector<LyN::MotionLibrary::Contact> out;
    if (sphere)
        LyN::MotionLibrary::contactsSphere(*target, readV4(t, queryAt + 1), asFloat(t[queryAt + 5]), motion, out);
    else
        LyN::MotionLibrary::contactsCapsule(*target, readV4(t, queryAt + 1), readV4(t, queryAt + 5),
                                            asFloat(t[queryAt + 9]), motion, out);

    // t[i] is the bar, then the count and the words
    const size_t count = std::strtoul(t[i + 1].c_str(), nullptr, 10);
    if (count != out.size()) {
        std::printf("  %s line %zu: engine %zu contacts, exe %zu\n", t[0].c_str(), line, out.size(), count);
        return 1;
    }

    size_t bad = 0;
    for (size_t k = 0; k < out.size(); k++) {
        const LyN::MotionLibrary::Contact& c = out[k];
        const std::vector<u32> got = {bits(c.normal.x), bits(c.normal.y), bits(c.normal.z), bits(c.separation),
                                      bits(c.pointA.x), bits(c.pointA.y), bits(c.pointA.z), 0,
                                      bits(c.pointB.x), bits(c.pointB.y), bits(c.pointB.z), 0};

        bad += compare(t[0].c_str(), line, t, i + 2 + 12 * k, got);
    }

    return bad;
}

// rt <v0 v1 v2: 12 floats> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>
size_t checkTriangle(const Tokens& t, size_t line) {
    const LyN::MotionLibrary::V4 tri[3] = {readV4(t, 1), readV4(t, 5), readV4(t, 9)};
    size_t i = 13;
    const bool sphere = t[i] == "s";
    const size_t queryAt = i;

    i += sphere ? 6 : 10;
    const LyN::MotionLibrary::CastMotion motion{
        LyN::MotionLibrary::V4{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2]), 0.0f}, asFloat(t[i + 3])};
    i += 4;
    std::vector<LyN::MotionLibrary::Contact> out;
    if (sphere)
        LyN::MotionLibrary::contactsSphereTriangle(tri, readV4(t, queryAt + 1), asFloat(t[queryAt + 5]), motion, out);
    else
        LyN::MotionLibrary::contactsCapsuleTriangle(tri, readV4(t, queryAt + 1), readV4(t, queryAt + 5),
                                                    asFloat(t[queryAt + 9]), motion, out);
    const size_t count = std::strtoul(t[i + 1].c_str(), nullptr, 10);
    if (count != out.size()) {
        std::printf("  rt line %zu: engine %zu contacts, exe %zu\n", line, out.size(), count);
        return 1;
    }

    size_t bad = 0;
    for (size_t k = 0; k < out.size(); k++) {
        const LyN::MotionLibrary::Contact& c = out[k];
        const std::vector<u32> got = {bits(c.normal.x), bits(c.normal.y), bits(c.normal.z), bits(c.separation),
                                      bits(c.pointA.x), bits(c.pointA.y), bits(c.pointA.z), 0,
                                      bits(c.pointB.x), bits(c.pointB.y), bits(c.pointB.z), 0};

        bad += compare("rt", line, t, i + 2 + 12 * k, got);
    }

    return bad;
}

// The contacts after the bar (the count, then 12 words per contact) against the engine's
size_t compareContacts(const char* what, size_t line, const Tokens& t, size_t bar,
                       const std::vector<LyN::MotionLibrary::Contact>& out) {
    const size_t count = std::strtoul(t[bar + 1].c_str(), nullptr, 10);
    if (count != out.size()) {
        std::printf("  %s line %zu: engine %zu contacts, exe %zu\n", what, line, out.size(), count);
        return 1;
    }

    size_t bad = 0;
    for (size_t k = 0; k < out.size(); k++) {
        const LyN::MotionLibrary::Contact& c = out[k];
        const std::vector<u32> got = {bits(c.normal.x), bits(c.normal.y), bits(c.normal.z), bits(c.separation),
                                      bits(c.pointA.x), bits(c.pointA.y), bits(c.pointA.z), 0,
                                      bits(c.pointB.x), bits(c.pointB.y), bits(c.pointB.z), 0};

        bad += compare(what, line, t, bar + 2 + 12 * k, got);
    }

    return bad;
}

// The box cast's five vectors at t[at]: the axes, the centre, the half extents (20 floats)
LyN::MotionLibrary::BoxCast readBoxCast(const Tokens& t, size_t at) {
    return {readV4(t, at), readV4(t, at + 4), readV4(t, at + 8), readV4(t, at + 12), readV4(t, at + 16)};
}

// The hull the points at t[at] make (`count` of them: x y z), through the engine's quickhull and shape
std::unique_ptr<LyN::MotionLibrary::ShapeConvex> readHull(const Tokens& t, size_t at, size_t count) {
    std::vector<LyN::MotionLibrary::Vec3> pts;
    for (size_t i = 0; i < count; i++) pts.push_back(readVec3(t, at + 3 * i));
    return LyN::MotionLibrary::ShapeConvex::build(pts.data(), u32(pts.size()), std::bit_cast<f32>(0x3CF5C28Fu));
}

// rx <s R | c H R | b hx hy hz> <box: 20 floats> | <count> <12 words per contact>
size_t checkBoxCast(const Tokens& t, size_t line) {
    size_t i = 2;
    std::unique_ptr<LyN::MotionLibrary::Shape> target;
    if (t[1] == "s") {
        target = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(t[i]));
        i += 1;
    } else if (t[1] == "c") {
        target = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(asFloat(t[i]), asFloat(t[i + 1]));
        i += 2;
    } else {
        target = std::make_unique<LyN::MotionLibrary::ShapeBox>(readVec3(t, i));
        i += 3;
    }

    const LyN::MotionLibrary::BoxCast box = readBoxCast(t, i);
    i += 20;
    std::vector<LyN::MotionLibrary::Contact> out;
    LyN::MotionLibrary::contactsBox(*target, box, LyN::MotionLibrary::CastMotion{}, out);

    return compareContacts("rx", line, t, i, out);
}

// rxt <v0 v1 v2: 12 floats> <box: 20 floats> | <count> <12 words per contact>
size_t checkBoxTriangle(const Tokens& t, size_t line) {
    const LyN::MotionLibrary::V4 tri[3] = {readV4(t, 1), readV4(t, 5), readV4(t, 9)};
    const LyN::MotionLibrary::BoxCast box = readBoxCast(t, 13);
    std::vector<LyN::MotionLibrary::Contact> out;

    LyN::MotionLibrary::contactsBoxTriangle(tri, box, LyN::MotionLibrary::CastMotion{}, out);
    return compareContacts("rxt", line, t, 33, out);
}

// rh <N> <N points> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>: a sphere or a capsule
// against a convex hull
size_t checkHullCast(const Tokens& t, size_t line) {
    const size_t n = std::strtoul(t[1].c_str(), nullptr, 10);
    const std::unique_ptr<LyN::MotionLibrary::ShapeConvex> hull = readHull(t, 2, n);
    if (!hull) {
        std::printf("  rh line %zu: the engine's quickhull fails where the exe's didn't\n", line);
        return 1;
    }

    size_t i = 2 + 3 * n;
    const bool sphere = t[i] == "s";
    const size_t queryAt = i;

    i += sphere ? 6 : 10;
    const LyN::MotionLibrary::CastMotion motion{
        LyN::MotionLibrary::V4{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2]), 0.0f}, asFloat(t[i + 3])};
    i += 4;
    std::vector<LyN::MotionLibrary::Contact> out;
    if (sphere)
        LyN::MotionLibrary::contactsSphere(*hull, readV4(t, queryAt + 1), asFloat(t[queryAt + 5]), motion, out);
    else
        LyN::MotionLibrary::contactsCapsule(*hull, readV4(t, queryAt + 1), readV4(t, queryAt + 5),
                                            asFloat(t[queryAt + 9]), motion, out);

    return compareContacts("rh", line, t, i, out);
}

// rhx <N> <N points> <box: 20 floats> | <count> <12 words per contact>
size_t checkHullBox(const Tokens& t, size_t line) {
    const size_t n = std::strtoul(t[1].c_str(), nullptr, 10);
    const std::unique_ptr<LyN::MotionLibrary::ShapeConvex> hull = readHull(t, 2, n);
    if (!hull) {
        std::printf("  rhx line %zu: the engine's quickhull fails where the exe's didn't\n", line);
        return 1;
    }

    const size_t i = 2 + 3 * n;
    std::vector<LyN::MotionLibrary::Contact> out;
    LyN::MotionLibrary::contactsBox(*hull, readBoxCast(t, i), LyN::MotionLibrary::CastMotion{}, out);
    return compareContacts("rhx", line, t, i + 20, out);
}

// rd <frame: 16 floats> <he3> <dir3> <length> <shape frame: 16 floats> | <31 words> <31 words>: the box
// descriptor (0x87CD10) and the same in a shape's frame (0x8E1690), the words from the record's +0x68
size_t checkBoxDescriptor(const Tokens& t, size_t line) {
    const LyN::MotionLibrary::Transform frame = readTransform(t, 1);
    const LyN::MotionLibrary::Vec3 he = readVec3(t, 17), dir = readVec3(t, 20);
    const f32 length = asFloat(t[23]);
    const LyN::MotionLibrary::Transform shape = readTransform(t, 24);

    auto words31 = [](const LyN::MotionLibrary::BoxDescriptor& d) {
        std::vector<u32> w(31, 0);
        auto put = [&](size_t at, LyN::MotionLibrary::Vec3 v) {
            w[at] = bits(v.x), w[at + 1] = bits(v.y), w[at + 2] = bits(v.z);
        };
        put(0, d.dir);
        w[3] = bits(d.length);
        put(6, d.x);
        put(10, d.y);
        put(14, d.z);
        put(18, d.centre);
        put(22, d.halfExtents);
        put(25, d.boxMin);
        put(28, d.boxMax);

        return w;
    };

    const LyN::MotionLibrary::BoxDescriptor d = LyN::MotionLibrary::boxDescriptor(frame, he, dir, length);
    size_t bad = compare("rd", line, t, 41, words31(d));
    bad += compare("rd (in a frame)", line, t, 41 + 31, words31(LyN::MotionLibrary::boxDescriptorIn(d, shape)));
    return bad;
}

// pass <h> <v3> <body frame: 16 floats> <n> n x (<s|c|b> <p3> <has local> <local: 16 floats> <flag 0x10>
// <group lo hi> <rules lo hi> <local group> <local rules> <material masks: 4 words>) | <count> then per query
// <s|c|b> <the 16-word filter block> <the descriptor's words>: what 0x90E760 pushes for a body of the CCD set
// (the walk's gates, the descriptors, the filter blocks), the engine's CcdPass::casts against it
size_t checkPass(const Tokens& t, size_t line) {
    const f32 h = asFloat(t[1]);
    LyN::MotionLibrary::RigidBody rb;
    rb.setTransform(readTransform(t, 5));
    rb.linearVelocity = readVec3(t, 2);
    const size_t n = std::strtoul(t[21].c_str(), nullptr, 10);
    std::vector<std::unique_ptr<LyN::MotionLibrary::Material>> materials;
    size_t i = 22;

    for (size_t k = 0; k < n; k++) {
        const std::string kind = t[i];
        std::unique_ptr<LyN::MotionLibrary::Shape> shape;
        if (kind == "s")
            shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(asFloat(t[i + 1]));
        else if (kind == "c")
            shape = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(asFloat(t[i + 1]), asFloat(t[i + 2]));
        else
            shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(readVec3(t, i + 1));
        const bool hasLocal = t[i + 4] == "1";
        const LyN::MotionLibrary::Transform local =
            hasLocal ? readTransform(t, i + 5) : LyN::MotionLibrary::Transform{};
        const bool flag10 = t[i + 21] == "1";
        const u64 group = u64(bitsOf(t[i + 22])) | u64(bitsOf(t[i + 23])) << 32;
        const u64 rules = u64(bitsOf(t[i + 24])) | u64(bitsOf(t[i + 25])) << 32;
        auto material = std::make_unique<LyN::MotionLibrary::Material>();

        material->group = u64(bitsOf(t[i + 28])) | u64(bitsOf(t[i + 29])) << 32;
        material->rules = u64(bitsOf(t[i + 30])) | u64(bitsOf(t[i + 31])) << 32;
        shape->material = material.get();
        materials.push_back(std::move(material));
        const u32 index = rb.addShape(std::move(shape), local);
        LyN::MotionLibrary::ShapeEntry& e = rb.entries()[index];
        e.group = group;
        e.rules = rules;
        e.localGroup = bitsOf(t[i + 26]);
        e.localRules = bitsOf(t[i + 27]);
        e.flags = u8(flag10 ? (e.flags | LyN::MotionLibrary::ShapeEntry::Flag10)
                            : (e.flags & ~LyN::MotionLibrary::ShapeEntry::Flag10));
        i += 32;
    }

    const std::vector<LyN::MotionLibrary::ContactQuery> casts = LyN::MotionLibrary::CcdPass::casts(rb, h);

    // t[i] is the bar
    const size_t count = std::strtoul(t[i + 1].c_str(), nullptr, 10);
    if (count != casts.size()) {
        std::printf("  pass line %zu: engine %zu queries, exe %zu\n", line, casts.size(), count);
        return 1;
    }

    size_t at = i + 2, bad = 0;
    for (const LyN::MotionLibrary::ContactQuery& q : casts) {
        const char kind = t[at][0];
        const char mine = q.kind == LyN::MotionLibrary::ContactQuery::Kind::Sphere
                              ? 's'
                              : (q.kind == LyN::MotionLibrary::ContactQuery::Kind::Capsule ? 'c' : 'b');

        if (kind != mine) {
            std::printf("  pass line %zu: engine queued a %c, exe a %c\n", line, mine, kind);
            return 1;
        }

        // the filter block: +0 the flags, +8 / +0x10 the group and rules, +0x18 / +0x1C the local ones,
        // +0x20 the cast material's group and rules
        std::vector<u32> block(16, 0);
        block[0] = 0x80000004u;
        block[2] = u32(q.masks.group), block[3] = u32(q.masks.group >> 32);
        block[4] = u32(q.masks.rules), block[5] = u32(q.masks.rules >> 32);
        block[6] = q.masks.localGroup, block[7] = q.masks.localRules;
        block[8] = u32(q.material->group), block[9] = u32(q.material->group >> 32);
        block[10] = u32(q.material->rules), block[11] = u32(q.material->rules >> 32);
        bad += compare("pass filter", line, t, at + 1, block);
        auto put = [](std::vector<u32>& w, size_t k, LyN::MotionLibrary::Vec3 v) {
            w[k] = bits(v.x), w[k + 1] = bits(v.y), w[k + 2] = bits(v.z);
        };

        std::vector<u32> d;
        if (q.kind == LyN::MotionLibrary::ContactQuery::Kind::Sphere) {
            d.assign(16, 0);
            put(d, 2, q.sphere.dir), d[5] = bits(q.sphere.length), d[6] = bits(q.sphere.radius);
            put(d, 7, q.sphere.centre), put(d, 10, q.sphere.boxMin), put(d, 13, q.sphere.boxMax);
        } else if (q.kind == LyN::MotionLibrary::ContactQuery::Kind::Capsule) {
            d.assign(20, 0);
            put(d, 2, q.capsule.dir), d[5] = bits(q.capsule.length), put(d, 6, q.capsule.centre);
            put(d, 9, q.capsule.axis), d[12] = bits(q.capsule.halfLength), d[13] = bits(q.capsule.radius);
            put(d, 14, q.capsule.boxMin), put(d, 17, q.capsule.boxMax);
        } else {
            d.assign(34, 0);
            put(d, 2, q.box.dir), d[5] = bits(q.box.length), put(d, 8, q.box.x), put(d, 12, q.box.y);
            put(d, 16, q.box.z), put(d, 20, q.box.centre), put(d, 24, q.box.halfExtents);
            put(d, 27, q.box.boxMin), put(d, 30, q.box.boxMax);
        }

        bad += compare("pass descriptor", line, t, at + 17, d);
        at += 17 + d.size();
    }

    return bad;
}

}  // namespace

int motionCcdCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "no %s\n", file);
        return 2;
    }

    std::string text;
    size_t line = 0, cases = 0, failures = 0, rows = 0, ctors = 0, contacts = 0, boxes = 0, hulls = 0, passes = 0;
    while (std::getline(in, text)) {
        line++;
        std::istringstream words(text);
        Tokens t;
        for (std::string w; words >> w;) t.push_back(w);
        if (t.empty()) continue;
        cases++;
        size_t bad = 0;
        if (t[0] == "row") {
            bad = checkRow(t, line), rows++;
        } else if (t[0] == "ctor") {
            bad = checkCtor(t, line), ctors++;
        } else if (t[0] == "rs" || t[0] == "rc" || t[0] == "rb") {
            bad = checkContact(t, line), contacts++;
        } else if (t[0] == "rt") {
            bad = checkTriangle(t, line), contacts++;
        } else if (t[0] == "rx") {
            bad = checkBoxCast(t, line), boxes++;
        } else if (t[0] == "rxt") {
            bad = checkBoxTriangle(t, line), boxes++;
        } else if (t[0] == "pass") {
            bad = checkPass(t, line), passes++;
        } else if (t[0] == "rd") {
            bad = checkBoxDescriptor(t, line), boxes++;
        } else if (t[0] == "rh") {
            bad = checkHullCast(t, line), hulls++;
        } else if (t[0] == "rhx") {
            bad = checkHullBox(t, line), hulls++;
        } else {
            std::printf("  line %zu: unknown routine %s\n", line, t[0].c_str());
            bad = 1;
        }

        if (bad) failures++;
    }

    std::printf("motion ccd: %zu cases (%zu rows, %zu constructors, %zu round-shape contact queries, %zu box casts and "
                "descriptors, %zu casts against convex hulls, %zu passes over a body), %zu differ\n",
                cases, rows, ctors, contacts, boxes, hulls, passes, failures);
    return failures ? 1 : 0;
}

namespace {
// --motion-ccd-world: a fast small body (a grenade's capsule, a flare's, a sphere, a hat's box) shot at a
// thin wall in a library world of its own, with the .mtn shape flag 0x4 (the entry's bit 0x10: the CCD
// pass casts it) and without. The wall is a 1 cm box or a two-triangle plane; the body moves 0.33 m a
// substep, so the contacts alone let it through. With the flag the pass's constraint holds it at the
// wall.
struct Shot {
    const char* name;
    enum Kind { kSphere, kCapsule, kBox } kind;
    bool meshWall;     // else a box
    f32 speed;
    bool leaning;      // the capsule's axis along the wall's normal, else across it; a box turned 30 degrees
};

struct ShotResult {
    f32 furthest = 0, last = 0;
    size_t constraints = 0;  // steps in which the pass made a constraint
};

ShotResult fire(const Shot& s, bool flagged) {
    LyN::MotionLibrary::World world("ccd shot");
    world.setGravity({0, 0, 0});
    LyN::MotionLibrary::Entity wallEntity("wall"), shotEntity("shot");
    LyN::MotionLibrary::Body wall(LyN::MotionLibrary::Body::kStatic);
    std::shared_ptr<const LyN::MotionLibrary::MeshData> mesh;

    if (s.meshWall) {
        mesh = std::make_shared<LyN::MotionLibrary::MeshData>(
            std::vector<LyN::MotionLibrary::Vec3>{{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}},
            std::vector<u16>{0, 1, 2, 0, 2, 3});
        wall.addShape(std::make_unique<LyN::MotionLibrary::ShapeMesh>(mesh), LyN::MotionLibrary::Transform{});
    } else {
        wall.addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(LyN::MotionLibrary::Vec3{0.005f, 1, 1}),
                      LyN::MotionLibrary::Transform{});
        LyN::MotionLibrary::Transform t;
        t.t = {1, 0, 0};
        wall.setTransform(t);
    }

    LyN::MotionLibrary::RigidBody shot;
    std::unique_ptr<LyN::MotionLibrary::Shape> shape;
    if (s.kind == Shot::kCapsule)
        shape = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.1f, 0.08f);
    else if (s.kind == Shot::kBox)
        shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(
            LyN::MotionLibrary::Vec3{0.11f, 0.11f, 0.11f});  // a hat's box (ChGen_*_Hat00)
    else
        shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(0.08f);
    shot.addShape(std::move(shape), LyN::MotionLibrary::Transform{});
    LyN::MotionLibrary::Transform start;
    if (s.kind == Shot::kCapsule && s.leaning) {  // the axis (local Y) along +X
        start.x = {0, -1, 0};
        start.y = {1, 0, 0};
    } else if (s.kind == Shot::kBox && s.leaning) {  // turned 30 degrees about Z
        start.x = {0.8660254f, 0.5f, 0};
        start.y = {-0.5f, 0.8660254f, 0};
    }

    shot.setTransform(start);
    shot.linearVelocity = {s.speed, 0, 0};
    if (flagged) {
        shot.entries()[0].flags |= LyN::MotionLibrary::ShapeEntry::Flag10;
        shot.updateCcd();
    }

    wallEntity.addBody(wall);
    shotEntity.addBody(shot);
    world.addEntity(wallEntity);
    world.addEntity(shotEntity);
    ShotResult r;
    for (int i = 0; i < 90; i++) {
        world.step(1.0f / 120.0f);
        r.furthest = std::max(r.furthest, shot.transform().t.x);
    }

    r.last = shot.transform().t.x;
    world.removeEntity(shotEntity);
    world.removeEntity(wallEntity);
    shotEntity.removeBody(shot);
    wallEntity.removeBody(wall);

    return r;
}

}  // namespace

int motionCcdWorld() {
    const Shot shots[] = {
        {"capsule across a box wall", Shot::kCapsule, false, 40.0f, false},
        {"capsule along its axis into a box wall", Shot::kCapsule, false, 40.0f, true},
        {"capsule across a mesh wall", Shot::kCapsule, true, 40.0f, false},
        {"capsule along its axis into a mesh wall", Shot::kCapsule, true, 40.0f, true},
        {"sphere into a box wall", Shot::kSphere, false, 40.0f, false},
        {"sphere into a mesh wall", Shot::kSphere, true, 40.0f, false},
        {"a fast capsule (80 m/s) into a box wall", Shot::kCapsule, false, 80.0f, false},
        {"a hat's box into a box wall", Shot::kBox, false, 40.0f, false},
        {"a hat's box turned 30 degrees into a box wall", Shot::kBox, false, 40.0f, true},
        {"a hat's box into a mesh wall", Shot::kBox, true, 40.0f, false},
        {"a hat's box turned 30 degrees into a mesh wall", Shot::kBox, true, 40.0f, true},
    };
    int failures = 0;
    for (const Shot& s : shots) {
        const ShotResult without = fire(s, false);
        const ShotResult with = fire(s, true);

        // the wall is at x = 1: held, the body stays before it (its surface may sink 1 cm in, the
        // allowed penetration); not flagged, the contacts miss the wall and the body goes through (a
        // box turned 30 degrees into the plane is caught by the ordinary contacts at its centre: it
        // reaches the wall, further than the flagged one's hold)
        const bool held = with.furthest < 1.0f && with.last < 1.0f;
        const bool through =
            without.furthest > 1.2f || (s.kind == Shot::kBox && without.furthest > with.furthest + 0.05f);

        std::printf("ccd %s: flagged furthest x %.3f (end %.3f) %s; not flagged furthest x %.3f %s\n", s.name,
                    with.furthest, with.last, held ? "held" : "FAIL", without.furthest, through ? "through" : "FAIL");
        if (!held || !through) failures++;
    }

    return failures ? 1 : 0;
}

}  // namespace Host::Tools
