// MotionCcd: the two checks of the MOTION library's continuous collision detection (CCD), run by zd_physics.
//
//   motionCcdCheck (--motion-ccd-check <file>): the routines of the CCD pass against the exe's own results, case by
//   case, to the bit. The file (tools/motion_ccd_golden.txt, made by tools/motion_ccd_golden.py) holds one case per
//   line: the constraint's rows and points, the round shapes' contact queries, the box casts and descriptors, the
//   casts against convex hulls and triangles, and the whole pass over a body.
//   motionCcdWorld (--motion-ccd-world): small fast bodies shot at a thin wall in a library world of their own, with
//   the CCD flag on the shape and without.
//
// Specified by docs/formats/motion_library.md 7 and docs/deviations.md T54.
// Was: motion_ccd.h / motion_ccd.cpp.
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

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/Sweeps.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/Queries/ContactQueries.h"
#include "MotionLibrary/Queries/ContactMeshQueries.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Solver/Solver.h"

namespace Host::Tools {

namespace {

namespace MotionLibrary = LyN::MotionLibrary;

using Tokens = std::vector<std::string>;

// ---- The text format of the golden file: where each case keeps its numbers ----

constexpr int kBaseDecimal = 10;
constexpr int kBaseHex = 16;

// The words the exe left unwritten in a case's expected block (the emulator's fill): never compared
constexpr char kUnwrittenWord[] = "XXXXXXXX";

// A 4x4 frame is 16 floats (x, y, z axes and the translation, four floats each: the w lanes are padding)
constexpr size_t kTransformWords = 16;

// A vector is stored as four floats (x y z w); a point of a hull as three (x y z)
constexpr size_t kVectorWords = 4;
constexpr size_t kPointWords = 3;

// A triangle is three vectors (v0 v1 v2)
constexpr size_t kTriangleWords = 12;

// A box cast is five vectors: the three axes, the centre, the half extents (BoxCast)
constexpr size_t kBoxCastWords = 20;

// A contact is twelve words: normal + separation, point A + 0, point B + 0 (Contact, 0x5C bytes in the exe)
constexpr size_t kContactWords = 12;

// A query on a round shape: `s <centre: 4> <radius>` is six tokens, `c <p0: 4> <p1: 4> <radius>` ten
constexpr size_t kSphereQueryWords = 6;
constexpr size_t kCapsuleQueryWords = 10;

// The tokens of a query after its letter: the sphere's centre / the capsule's first end, the sphere's radius / the
// capsule's second end, the capsule's radius
constexpr size_t kQueryFirstAt = 1;
constexpr size_t kQuerySecondAt = 5;
constexpr size_t kCapsuleRadiusAt = 9;

// The cast's motion after the query: <dir: 3 floats> <length>
constexpr size_t kMotionLengthAt = 3;
constexpr size_t kMotionWords = 4;

// `row <invH> <pen> <n2> <n3> <slot> ...`
constexpr size_t kRowInverseStepAt = 1;
constexpr size_t kRowPenetrationAt = 2;
constexpr size_t kRowSlotAt = 5;
constexpr size_t kRowBodyAt = 6;

// After the bar of a row case: <n2'> <n3'> <slot'> (the next lambda block), then the words
constexpr size_t kAfterBarSlotAt = 3;
constexpr size_t kAfterBarWordsAt = 4;

// The kind word of a moving rigid body in a row case (Body::kRigid); the static one is 1
constexpr unsigned long kRigidBodyKind = 0x8002;

// `ctor <fa16> <fb16> <P4 N4 d firstIsA hitMoves> | ...`
constexpr size_t kCtorFrameAAt = 1;
constexpr size_t kCtorFrameBAt = 17;
constexpr size_t kCtorPointAt = 33;
constexpr size_t kCtorNormalAt = 37;
constexpr size_t kCtorDistanceAt = 41;
constexpr size_t kCtorFirstIsAAt = 42;
constexpr size_t kCtorHitMovesAt = 43;
constexpr size_t kCtorWordsAt = 45;

// `rt <triangle> ...` and `rxt <triangle> <box> ...`
constexpr size_t kTriangleAt = 1;

// `rx <s R | c H R | b hx hy hz> <box> ...`: the shape's letter, then its numbers
constexpr size_t kBoxCastShapeAt = 2;

// `rh <N> <N points> ...` and `rhx <N> <N points> <box> ...`
constexpr size_t kHullCountAt = 1;
constexpr size_t kHullPointsAt = 2;

// The hull's tolerance (0.03f), the one the exe's quickhull is built with (0x8F5BC0, tools/motion_hull_golden.py)
constexpr f32 kHullTolerance = std::bit_cast<f32>(0x3CF5C28Fu);

// `rd <frame> <he3> <dir3> <length> <shape frame> | <31 words> <31 words>`
constexpr size_t kDescriptorFrameAt = 1;
constexpr size_t kDescriptorHalfExtentsAt = 17;
constexpr size_t kDescriptorDirectionAt = 20;
constexpr size_t kDescriptorLengthAt = 23;
constexpr size_t kDescriptorShapeFrameAt = 24;
constexpr size_t kDescriptorWordsAt = 41;

// The box descriptor's words, from the record's +0x68 (0x87CD10): dir, length, the axes, the centre, the half
// extents, the box's min and max
constexpr size_t kBoxDescriptorWords = 31;
constexpr size_t kBoxDescriptorDirectionWord = 0;
constexpr size_t kBoxDescriptorLengthWord = 3;
constexpr size_t kBoxDescriptorAxisXWord = 6;
constexpr size_t kBoxDescriptorAxisYWord = 10;
constexpr size_t kBoxDescriptorAxisZWord = 14;
constexpr size_t kBoxDescriptorCentreWord = 18;
constexpr size_t kBoxDescriptorHalfExtentsWord = 22;
constexpr size_t kBoxDescriptorMinWord = 25;
constexpr size_t kBoxDescriptorMaxWord = 28;

// `pass <h> <v3> <body frame> <n> n x (shape record) | <count> then per query ...`
constexpr size_t kPassStepAt = 1;
constexpr size_t kPassVelocityAt = 2;
constexpr size_t kPassFrameAt = 5;
constexpr size_t kPassShapeCountAt = 21;
constexpr size_t kPassShapesAt = 22;

// One shape of a pass case: <s|c|b> <p3> <has local> <local: 16 floats> <flag 0x10> <group lo hi> <rules lo hi>
// <local group> <local rules> <material masks: 4 words>
constexpr size_t kShapeRecordWords = 32;
constexpr size_t kShapeParametersAt = 1;
constexpr size_t kShapeHasLocalAt = 4;
constexpr size_t kShapeLocalAt = 5;
constexpr size_t kShapeFlag10At = 21;
constexpr size_t kShapeGroupAt = 22;
constexpr size_t kShapeRulesAt = 24;
constexpr size_t kShapeLocalGroupAt = 26;
constexpr size_t kShapeLocalRulesAt = 27;
constexpr size_t kShapeMaterialGroupAt = 28;
constexpr size_t kShapeMaterialRulesAt = 30;

// A 64-bit mask is written as two 32-bit hex words, low first
constexpr int kHighWordShift = 32;

// A body's index shares a word with its partner's in a row (low half, high half)
constexpr int kHighHalfShift = 16;

// One query of a pass case's answer: the letter, the 16-word filter block, the descriptor's words
constexpr size_t kFilterBlockWords = 16;
constexpr size_t kQueryFilterAt = 1;
constexpr size_t kQueryDescriptorAt = 17;

// The filter block (0x90E760 copies it to the query's record +0x10): +0 the flags, +8 / +0x10 the group and rules,
// +0x18 / +0x1C the local ones, +0x20 the cast material's group and rules
constexpr u32 kFilterFlags = 0x80000004u;  // the groups' rules in place of the query flags (ContactQueries.h)
constexpr size_t kFilterFlagsWord = 0;
constexpr size_t kFilterGroupWord = 2;
constexpr size_t kFilterRulesWord = 4;
constexpr size_t kFilterLocalGroupWord = 6;
constexpr size_t kFilterLocalRulesWord = 7;
constexpr size_t kFilterMaterialGroupWord = 8;
constexpr size_t kFilterMaterialRulesWord = 10;

// The descriptors of the three queries as the pass case lists them (the words from the record's +0x08): the sphere's
// (0x90E250), the capsule's (0x90E1A0) and the box's (0x90E0F0)
constexpr size_t kSphereDescriptorWords = 16;
constexpr size_t kSphereDirectionWord = 2;
constexpr size_t kSphereLengthWord = 5;
constexpr size_t kSphereRadiusWord = 6;
constexpr size_t kSphereCentreWord = 7;
constexpr size_t kSphereMinWord = 10;
constexpr size_t kSphereMaxWord = 13;

constexpr size_t kCapsuleDescriptorWords = 20;
constexpr size_t kCapsuleDirectionWord = 2;
constexpr size_t kCapsuleLengthWord = 5;
constexpr size_t kCapsuleCentreWord = 6;
constexpr size_t kCapsuleAxisWord = 9;
constexpr size_t kCapsuleHalfLengthWord = 12;
constexpr size_t kCapsuleRadiusWord = 13;
constexpr size_t kCapsuleMinWord = 14;
constexpr size_t kCapsuleMaxWord = 17;

constexpr size_t kBoxQueryDescriptorWords = 34;
constexpr size_t kBoxQueryDirectionWord = 2;
constexpr size_t kBoxQueryLengthWord = 5;
constexpr size_t kBoxQueryAxisXWord = 8;
constexpr size_t kBoxQueryAxisYWord = 12;
constexpr size_t kBoxQueryAxisZWord = 16;
constexpr size_t kBoxQueryCentreWord = 20;
constexpr size_t kBoxQueryHalfExtentsWord = 24;
constexpr size_t kBoxQueryMinWord = 27;
constexpr size_t kBoxQueryMaxWord = 30;

// ---- Reading the numbers ----

u32 bitsOfHex(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, kBaseHex)); }

f32 floatOfHex(const std::string& hex) { return std::bit_cast<f32>(bitsOfHex(hex)); }

u32 bitsOfFloat(f32 value) { return std::bit_cast<u32>(value); }

MotionLibrary::Transform readTransform(const Tokens& tokens, size_t at) {
    auto readAxis = [&](size_t offset) {
        return MotionLibrary::Vec3{floatOfHex(tokens[at + offset]), floatOfHex(tokens[at + offset + 1]),
                                   floatOfHex(tokens[at + offset + 2])};
    };

    MotionLibrary::Transform transform;
    transform.x = readAxis(0);
    transform.y = readAxis(kVectorWords);
    transform.z = readAxis(2 * kVectorWords);
    transform.t = readAxis(3 * kVectorWords);

    return transform;
}

MotionLibrary::V4 readV4(const Tokens& tokens, size_t at) {
    return {floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]), floatOfHex(tokens[at + 2]), floatOfHex(tokens[at + 3])};
}

MotionLibrary::Vec3 readVec3(const Tokens& tokens, size_t at) {
    return {floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]), floatOfHex(tokens[at + 2])};
}

// The expected words after the bar, 'XXXXXXXX' where the exe left its fill. Compares the engine's
// words with the expected ones, skipping the fill; returns the number of differing words
size_t compareWords(const char* what, size_t lineNumber, const Tokens& expected, size_t from,
                    const std::vector<u32>& got) {
    size_t differing = 0;
    for (size_t i = 0; i < got.size() && from + i < expected.size(); i++) {
        if (expected[from + i] == kUnwrittenWord) continue;
        if (bitsOfHex(expected[from + i]) == got[i]) continue;
        if (differing++ < 3)
            std::printf("  %s line %zu word %zu: engine %08X exe %s\n", what, lineNumber, i, got[i],
                        expected[from + i].c_str());
    }

    return differing;
}

std::vector<u32> wordsOf(std::initializer_list<MotionLibrary::V4> vectors) {
    std::vector<u32> words;
    for (const MotionLibrary::V4& vector : vectors)
        words.insert(words.end(),
                     {bitsOfFloat(vector.x), bitsOfFloat(vector.y), bitsOfFloat(vector.z), bitsOfFloat(vector.w)});

    return words;
}

void setBody(MotionLibrary::Body& body, const MotionLibrary::Transform& transform) { body.setTransform(transform); }

// row <invH> <pen> <n2> <n3> <slot> <A: slot frame16 com4 v4 w4> <B: kind slot frame16 com4 v4 w4> <pA4 pB4 n4> | ...
size_t checkRow(const Tokens& tokens, size_t lineNumber) {
    const f32 inverseStep = floatOfHex(tokens[kRowInverseStepAt]);
    const f32 penetration = floatOfHex(tokens[kRowPenetrationAt]);
    const u32 firstSlot = u32(std::strtoul(tokens[kRowSlotAt].c_str(), nullptr, kBaseDecimal));
    size_t at = kRowBodyAt;
    MotionLibrary::RigidBody bodyA;

    bodyA.islandSlot = u16(std::strtoul(tokens[at++].c_str(), nullptr, kBaseDecimal));
    setBody(bodyA, readTransform(tokens, at));
    at += kTransformWords;
    bodyA.setLocalCenterOfMass(readVec3(tokens, at));
    at += kVectorWords;
    bodyA.linearVelocity = readVec3(tokens, at);
    at += kVectorWords;
    bodyA.angularVelocity = readVec3(tokens, at);
    at += kVectorWords;
    const bool bodyBMoves = std::strtoul(tokens[at++].c_str(), nullptr, kBaseHex) == kRigidBodyKind;
    const u16 slotB = u16(std::strtoul(tokens[at++].c_str(), nullptr, kBaseDecimal));
    std::unique_ptr<MotionLibrary::Body> bodyB;

    if (bodyBMoves)
        bodyB = std::make_unique<MotionLibrary::RigidBody>();
    else
        bodyB = std::make_unique<MotionLibrary::Body>(MotionLibrary::Body::kStatic);
    bodyB->islandSlot = slotB;
    setBody(*bodyB, readTransform(tokens, at));
    at += kTransformWords;
    MotionLibrary::V4 pointA, pointB, normal;
    if (bodyBMoves) {
        auto& rigidB = static_cast<MotionLibrary::RigidBody&>(*bodyB);
        rigidB.setLocalCenterOfMass(readVec3(tokens, at));
        at += kVectorWords;
        rigidB.linearVelocity = readVec3(tokens, at);
        at += kVectorWords;
        rigidB.angularVelocity = readVec3(tokens, at);
        at += kVectorWords;
    } else {
        at += 3 * kVectorWords;  // a static body's centre of mass and velocities are not in the line
    }

    pointA = readV4(tokens, at);
    pointB = readV4(tokens, at + kVectorWords);
    normal = readV4(tokens, at + 2 * kVectorWords);
    at += 3 * kVectorWords;

    // after the bar: the counters and the row
    const size_t bar = at;
    MotionLibrary::CcdConstraint constraint(bodyA, *bodyB, {0, 0, 0}, {0, 0, 1}, 0.0f);
    if (constraint.bodyA != &bodyA) {
        std::printf("  row line %zu: the pair is not in the pass' order\n", lineNumber);
        return 1;
    }

    constraint.pointA = pointA;
    constraint.pointB = pointB;
    constraint.normal = normal;
    MotionLibrary::SolverState solverState;
    solverState.nextSlot = firstSlot;
    solverState.lambda.resize(firstSlot);
    MotionLibrary::SolverRows rows;

    // 0.4f: the joints' factor of the velocity pass (JointRowContext)
    MotionLibrary::JointRowContext context{
        solverState, rows, inverseStep, 1.0f / inverseStep, MotionLibrary::V4::splat(0.4f), penetration};
    constraint.setupRows(context);
    size_t differing = 0;
    std::vector<u32> got;

    if (bodyBMoves) {
        const MotionLibrary::NormalRow2& row = rows.ccd2.front();
        got = {u32(row.body) | (u32(row.other) << kHighHalfShift), row.slot, 0, 0};
        const auto rowWords = wordsOf({row.bias, row.jl, row.jaA, MotionLibrary::V4{}, MotionLibrary::V4{}, row.jaB});
        got.insert(got.end(), rowWords.begin(), rowWords.begin() + kVectorWords);                      // +0x10 bias
        got.insert(got.end(), rowWords.begin() + kVectorWords, rowWords.begin() + 2 * kVectorWords);   // +0x20 Jl
        got.insert(got.end(), rowWords.begin() + 2 * kVectorWords, rowWords.begin() + 3 * kVectorWords);  // +0x30 JaA
        got.insert(got.end(), kVectorWords, 0u);  // +0x40 (the effective mass, made later)
        got.insert(got.end(), {row.patch ? 1u : 0u, 0u, 0u, 0u});  // +0x50 the patch pointer, +0x54
        got.insert(got.end(), rowWords.begin() + 5 * kVectorWords, rowWords.begin() + 6 * kVectorWords);  // +0x60 JaB
    } else {
        const MotionLibrary::NormalRow& row = rows.ccd.front();
        got = {u32(row.body) | (u32(row.other) << kHighHalfShift), row.slot, 0, 0};
        const auto rowWords = wordsOf({row.bias, row.jl, row.ja});
        got.insert(got.end(), rowWords.begin(), rowWords.end());
        got.insert(got.end(), kVectorWords, 0u);
        got.insert(got.end(), {row.patch ? 1u : 0u, 0u, 0u, 0u});
    }

    // t[bar] is the bar, then n2', n3', slot' (the next λ block), the words
    if (std::strtoul(tokens[bar + kAfterBarSlotAt].c_str(), nullptr, kBaseDecimal) != solverState.nextSlot) differing++;
    differing += compareWords("row", lineNumber, tokens, bar + kAfterBarWordsAt, got);
    return differing;
}

// ctor <fa16> <fb16> <P4 N4 d firstIsA hitMoves> | <pA4> <pB4> <n4>
size_t checkCtor(const Tokens& tokens, size_t lineNumber) {
    const MotionLibrary::Transform frameA = readTransform(tokens, kCtorFrameAAt);
    const MotionLibrary::Transform frameB = readTransform(tokens, kCtorFrameBAt);
    const MotionLibrary::Vec3 point = readVec3(tokens, kCtorPointAt);
    const MotionLibrary::Vec3 normal = readVec3(tokens, kCtorNormalAt);
    const f32 distance = floatOfHex(tokens[kCtorDistanceAt]);
    const bool firstIsA = tokens[kCtorFirstIsAAt] == "1";
    const bool hitMoves = tokens[kCtorHitMovesAt] == "1";

    // The bodies' serials are their creation order: the lower is the pair's A when both move
    std::unique_ptr<MotionLibrary::Body> hitBody, castBody;
    auto makeHitBody = [&] {
        hitBody = hitMoves ? std::unique_ptr<MotionLibrary::Body>(new MotionLibrary::RigidBody())
                           : std::make_unique<MotionLibrary::Body>(MotionLibrary::Body::kStatic);
    };

    if (firstIsA) {
        castBody = std::make_unique<MotionLibrary::RigidBody>();
        makeHitBody();
    } else {
        makeHitBody();
        castBody = std::make_unique<MotionLibrary::RigidBody>();
    }

    castBody->setTransform(frameA);
    hitBody->setTransform(frameB);
    MotionLibrary::CcdConstraint constraint(*castBody, *hitBody, point, normal, distance);
    const std::vector<u32> got = wordsOf({constraint.pointA, constraint.pointB, constraint.normal});

    return compareWords("ctor", lineNumber, tokens, kCtorWordsAt, got);
}

// The cast's motion at tokens[at]: <dir: 3 floats> <length>
MotionLibrary::CastMotion readCastMotion(const Tokens& tokens, size_t at) {
    const MotionLibrary::CastMotion motion{
        MotionLibrary::V4{floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]), floatOfHex(tokens[at + 2]), 0.0f},
        floatOfHex(tokens[at + kMotionLengthAt])};
    return motion;
}

// The engine's contacts as the twelve words the case lists them in
std::vector<u32> contactWords(const MotionLibrary::Contact& contact) {
    return {bitsOfFloat(contact.normal.x), bitsOfFloat(contact.normal.y),
            bitsOfFloat(contact.normal.z), bitsOfFloat(contact.separation),
            bitsOfFloat(contact.pointA.x), bitsOfFloat(contact.pointA.y),
            bitsOfFloat(contact.pointA.z), 0,
            bitsOfFloat(contact.pointB.x), bitsOfFloat(contact.pointB.y),
            bitsOfFloat(contact.pointB.z), 0};
}

// (checkContact and checkTriangle keep their own copy of compareContacts' loop: calling compareContacts from them
// makes the compiler inline it into motionCcdCheck differently, which changes that function's code)
// rs/rc/rb <target params> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>
size_t checkContact(const Tokens& tokens, size_t lineNumber) {
    size_t at = 1;
    std::unique_ptr<MotionLibrary::Shape> target;
    if (tokens[0] == "rs") {
        target = std::make_unique<MotionLibrary::ShapeSphere>(floatOfHex(tokens[at]));
        at += 1;
    } else if (tokens[0] == "rc") {
        target = std::make_unique<MotionLibrary::ShapeCapsule>(floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]));
        at += 2;
    } else {
        target = std::make_unique<MotionLibrary::ShapeBox>(
            MotionLibrary::Vec3{floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]), floatOfHex(tokens[at + 2])});
        at += 3;
    }

    const bool sphere = tokens[at] == "s";
    const size_t queryAt = at;
    at += sphere ? kSphereQueryWords : kCapsuleQueryWords;
    const MotionLibrary::CastMotion motion = readCastMotion(tokens, at);
    at += kMotionWords;
    std::vector<MotionLibrary::Contact> contacts;
    if (sphere)
        MotionLibrary::contactsSphere(*target, readV4(tokens, queryAt + kQueryFirstAt),
                                      floatOfHex(tokens[queryAt + kQuerySecondAt]), motion, contacts);
    else
        MotionLibrary::contactsCapsule(*target, readV4(tokens, queryAt + kQueryFirstAt),
                                       readV4(tokens, queryAt + kQuerySecondAt),
                                       floatOfHex(tokens[queryAt + kCapsuleRadiusAt]), motion, contacts);

    // t[i] is the bar, then the count and the words
    const size_t count = std::strtoul(tokens[at + 1].c_str(), nullptr, kBaseDecimal);
    if (count != contacts.size()) {
        std::printf("  %s line %zu: engine %zu contacts, exe %zu\n", tokens[0].c_str(), lineNumber, contacts.size(),
                    count);
        return 1;
    }

    size_t differing = 0;
    for (size_t k = 0; k < contacts.size(); k++) {
        const MotionLibrary::Contact& contact = contacts[k];
        const std::vector<u32> got = contactWords(contact);

        differing += compareWords(tokens[0].c_str(), lineNumber, tokens, at + 2 + kContactWords * k, got);
    }

    return differing;
}

// rt <v0 v1 v2: 12 floats> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>
size_t checkTriangle(const Tokens& tokens, size_t lineNumber) {
    const MotionLibrary::V4 triangle[3] = {readV4(tokens, kTriangleAt), readV4(tokens, kTriangleAt + kVectorWords),
                                           readV4(tokens, kTriangleAt + 2 * kVectorWords)};
    size_t at = kTriangleAt + kTriangleWords;
    const bool sphere = tokens[at] == "s";
    const size_t queryAt = at;

    at += sphere ? kSphereQueryWords : kCapsuleQueryWords;
    const MotionLibrary::CastMotion motion = readCastMotion(tokens, at);
    at += kMotionWords;
    std::vector<MotionLibrary::Contact> contacts;
    if (sphere)
        MotionLibrary::contactsSphereTriangle(triangle, readV4(tokens, queryAt + kQueryFirstAt),
                                              floatOfHex(tokens[queryAt + kQuerySecondAt]), motion, contacts);
    else
        MotionLibrary::contactsCapsuleTriangle(triangle, readV4(tokens, queryAt + kQueryFirstAt),
                                               readV4(tokens, queryAt + kQuerySecondAt),
                                               floatOfHex(tokens[queryAt + kCapsuleRadiusAt]), motion, contacts);
    const size_t count = std::strtoul(tokens[at + 1].c_str(), nullptr, kBaseDecimal);
    if (count != contacts.size()) {
        std::printf("  rt line %zu: engine %zu contacts, exe %zu\n", lineNumber, contacts.size(), count);
        return 1;
    }

    size_t differing = 0;
    for (size_t k = 0; k < contacts.size(); k++) {
        const MotionLibrary::Contact& contact = contacts[k];
        const std::vector<u32> got = contactWords(contact);

        differing += compareWords("rt", lineNumber, tokens, at + 2 + kContactWords * k, got);
    }

    return differing;
}

// The contacts after the bar (the count, then 12 words per contact) against the engine's
size_t compareContacts(const char* what, size_t lineNumber, const Tokens& tokens, size_t bar,
                       const std::vector<MotionLibrary::Contact>& contacts) {
    const size_t count = std::strtoul(tokens[bar + 1].c_str(), nullptr, kBaseDecimal);
    if (count != contacts.size()) {
        std::printf("  %s line %zu: engine %zu contacts, exe %zu\n", what, lineNumber, contacts.size(), count);
        return 1;
    }

    size_t differing = 0;
    for (size_t k = 0; k < contacts.size(); k++) {
        const MotionLibrary::Contact& contact = contacts[k];
        const std::vector<u32> got = contactWords(contact);

        differing += compareWords(what, lineNumber, tokens, bar + 2 + kContactWords * k, got);
    }

    return differing;
}

// The box cast's five vectors at t[at]: the axes, the centre, the half extents (20 floats)
MotionLibrary::BoxCast readBoxCast(const Tokens& tokens, size_t at) {
    return {readV4(tokens, at), readV4(tokens, at + kVectorWords), readV4(tokens, at + 2 * kVectorWords),
            readV4(tokens, at + 3 * kVectorWords), readV4(tokens, at + 4 * kVectorWords)};
}

// The hull the points at t[at] make (`count` of them: x y z), through the engine's quickhull and shape
std::unique_ptr<MotionLibrary::ShapeConvex> readHull(const Tokens& tokens, size_t at, size_t count) {
    std::vector<MotionLibrary::Vec3> points;
    for (size_t i = 0; i < count; i++) points.push_back(readVec3(tokens, at + kPointWords * i));
    return MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), kHullTolerance);
}

// rx <s R | c H R | b hx hy hz> <box: 20 floats> | <count> <12 words per contact>
size_t checkBoxCast(const Tokens& tokens, size_t lineNumber) {
    size_t at = kBoxCastShapeAt;
    std::unique_ptr<MotionLibrary::Shape> target;
    if (tokens[1] == "s") {
        target = std::make_unique<MotionLibrary::ShapeSphere>(floatOfHex(tokens[at]));
        at += 1;
    } else if (tokens[1] == "c") {
        target = std::make_unique<MotionLibrary::ShapeCapsule>(floatOfHex(tokens[at]), floatOfHex(tokens[at + 1]));
        at += 2;
    } else {
        target = std::make_unique<MotionLibrary::ShapeBox>(readVec3(tokens, at));
        at += kPointWords;
    }

    const MotionLibrary::BoxCast box = readBoxCast(tokens, at);
    at += kBoxCastWords;
    std::vector<MotionLibrary::Contact> contacts;
    MotionLibrary::contactsBox(*target, box, MotionLibrary::CastMotion{}, contacts);

    return compareContacts("rx", lineNumber, tokens, at, contacts);
}

// rxt <v0 v1 v2: 12 floats> <box: 20 floats> | <count> <12 words per contact>
size_t checkBoxTriangle(const Tokens& tokens, size_t lineNumber) {
    const MotionLibrary::V4 triangle[3] = {readV4(tokens, kTriangleAt), readV4(tokens, kTriangleAt + kVectorWords),
                                           readV4(tokens, kTriangleAt + 2 * kVectorWords)};
    const MotionLibrary::BoxCast box = readBoxCast(tokens, kTriangleAt + kTriangleWords);
    std::vector<MotionLibrary::Contact> contacts;

    MotionLibrary::contactsBoxTriangle(triangle, box, MotionLibrary::CastMotion{}, contacts);
    return compareContacts("rxt", lineNumber, tokens, kTriangleAt + kTriangleWords + kBoxCastWords, contacts);
}

// rh <N> <N points> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact>: a sphere or a capsule
// against a convex hull
size_t checkHullCast(const Tokens& tokens, size_t lineNumber) {
    const size_t pointCount = std::strtoul(tokens[kHullCountAt].c_str(), nullptr, kBaseDecimal);
    const std::unique_ptr<MotionLibrary::ShapeConvex> hull = readHull(tokens, kHullPointsAt, pointCount);
    if (!hull) {
        std::printf("  rh line %zu: the engine's quickhull fails where the exe's didn't\n", lineNumber);
        return 1;
    }

    size_t at = kHullPointsAt + kPointWords * pointCount;
    const bool sphere = tokens[at] == "s";
    const size_t queryAt = at;

    at += sphere ? kSphereQueryWords : kCapsuleQueryWords;
    const MotionLibrary::CastMotion motion = readCastMotion(tokens, at);
    at += kMotionWords;
    std::vector<MotionLibrary::Contact> contacts;
    if (sphere)
        MotionLibrary::contactsSphere(*hull, readV4(tokens, queryAt + kQueryFirstAt),
                                      floatOfHex(tokens[queryAt + kQuerySecondAt]), motion, contacts);
    else
        MotionLibrary::contactsCapsule(*hull, readV4(tokens, queryAt + kQueryFirstAt),
                                       readV4(tokens, queryAt + kQuerySecondAt),
                                       floatOfHex(tokens[queryAt + kCapsuleRadiusAt]), motion, contacts);

    return compareContacts("rh", lineNumber, tokens, at, contacts);
}

// rhx <N> <N points> <box: 20 floats> | <count> <12 words per contact>
size_t checkHullBox(const Tokens& tokens, size_t lineNumber) {
    const size_t pointCount = std::strtoul(tokens[kHullCountAt].c_str(), nullptr, kBaseDecimal);
    const std::unique_ptr<MotionLibrary::ShapeConvex> hull = readHull(tokens, kHullPointsAt, pointCount);
    if (!hull) {
        std::printf("  rhx line %zu: the engine's quickhull fails where the exe's didn't\n", lineNumber);
        return 1;
    }

    const size_t at = kHullPointsAt + kPointWords * pointCount;
    std::vector<MotionLibrary::Contact> contacts;
    MotionLibrary::contactsBox(*hull, readBoxCast(tokens, at), MotionLibrary::CastMotion{}, contacts);
    return compareContacts("rhx", lineNumber, tokens, at + kBoxCastWords, contacts);
}

// rd <frame: 16 floats> <he3> <dir3> <length> <shape frame: 16 floats> | <31 words> <31 words>: the box
// descriptor (0x87CD10) and the same in a shape's frame (0x8E1690), the words from the record's +0x68
size_t checkBoxDescriptor(const Tokens& tokens, size_t lineNumber) {
    const MotionLibrary::Transform frame = readTransform(tokens, kDescriptorFrameAt);
    const MotionLibrary::Vec3 halfExtents = readVec3(tokens, kDescriptorHalfExtentsAt);
    const MotionLibrary::Vec3 direction = readVec3(tokens, kDescriptorDirectionAt);
    const f32 length = floatOfHex(tokens[kDescriptorLengthAt]);
    const MotionLibrary::Transform shapeFrame = readTransform(tokens, kDescriptorShapeFrameAt);

    auto descriptorWords = [](const MotionLibrary::BoxDescriptor& descriptor) {
        std::vector<u32> words(kBoxDescriptorWords, 0);
        auto putVec3 = [&](size_t at, MotionLibrary::Vec3 vector) {
            words[at] = bitsOfFloat(vector.x);
            words[at + 1] = bitsOfFloat(vector.y);
            words[at + 2] = bitsOfFloat(vector.z);
        };

        putVec3(kBoxDescriptorDirectionWord, descriptor.dir);
        words[kBoxDescriptorLengthWord] = bitsOfFloat(descriptor.length);
        putVec3(kBoxDescriptorAxisXWord, descriptor.x);
        putVec3(kBoxDescriptorAxisYWord, descriptor.y);
        putVec3(kBoxDescriptorAxisZWord, descriptor.z);
        putVec3(kBoxDescriptorCentreWord, descriptor.centre);
        putVec3(kBoxDescriptorHalfExtentsWord, descriptor.halfExtents);
        putVec3(kBoxDescriptorMinWord, descriptor.boxMin);
        putVec3(kBoxDescriptorMaxWord, descriptor.boxMax);

        return words;
    };

    const MotionLibrary::BoxDescriptor descriptor = MotionLibrary::boxDescriptor(frame, halfExtents, direction, length);
    size_t differing = compareWords("rd", lineNumber, tokens, kDescriptorWordsAt, descriptorWords(descriptor));
    differing += compareWords("rd (in a frame)", lineNumber, tokens, kDescriptorWordsAt + kBoxDescriptorWords,
                              descriptorWords(MotionLibrary::boxDescriptorIn(descriptor, shapeFrame)));

    return differing;
}

// pass <h> <v3> <body frame: 16 floats> <n> n x (<s|c|b> <p3> <has local> <local: 16 floats> <flag 0x10>
// <group lo hi> <rules lo hi> <local group> <local rules> <material masks: 4 words>) | <count> then per query
// <s|c|b> <the 16-word filter block> <the descriptor's words>: what 0x90E760 pushes for a body of the CCD set
// (the walk's gates, the descriptors, the filter blocks), the engine's CcdPass::casts against it
size_t checkPass(const Tokens& tokens, size_t lineNumber) {
    const f32 step = floatOfHex(tokens[kPassStepAt]);
    MotionLibrary::RigidBody body;
    body.setTransform(readTransform(tokens, kPassFrameAt));
    body.linearVelocity = readVec3(tokens, kPassVelocityAt);
    const size_t shapeCount = std::strtoul(tokens[kPassShapeCountAt].c_str(), nullptr, kBaseDecimal);
    std::vector<std::unique_ptr<MotionLibrary::Material>> materials;
    size_t cursor = kPassShapesAt;

    for (size_t k = 0; k < shapeCount; k++) {
        const std::string kind = tokens[cursor];
        std::unique_ptr<MotionLibrary::Shape> shape;
        if (kind == "s")
            shape = std::make_unique<MotionLibrary::ShapeSphere>(floatOfHex(tokens[cursor + kShapeParametersAt]));
        else if (kind == "c")
            shape = std::make_unique<MotionLibrary::ShapeCapsule>(floatOfHex(tokens[cursor + kShapeParametersAt]),
                                                                  floatOfHex(tokens[cursor + kShapeParametersAt + 1]));
        else
            shape = std::make_unique<MotionLibrary::ShapeBox>(readVec3(tokens, cursor + kShapeParametersAt));
        const bool hasLocal = tokens[cursor + kShapeHasLocalAt] == "1";
        const MotionLibrary::Transform local =
            hasLocal ? readTransform(tokens, cursor + kShapeLocalAt) : MotionLibrary::Transform{};
        const bool flag10 = tokens[cursor + kShapeFlag10At] == "1";
        const u64 group = u64(bitsOfHex(tokens[cursor + kShapeGroupAt])) |
                          u64(bitsOfHex(tokens[cursor + kShapeGroupAt + 1])) << kHighWordShift;
        const u64 rules = u64(bitsOfHex(tokens[cursor + kShapeRulesAt])) |
                          u64(bitsOfHex(tokens[cursor + kShapeRulesAt + 1])) << kHighWordShift;
        auto material = std::make_unique<MotionLibrary::Material>();

        material->group = u64(bitsOfHex(tokens[cursor + kShapeMaterialGroupAt])) |
                          u64(bitsOfHex(tokens[cursor + kShapeMaterialGroupAt + 1])) << kHighWordShift;
        material->rules = u64(bitsOfHex(tokens[cursor + kShapeMaterialRulesAt])) |
                          u64(bitsOfHex(tokens[cursor + kShapeMaterialRulesAt + 1])) << kHighWordShift;
        shape->material = material.get();
        materials.push_back(std::move(material));
        const u32 index = body.addShape(std::move(shape), local);
        MotionLibrary::ShapeEntry& entry = body.entries()[index];
        entry.group = group;
        entry.rules = rules;
        entry.localGroup = bitsOfHex(tokens[cursor + kShapeLocalGroupAt]);
        entry.localRules = bitsOfHex(tokens[cursor + kShapeLocalRulesAt]);
        entry.flags = u8(flag10 ? (entry.flags | MotionLibrary::ShapeEntry::Flag10)
                                : (entry.flags & ~MotionLibrary::ShapeEntry::Flag10));
        cursor += kShapeRecordWords;
    }

    const std::vector<MotionLibrary::ContactQuery> casts = MotionLibrary::CcdPass::casts(body, step);

    // t[i] is the bar
    const size_t count = std::strtoul(tokens[cursor + 1].c_str(), nullptr, kBaseDecimal);
    if (count != casts.size()) {
        std::printf("  pass line %zu: engine %zu queries, exe %zu\n", lineNumber, casts.size(), count);
        return 1;
    }

    size_t at = cursor + 2;
    size_t differing = 0;
    for (const MotionLibrary::ContactQuery& query : casts) {
        const char kind = tokens[at][0];
        char mine = 'b';
        if (query.kind == MotionLibrary::ContactQuery::Kind::Sphere)
            mine = 's';
        else if (query.kind == MotionLibrary::ContactQuery::Kind::Capsule)
            mine = 'c';

        if (kind != mine) {
            std::printf("  pass line %zu: engine queued a %c, exe a %c\n", lineNumber, mine, kind);
            return 1;
        }

        // the filter block: +0 the flags, +8 / +0x10 the group and rules, +0x18 / +0x1C the local ones,
        // +0x20 the cast material's group and rules
        std::vector<u32> block(kFilterBlockWords, 0);
        block[kFilterFlagsWord] = kFilterFlags;
        block[kFilterGroupWord] = u32(query.masks.group);
        block[kFilterGroupWord + 1] = u32(query.masks.group >> kHighWordShift);
        block[kFilterRulesWord] = u32(query.masks.rules);
        block[kFilterRulesWord + 1] = u32(query.masks.rules >> kHighWordShift);
        block[kFilterLocalGroupWord] = query.masks.localGroup;
        block[kFilterLocalRulesWord] = query.masks.localRules;
        block[kFilterMaterialGroupWord] = u32(query.material->group);
        block[kFilterMaterialGroupWord + 1] = u32(query.material->group >> kHighWordShift);
        block[kFilterMaterialRulesWord] = u32(query.material->rules);
        block[kFilterMaterialRulesWord + 1] = u32(query.material->rules >> kHighWordShift);
        differing += compareWords("pass filter", lineNumber, tokens, at + kQueryFilterAt, block);
        auto putVec3 = [](std::vector<u32>& words, size_t first, MotionLibrary::Vec3 vector) {
            words[first] = bitsOfFloat(vector.x);
            words[first + 1] = bitsOfFloat(vector.y);
            words[first + 2] = bitsOfFloat(vector.z);
        };

        std::vector<u32> descriptor;
        if (query.kind == MotionLibrary::ContactQuery::Kind::Sphere) {
            descriptor.assign(kSphereDescriptorWords, 0);
            putVec3(descriptor, kSphereDirectionWord, query.sphere.dir);
            descriptor[kSphereLengthWord] = bitsOfFloat(query.sphere.length);
            descriptor[kSphereRadiusWord] = bitsOfFloat(query.sphere.radius);
            putVec3(descriptor, kSphereCentreWord, query.sphere.centre);
            putVec3(descriptor, kSphereMinWord, query.sphere.boxMin);
            putVec3(descriptor, kSphereMaxWord, query.sphere.boxMax);
        } else if (query.kind == MotionLibrary::ContactQuery::Kind::Capsule) {
            descriptor.assign(kCapsuleDescriptorWords, 0);
            putVec3(descriptor, kCapsuleDirectionWord, query.capsule.dir);
            descriptor[kCapsuleLengthWord] = bitsOfFloat(query.capsule.length);
            putVec3(descriptor, kCapsuleCentreWord, query.capsule.centre);
            putVec3(descriptor, kCapsuleAxisWord, query.capsule.axis);
            descriptor[kCapsuleHalfLengthWord] = bitsOfFloat(query.capsule.halfLength);
            descriptor[kCapsuleRadiusWord] = bitsOfFloat(query.capsule.radius);
            putVec3(descriptor, kCapsuleMinWord, query.capsule.boxMin);
            putVec3(descriptor, kCapsuleMaxWord, query.capsule.boxMax);
        } else {
            descriptor.assign(kBoxQueryDescriptorWords, 0);
            putVec3(descriptor, kBoxQueryDirectionWord, query.box.dir);
            descriptor[kBoxQueryLengthWord] = bitsOfFloat(query.box.length);
            putVec3(descriptor, kBoxQueryAxisXWord, query.box.x);
            putVec3(descriptor, kBoxQueryAxisYWord, query.box.y);
            putVec3(descriptor, kBoxQueryAxisZWord, query.box.z);
            putVec3(descriptor, kBoxQueryCentreWord, query.box.centre);
            putVec3(descriptor, kBoxQueryHalfExtentsWord, query.box.halfExtents);
            putVec3(descriptor, kBoxQueryMinWord, query.box.boxMin);
            putVec3(descriptor, kBoxQueryMaxWord, query.box.boxMax);
        }

        differing += compareWords("pass descriptor", lineNumber, tokens, at + kQueryDescriptorAt, descriptor);
        at += kQueryDescriptorAt + descriptor.size();
    }

    return differing;
}

}  // namespace

int motionCcdCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "no %s\n", file);
        return 2;
    }

    std::string text;
    size_t lineNumber = 0;
    size_t cases = 0;
    size_t failures = 0;
    size_t rows = 0;
    size_t constructors = 0;
    size_t contacts = 0;
    size_t boxes = 0;
    size_t hulls = 0;

    size_t passes = 0;
    while (std::getline(in, text)) {
        lineNumber++;
        std::istringstream lineWords(text);
        Tokens tokens;
        for (std::string word; lineWords >> word;) tokens.push_back(word);
        if (tokens.empty()) continue;
        cases++;
        size_t differing = 0;
        if (tokens[0] == "row") {
            differing = checkRow(tokens, lineNumber);
            rows++;
        } else if (tokens[0] == "ctor") {
            differing = checkCtor(tokens, lineNumber);
            constructors++;
        } else if (tokens[0] == "rs" || tokens[0] == "rc" || tokens[0] == "rb") {
            differing = checkContact(tokens, lineNumber);
            contacts++;
        } else if (tokens[0] == "rt") {
            differing = checkTriangle(tokens, lineNumber);
            contacts++;
        } else if (tokens[0] == "rx") {
            differing = checkBoxCast(tokens, lineNumber);
            boxes++;
        } else if (tokens[0] == "rxt") {
            differing = checkBoxTriangle(tokens, lineNumber);
            boxes++;
        } else if (tokens[0] == "pass") {
            differing = checkPass(tokens, lineNumber);
            passes++;
        } else if (tokens[0] == "rd") {
            differing = checkBoxDescriptor(tokens, lineNumber);
            boxes++;
        } else if (tokens[0] == "rh") {
            differing = checkHullCast(tokens, lineNumber);
            hulls++;
        } else if (tokens[0] == "rhx") {
            differing = checkHullBox(tokens, lineNumber);
            hulls++;
        } else {
            std::printf("  line %zu: unknown routine %s\n", lineNumber, tokens[0].c_str());
            differing = 1;
        }

        if (differing) failures++;
    }

    std::printf("motion ccd: %zu cases (%zu rows, %zu constructors, %zu round-shape contact queries, %zu box casts and "
                "descriptors, %zu casts against convex hulls, %zu passes over a body), %zu differ\n",
                cases, rows, constructors, contacts, boxes, hulls, passes, failures);
    return failures ? 1 : 0;
}

namespace {
// --motion-ccd-world: a fast small body (a grenade's capsule, a flare's, a sphere, a hat's box) shot at a
// thin wall in a library world of its own, with the .mtn shape flag 0x4 (the entry's bit 0x10: the CCD
// pass casts it) and without. The wall is a 1 cm box or a two-triangle plane; the body moves 0.33 m a
// substep, so the contacts alone let it through. With the flag the pass's constraint holds it at the
// wall.

// The wall stands at x = 1 (the box wall's centre, the plane's x)
constexpr f32 kWallX = 1.0f;

// The box wall's half extents: 1 cm thick (0.005 each side), 2 m across
constexpr f32 kWallHalfThickness = 0.005f;

// The shapes shot: the capsule's half length and radius, the sphere's radius, the hat's box half extent
constexpr f32 kCapsuleHalfLength = 0.1f;
constexpr f32 kCapsuleRadius = 0.08f;
constexpr f32 kSphereRadius = 0.08f;
constexpr f32 kHatBoxHalfExtent = 0.11f;  // a hat's box (ChGen_*_Hat00)

// A box turned 30 degrees about Z: the cosine and the sine of 30 degrees
constexpr f32 kCos30 = 0.8660254f;
constexpr f32 kSin30 = 0.5f;

// The game's substep (1/120 s) and how many of them a shot runs
constexpr f32 kSubstep = 1.0f / 120.0f;
constexpr int kShotSteps = 90;

// A body that is not held goes through: past this x (the wall is at 1), or, for a box, further than the held one by
// the margin
constexpr f32 kThroughX = 1.2f;
constexpr f32 kBoxThroughMargin = 0.05f;

struct Shot {
    const char* name;
    enum Kind { kSphere, kCapsule, kBox } kind;
    bool meshWall;  // else a box
    f32 speed;
    bool leaning;  // the capsule's axis along the wall's normal, else across it; a box turned 30 degrees
};

struct ShotResult {
    f32 furthest = 0;
    f32 last = 0;
    size_t constraints = 0;  // steps in which the pass made a constraint
};

ShotResult fire(const Shot& shot, bool flagged) {
    MotionLibrary::World world("ccd shot");
    world.setGravity({0, 0, 0});
    MotionLibrary::Entity wallEntity("wall"), shotEntity("shot");
    MotionLibrary::Body wall(MotionLibrary::Body::kStatic);
    std::shared_ptr<const MotionLibrary::MeshData> mesh;

    if (shot.meshWall) {
        mesh = std::make_shared<MotionLibrary::MeshData>(
            std::vector<MotionLibrary::Vec3>{{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}},
            std::vector<u16>{0, 1, 2, 0, 2, 3});
        wall.addShape(std::make_unique<MotionLibrary::ShapeMesh>(mesh), MotionLibrary::Transform{});
    } else {
        wall.addShape(std::make_unique<MotionLibrary::ShapeBox>(MotionLibrary::Vec3{kWallHalfThickness, 1, 1}),
                      MotionLibrary::Transform{});
        MotionLibrary::Transform wallPose;
        wallPose.t = {kWallX, 0, 0};
        wall.setTransform(wallPose);
    }

    MotionLibrary::RigidBody shotBody;
    std::unique_ptr<MotionLibrary::Shape> shape;
    if (shot.kind == Shot::kCapsule)
        shape = std::make_unique<MotionLibrary::ShapeCapsule>(kCapsuleHalfLength, kCapsuleRadius);
    else if (shot.kind == Shot::kBox)
        shape = std::make_unique<MotionLibrary::ShapeBox>(
            MotionLibrary::Vec3{kHatBoxHalfExtent, kHatBoxHalfExtent, kHatBoxHalfExtent});
    else
        shape = std::make_unique<MotionLibrary::ShapeSphere>(kSphereRadius);
    shotBody.addShape(std::move(shape), MotionLibrary::Transform{});
    MotionLibrary::Transform startPose;
    if (shot.kind == Shot::kCapsule && shot.leaning) {  // the axis (local Y) along +X
        startPose.x = {0, -1, 0};
        startPose.y = {1, 0, 0};
    } else if (shot.kind == Shot::kBox && shot.leaning) {  // turned 30 degrees about Z
        startPose.x = {kCos30, kSin30, 0};
        startPose.y = {-kSin30, kCos30, 0};
    }

    shotBody.setTransform(startPose);
    shotBody.linearVelocity = {shot.speed, 0, 0};
    if (flagged) {
        shotBody.entries()[0].flags |= MotionLibrary::ShapeEntry::Flag10;
        shotBody.updateCcd();
    }

    wallEntity.addBody(wall);
    shotEntity.addBody(shotBody);
    world.addEntity(wallEntity);
    world.addEntity(shotEntity);
    ShotResult result;
    for (int i = 0; i < kShotSteps; i++) {
        world.step(kSubstep);
        result.furthest = std::max(result.furthest, shotBody.transform().t.x);
    }

    result.last = shotBody.transform().t.x;
    world.removeEntity(shotEntity);
    world.removeEntity(wallEntity);
    shotEntity.removeBody(shotBody);
    wallEntity.removeBody(wall);

    return result;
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
    for (const Shot& shot : shots) {
        const ShotResult without = fire(shot, false);
        const ShotResult with = fire(shot, true);

        // the wall is at x = 1: held, the body stays before it (its surface may sink 1 cm in, the
        // allowed penetration); not flagged, the contacts miss the wall and the body goes through (a
        // box turned 30 degrees into the plane is caught by the ordinary contacts at its centre: it
        // reaches the wall, further than the flagged one's hold)
        const bool held = with.furthest < kWallX && with.last < kWallX;
        const bool through = without.furthest > kThroughX ||
                             (shot.kind == Shot::kBox && without.furthest > with.furthest + kBoxThroughMargin);

        std::printf("ccd %s: flagged furthest x %.3f (end %.3f) %s; not flagged furthest x %.3f %s\n", shot.name,
                    with.furthest, with.last, held ? "held" : "FAIL", without.furthest, through ? "through" : "FAIL");
        if (!held || !through) failures++;
    }

    return failures ? 1 : 0;
}

}  // namespace Host::Tools
