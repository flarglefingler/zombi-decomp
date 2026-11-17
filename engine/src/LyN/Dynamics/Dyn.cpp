// Dyn (source): the DYN character controller (docs/formats/physics.md, section 2), transcribed from ZOMBI.exe
// function by function (addresses below) with its operation order: built with -ffp-contract=off
// so every product and sum rounds on its own like the exe's SSE code.
//   The .dyn loader (0x7B8770), the report list (0x74DDC0, 0x74FFA0, 0x750080), the apply (0x7BEC80 DYN::BasicApply)
//   with the friction integration (0x7C0850, 0x7C03A0, 0x7C0BB0) and the velocity response (0x7C1B30), the collision
//   pass (0x7BE260 Collide, the broadphase 0x7B8F60, one COB 0x7BAD20, the shape's vars 0x7B90F0, the octree walk
//   0x7BB470 / 0x7BB370 / 0x7BB010, the triangle 0x7BA650, the sphere against a triangle 0x7BD850, the report
//   0x7BBF60) and the list of objects it doesn't collide with (0x74D940, 0x74E4B0, 0x74F610).
// Specified by docs/formats/physics.md, sections 1.5 (the file) and 2 (the controller).
#include "Dynamics/Dyn.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "CollisionObject/COB.h"
#include "CollisionObject/Reaper.h"
#include "Gear/Logging/Log.h"
#include "Math/Wml.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Dynamics {

using Gear::Vec3;

namespace {

constexpr f32 kSkin = 0.001f;          // 0x3A83126F: contact skin, rest tolerance
constexpr f32 kFar = 3.402822e+38f;    // the selection's starting distance
constexpr f32 kTMax = 3.4028222e+38f;  // 0x7F7FFFF8, the sweep's tMax

// The .dyn file (docs/formats/physics.md, 1.1 and 1.5; loader 0x7B8770)
constexpr u32 kModifierMagic = 0xC0DEC0DEu;    // the modifier header's magic (0x6ECC80)
constexpr u16 kModifierVersionWithExtra = 3;   // the header version that carries two more bytes
constexpr size_t kModifierExtraBytes = 2;      // those two bytes
constexpr size_t kModifierFlagsBytes = 4;      // the header's flags (the loader ORs in 2 and 8)
constexpr size_t kModifierTypeBytes = 2;       // its type: class and role
constexpr size_t kModifierIdBytes = 2;         // its id
constexpr size_t kModifierPrefabKeyBytes = 4;  // the prefab-original modifier key
constexpr u32 kVersionHeaderWord = 1;          // from this resource version, a word is skipped
constexpr size_t kHeaderWordBytes = 4;         // that word
constexpr size_t kBeforeWallCosBytes = 16;     // skipped between the recursion count and WallCosAngle
constexpr u32 kVersionMaxStep = 2;             // from this version the file holds MaxStep
constexpr size_t kBeforeShapesBytes = 8;       // skipped between MaxStep and the shapes
constexpr u32 kVersionShapeCount = 3;          // from this version the file holds the shape count (else one shape)
constexpr size_t kShapeTrailerBytes = 4;       // skipped after a sphere's or a box's centre (0x548850, 0x548740)
constexpr u32 kVersionControlZ = 4;            // from this version the file holds ControlZSpeedAfterWallCollision

// The collision flags a pass gathers (the colFlags of Collide and the localFlags of the report)
constexpr u32 kPassEmbedded = 1;  // a shape started inside a face (code 666): only embedded reports are candidates
constexpr u32 kPassEdge = 2;      // a shape started on an edge, or hit an edge (code 667)
constexpr u32 kPassBackFace = 4;  // a triangle faced against the sweep (the back-face bit of 0x7BA650)
constexpr u32 kPassNoMove = 8;    // the contact moved the centre less than 1 mm

// The apply clears the per-apply input (0x200) and output (0x10000000) flags at its start
constexpr u32 kApplyClearedFlags = ~(flag::StopOnReverse | flag::IterationsExhausted);  // 0xEFFFFDFF

// The report kinds InitReportList clears from the DYN's report flags
constexpr u32 kReportKindMask = kWall | kGround;

constexpr u32 kReportGrowth = 10;  // the report array grows by 10 (0x74FFA0)

// A COB's modifier (the COB's mdfFlags): 2 is applied, 0x20000 takes the character as its child
constexpr u32 kModifierApplied = 2;
constexpr u32 kModifierTakesChild = 0x20000;

// The contact tolerances
constexpr f32 kRestMargin = 0.03f;        // a tiny move: every enabled shape moved less than this times dt
constexpr f32 kBroadphaseMargin = 0.01f;  // added to every shape's radius for the broadphase box
constexpr f32 kBackFaceEpsilon = 1e-7f;   // a face normal against the sweep above this is a back face
constexpr f32 kSnapTime = 0.001f;         // [I] a positive sweep time under this is taken as 0
constexpr f32 kMinCenterMove = 0.001f;    // the centre moved less than 1 mm: the report keeps the start (NoMove)
constexpr f32 kOffAxisLimit = 0.1f;       // a shape this near the object's Z axis does not turn the object
constexpr f32 kAlongLimit = 0.99f;        // a sweep this close to the speed's direction does not turn the object

// Wml's quantity codes of the sphere against a triangle (docs/formats/physics.md, 2.4)
constexpr f32 kQuantityEmbedded = 666.0f;  // the sphere starts inside the face
constexpr f32 kQuantityEdge = 667.0f;      // the sphere starts on an edge, or hits an up-facing triangle's edge
constexpr int kMaxContactPoints = 6;       // Wml's points[6]

// The octree's nodes (0x5121C0, 0x512120, 0x512290, 0x7BB370)
constexpr f32 kQuantizedStep = 0.0039215689f;  // 0x3B808081: a node corner's byte is a step of 1/255 of the box
constexpr f32 kNodeUnused = 4294967296.0f;     // 0xCA9538: a node whose corner is this is skipped
constexpr u32 kNodeKindMask = 3;  // the node's info: the low bits are the kind, the rest the first child
constexpr u32 kNodeFirstChildShift = 2;
constexpr u32 kNodeKindTwoChildren = 1;
constexpr u32 kNodeKindFourChildren = 2;
constexpr u32 kNodeKindEightChildren = 3;

// The octree walk's per-triangle bitset (0x7BE220, 0x7BA600): 32 triangles a word
constexpr u32 kBitsetWordShift = 5;
constexpr u32 kBitsetBitMask = 31;

constexpr u32 kSignBit = 0x80000000u;  // a float's sign bit (0xBBA470 tests the six differences' sign bits)

Vec3 add(Vec3 first, Vec3 second) { return {first.x + second.x, first.y + second.y, first.z + second.z}; }
Vec3 sub(Vec3 first, Vec3 second) { return {first.x - second.x, first.y - second.y, first.z - second.z}; }
Vec3 scale(Vec3 vector, f32 factor) { return {vector.x * factor, vector.y * factor, vector.z * factor}; }

// expf as __libm_sse2_expf (0xAA20D8): through double, which rounds to the nearest float. The exe's
// own expf could differ in the last bit for some inputs (docs/formats/physics.md).
f32 expF(f32 x) { return f32(std::exp(f64(x))); }

// 0x7C0BB0 ComputeSumOfForces: mass·gravity + traction.
Vec3 sumOfForces(f32 mass, Vec3 gravity, Vec3 traction) {
    Vec3 weight{gravity.x * mass, gravity.y * mass, gravity.z * mass};
    return {weight.x + traction.x, weight.y + traction.y, weight.z + traction.z};
}

// 0x7BEB00: per axis a / k, 0 where k is 0.
Vec3 divPerAxis(Vec3 numerator, Vec3 divisor) {
    return {divisor.x == 0 ? 0.0f : numerator.x / divisor.x, divisor.y == 0 ? 0.0f : numerator.y / divisor.y,
            divisor.z == 0 ? 0.0f : numerator.z / divisor.z};
}

// Flag 2 (integrate in the object's frame) isn't implemented: the world frame is used (OT-0051, OT-0477)

// 0x7C0850 ComputeSpeedAfterDt, per axis: F/k + (v0 − F/k)·e^(−k·dt/m), or v0 + F/m·dt when k is 0.
void speedAfterDt(f32 dt, Vec3 startSpeed, f32 mass, Vec3 coefficients, Vec3 gravity, Vec3 traction, Vec3& speedOut,
                  u32 flags) {
    if (flags & flag::Kinematic) return;
    const Vec3 force = sumOfForces(mass, gravity, traction);
    const Vec3 forceOverCoefficient = divPerAxis(force, coefficients);
    const Vec3 difference = sub(forceOverCoefficient, startSpeed);

    auto axis = [&](f32 coefficient, f32 axisForce, f32 axisForceOverCoefficient, f32 axisDifference, f32 axisSpeed) {
        if (coefficient == 0) return (axisForce / mass) * dt + axisSpeed;
        const f32 decay = expF((-coefficient * dt) / mass);
        return axisForceOverCoefficient - axisDifference * decay;
    };

    const f32 x = axis(coefficients.x, force.x, forceOverCoefficient.x, difference.x, startSpeed.x);
    const f32 y = axis(coefficients.y, force.y, forceOverCoefficient.y, difference.y, startSpeed.y);
    const f32 z = axis(coefficients.z, force.z, forceOverCoefficient.z, difference.z, startSpeed.z);

    if (flags & flag::ZOnly) {
        speedOut.z = z;
    } else {
        speedOut = {x, y, z};
    }
}

// 0x7C03A0 ComputePosAfterDt, per axis: p0 + F/k·dt + (m/k)(e − 1)(F/k − v0), or
// p0 + v0·dt + F·dt²/2m when k is 0; p0 + v0·dt when kinematic.
Vec3 posAfterDt(f32 dt, Vec3 startPosition, Vec3 startSpeed, f32 mass, Vec3 coefficients, Vec3 gravity, Vec3 traction,
                u32 flags) {
    if (flags & flag::Kinematic) return add(startPosition, scale(startSpeed, dt));
    const Vec3 force = sumOfForces(mass, gravity, traction);
    auto axis = [&](f32 coefficient, f32 axisForce, f32 axisSpeed, f32& forceTerm, f32& speedTerm) {
        if (coefficient == 0) {
            forceTerm = ((dt * dt) / (mass * 2.0f)) * axisForce;
            speedTerm = axisSpeed * dt;
        } else {
            const f32 decay = expF((-coefficient * dt) / mass);
            forceTerm = (dt / coefficient) * axisForce;
            speedTerm = (((decay - 1.0f) * mass) / coefficient) * ((1.0f / coefficient) * axisForce - axisSpeed);
        }
    };

    Vec3 forceTerms;
    Vec3 speedTerms;
    axis(coefficients.x, force.x, startSpeed.x, forceTerms.x, speedTerms.x);
    axis(coefficients.y, force.y, startSpeed.y, forceTerms.y, speedTerms.y);
    axis(coefficients.z, force.z, startSpeed.z, forceTerms.z, speedTerms.z);

    return add(add(startPosition, forceTerms), speedTerms);
}

// 0xBBA470: the box [boxMin, boxMax] against the point `center` inflated by `margin`, by the sign bits of the six
// differences (a −0 counts as negative).
bool boxTouches(Vec3 center, f32 margin, Vec3 boxMin, Vec3 boxMax) {
    const f32 differences[6] = {center.x - (boxMin.x - margin), center.y - (boxMin.y - margin),
                                center.z - (boxMin.z - margin), (boxMax.x + margin) - center.x,
                                (boxMax.y + margin) - center.y, (boxMax.z + margin) - center.z};
    u32 bits = 0;

    for (f32 difference : differences) {
        u32 differenceBits;
        std::memcpy(&differenceBits, &difference, 4);
        bits |= differenceBits;
    }

    return (bits & kSignBit) == 0;
}

// 0x5121C0 / 0x512120: an octree node's box corner.
Vec3 nodeCorner(const LyN::K3D::Octree& octree, const u8 quantized[3]) {
    return {(octree.max.x - octree.min.x) * (f32(quantized[0]) * kQuantizedStep) + octree.min.x,
            (octree.max.y - octree.min.y) * (f32(quantized[1]) * kQuantizedStep) + octree.min.y,
            (octree.max.z - octree.min.z) * (f32(quantized[2]) * kQuantizedStep) + octree.min.z};
}

f32 maxOf3(Vec3 values) {
    const f32 largest = values.x - values.y < 0 ? values.y : values.x;
    return largest - values.z < 0 ? values.z : largest;
}

}  // namespace

// The owner object's transforms during an apply (obj+0x74 and its old block).
struct Dyn::Owner {
    LyN::Math::TrMatrix cur;
    LyN::Math::TrMatrix old;
    bool hasFather = false;  // a hierarchy with a father at the apply's start (0x7BEC80)
};

Dyn::Dyn() = default;

Dyn Dyn::load(const LyN::Resource::Resource& resource) {
    LyN::Resource::Reader reader(resource.data());

    // The modifier header (0x6ECC80): magic, version (3: two more bytes), flags, type, id, prefab key
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError(".dyn: no modifier header");
    const u16 modifierVersion = reader.readU16();
    if (modifierVersion == kModifierVersionWithExtra) reader.skip(kModifierExtraBytes);
    reader.skip(kModifierFlagsBytes + kModifierTypeBytes + kModifierIdBytes + kModifierPrefabKeyBytes);
    const u32 version = resource.version();
    Dyn dyn;
    if (version >= kVersionHeaderWord) reader.skip(kHeaderWordBytes);
    dyn.recCount_ = reader.readU8();
    reader.skip(kBeforeWallCosBytes);
    dyn.wallCos_ = reader.readF32();
    if (version >= kVersionMaxStep) dyn.maxStep_ = reader.readF32();
    reader.skip(kBeforeShapesBytes);
    const u32 shapeCount = version >= kVersionShapeCount ? reader.readU32() : 1;
    auto readVec3 = [&] {
        Gear::Vec3 vector;
        vector.x = reader.readF32();
        vector.y = reader.readF32();
        vector.z = reader.readF32();

        return vector;
    };

    for (u32 i = 0; i < shapeCount; i++) {
        Zdm shape;
        shape.type = Zdm::Type(reader.readU8());
        shape.flags = reader.readU8();
        switch (shape.type) {
            case Zdm::kSphere:  // 0x548850
                shape.radius = reader.readF32();
                shape.center = readVec3();
                reader.skip(kShapeTrailerBytes);
                break;
            case Zdm::kBox:  // 0x548740
                shape.min = readVec3();
                shape.max = readVec3();
                shape.center = readVec3();
                reader.skip(kShapeTrailerBytes);

                break;
            case Zdm::kEllipsoid:  // 0x7B8E60
                shape.radii = readVec3();
                shape.center = readVec3();
                shape.ellipsoidFlags = reader.readU32();
                break;
            default:
                throw Gear::LoadError(Gear::format(".dyn: shape type %u", unsigned(shape.type)));
        }

        dyn.zdms_.push_back(shape);
    }

    if (version >= kVersionControlZ) dyn.controlZ_ = reader.readU32() != 0;
    return dyn;
}

// 0x750080 through the kept list (+0x48, linked by +0xE4), newest first.
const Dyn::Report* Dyn::report(u32 ordinal, u32 typeMask) const {
    for (i32 i = lastKept_; i != -1; i = reports_[size_t(i)].link) {
        const Report& kept = reports_[size_t(i)];
        if ((kept.flags & typeMask) && ordinal-- == 0) return &kept;
    }

    return nullptr;
}

std::vector<const Dyn::Report*> Dyn::keptReports() const {
    std::vector<const Report*> kept;
    for (i32 i = lastKept_; i != -1; i = reports_[size_t(i)].link) kept.insert(kept.begin(), &reports_[size_t(i)]);
    return kept;
}

// 0x74DDC0 InitReportList.
void Dyn::initReportList() {
    reportCount_ = 0;
    passFirst_ = 0;
    firstKept_ = -1;
    lastKept_ = -1;
    keptCount_ = 0;
    reportFlags_ &= ~kReportKindMask;
}

// 0x74FFA0: append (the array grows by 10; slots are reused after InitReportList).
void Dyn::pushReport(const Report& contactReport) {
    if (reportCount_ >= reports_.size()) reports_.resize(reportCount_ + kReportGrowth);
    reports_[reportCount_++] = contactReport;
}

// 0x7BEC80 DYN::BasicApply (one routine: it stays whole, so that the float operations keep the exe's order).
void Dyn::apply(f32 dt, Gear::Mat4& ownerMatrix, const LyN::CollisionObject::World* world, ObjectLayer* objects) {
    Owner owner;
    owner.hasFather = objects && objects->hasFather();
    objects_ = objects;
    owner.cur = LyN::Math::TrMatrix::fromMat4(ownerMatrix);
    if (!hasOld_) {
        old_ = owner.cur;
        hasOld_ = true;
    }

    owner.old = old_;
    owner_ = &owner;
    world_ = world;
    frameDt_ = dt;

    groundLatch_ = false;  // +0x310
    const bool hasFather = owner.hasFather;

    // The report state before the pre-pass, which the resting shortcut puts back
    const u32 savedCount = reportCount_;
    const u32 savedFlags = reportFlags_;
    const u32 savedFirst = passFirst_;
    const u32 savedKept = keptCount_;
    const i32 savedFirstKept = firstKept_;
    const i32 savedLastKept = lastKept_;
    const LyN::Math::TrMatrix startCur = owner.cur;  // [EBP-0x2CC]
    const LyN::Math::TrMatrix startOld = owner.old;  // [EBP-0x35C]
    Vec3 sweepSpeed = speed_;  // local_40 (v0 of the exe's integration)
    bool stop = false;
    u32 colFlags = 0;
    const Report* contactReport = collide(owner, true, 0, stop, colFlags);
    const bool prePassReport = contactReport != nullptr;

    speedAfterDt(frameDt_, sweepSpeed, mass_, friction_, gravity_, traction_, speed_, flags_);
    const Vec3 speedAfter = speed_;  // local_1E8
    flags_ &= ~flag::ZOnly;
    f32 dtLeft = frameDt_;  // local_10
    const bool stopOnReverse = (flags_ & flag::StopOnReverse) != 0;
    flags_ &= kApplyClearedFlags;  // clears 0x200 and 0x10000000
    Vec3 lastDisplacement{0, 0, 0};  // local_B0 (DAT_00DB932C, zero)
    f32 moveLength = 0;  // local_30
    bool firstIteration = true;  // local_94
    i32 lastReportIndex = -1;  // local_2C
    i32 reportIndex = -1;  // local_C's index
    Vec3 displacement;  // local_28
    u32 i = 0;

    lastIterations_ = 0;
    auto restoreRotation = [&] {  // 0x62FA40 with the start rotation
        std::memcpy(owner.cur.r, startCur.r, sizeof(owner.cur.r));
        if (!owner.cur.scaled()) std::memcpy(owner.cur.m, owner.cur.r, sizeof(owner.cur.m));
    };

    for (; i < recCount_; i++) {
        if (!firstIteration) {
            displacement = scale(sweepSpeed, dtLeft);
            owner.cur.t = add(displacement, owner.cur.t);
        } else {
            owner.cur.t = posAfterDt(dtLeft, owner.cur.t, sweepSpeed, mass_, friction_, gravity_, traction_, flags_);
            firstIteration = false;
            displacement = sub(owner.cur.t, owner.old.t);
            lastDisplacement = displacement;
        }

        if (i == 0 && !(flags_ & flag::SkipRest)) {
            // Resting: on the ground and moving only along gravity (within 1 mm): stay
            if ((flags_ & flag::OnGround) && !(flags_ & flag::AlwaysCollide) &&
                !LyN::Math::isNearZero(gravity_, kSkin) && !stop && !prePassReport) {
                const Vec3 gravityDirection = LyN::Math::normalized(gravity_);
                const f32 alongGravity = (gravityDirection.x * displacement.x + gravityDirection.y * displacement.y) +
                                         gravityDirection.z * displacement.z;

                if (0 < alongGravity) {
                    const Vec3 along = scale(gravityDirection, alongGravity);
                    const Vec3 lateral = sub(displacement, along);
                    if (std::fabs(lateral.x) < kSkin && std::fabs(lateral.y) < kSkin && std::fabs(lateral.z) < kSkin) {
                        flags_ |= flag::Resting;
                        owner.cur.t = startCur.t;
                        speed_ = {0, 0, 0};
                        reportCount_ = savedCount;
                        reportFlags_ = savedFlags;
                        passFirst_ = savedFirst;
                        firstKept_ = savedFirstKept;
                        lastKept_ = savedLastKept;
                        keptCount_ = savedKept;

                        // 0x74DC30 drops the reports of dying COBs: none die here
                        lastIterations_ = 0;
                        ownerMatrix = owner.cur.toMat4();
                        owner_ = nullptr;  // (the old transform is untouched: frameEnd sets it)

                        return;
                    }
                }
            }

            flags_ &= ~flag::Resting;
            flags_ &= ~flag::OnGround;
        }

        // A tiny move: every enabled shape moved less than 0.03·dt: back to the old transform, stop
        bool tiny = false;
        if (!(flags_ & flag::SkipRest)) {
            for (const Zdm& shape : zdms_) {
                if (shape.flags & Zdm::kFlagDisabled) continue;
                tiny = true;
                const Vec3 oldCenter = LyN::Math::mulPoint(owner.old, shape.center);
                const Vec3 newCenter = LyN::Math::mulPoint(owner.cur, shape.center);
                moveLength = std::sqrt(LyN::Math::lengthSq(sub(newCenter, oldCenter)));
                if (frameDt_ * kRestMargin < moveLength || (flags_ & flag::AlwaysCollide)) {
                    tiny = false;
                    break;
                }
            }
        }

        if (tiny) {
            owner.cur = owner.old;
            if (!groundLatch_) restoreRotation();
            break;
        }

        contactReport = collide(owner, false, i, stop, colFlags);
        lastIterations_++;
        reportIndex = contactReport ? i32(contactReport - reports_.data()) : -1;
        if (stop) break;
        if (!contactReport) {
            if (!hasFather || i != 0) break;
            speed_ = speedAfter;
            owner.old.t = startCur.t;
            owner.cur.t = startCur.t;
            firstIteration = true;

            continue;
        }

        const f32 vzBefore = speed_.z;  // local_50
        if (!(contactReport->flags & contact::Embedded)) {
            lastReportIndex = reportIndex;
            const f32 inverseTimeLeft = 1.0f / dtLeft;
            speed_ = scale(displacement, inverseTimeLeft);
            const f32 moved = std::sqrt(LyN::Math::lengthSq(sub(owner.cur.t, owner.old.t)));
            if (moved != 0 && moveLength != 0) dtLeft = dtLeft - (moved / moveLength) * dtLeft;
            sweepSpeed = speed_;
            updateLinearSpeedAfterCollision(*contactReport);
            if (controlZ_ && 0 < speed_.z && vzBefore < speed_.z && (contactReport->flags & kWall)) speed_.z = vzBefore;
            if (stopOnReverse &&
                (speed_.x * lastDisplacement.x + speed_.y * lastDisplacement.y) + speed_.z * lastDisplacement.z <= 0) {
                speed_ = {0, 0, 0};
                break;
            }
        }

        sweepSpeed = speed_;
        owner.old = owner.cur;  // 0x62FA10: the next pass sweeps from here
        if (!groundLatch_) restoreRotation();
    }

    if (i == recCount_) {
        if (lastReportIndex == -1) {
            flags_ |= flag::IterationsExhausted;
            owner.cur = startOld;
        } else if (reportIndex != lastReportIndex) {
            owner.cur = reports_[size_t(lastReportIndex)].matrix;
        }
    }

    owner.old = startOld;  // 0x62FA10: the old transform is the frame's start again (old_ is untouched)
    ownerMatrix = owner.cur.toMat4();
    owner_ = nullptr;
}

void Dyn::frameEnd(const Gear::Mat4& ownerMatrix) {
    // The world's 0x610BE0, after every object's update and the apply pass: old := current, with
    // whatever moved or turned the owner after its DYN applied.
    old_ = LyN::Math::TrMatrix::fromMat4(ownerMatrix);
    hasOld_ = true;
}

// 0x7BE260 DYN::Collide: gathers this pass's contacts and takes one.
const Dyn::Report* Dyn::collide(Owner& owner, bool prePass, u32 iteration, bool& stop, u32& colFlags) {
    const Vec3 savedOldPosition = owner.old.t;  // local_30
    stop = false;
    colFlags = 0;
    if (!prePass) {
        passFirst_ = reportCount_;
    } else {
        initReportList();
    }

    collideCandidates(owner, prePass, iteration, colFlags);
    if (reportCount_ == passFirst_) {
        if (prePass) owner.old.t = savedOldPosition;
        return nullptr;
    }

    i32 bestIndex = -1;
    f32 bestDistance = kFar;  // local_1C: distance of the report's position from the old one
    auto distanceFromOld = [&](const Report& candidate) {
        return std::sqrt(LyN::Math::lengthSq(sub(candidate.matrix.t, savedOldPosition)));
    };

    if (!(colFlags & kPassEmbedded)) {
        f32 bestTime = kFar;  // local_24
        for (u32 index = passFirst_; index < reportCount_; index++) {
            const Report& candidate = reports_[index];
            if (candidate.flags & contact::BackFace) continue;
            const f32 candidateDistance = distanceFromOld(candidate);
            const f32 candidateTime = candidate.distance;
            const bool bestIsEdge = bestIndex != -1 && (reports_[size_t(bestIndex)].flags & contact::Edge);

            if (!bestIsEdge) {
                if (bestIndex == -1 || !(candidate.flags & contact::Edge)) {
                    if (candidateTime < bestTime) {
                        bestIndex = i32(index);
                        bestTime = candidateTime;
                        bestDistance = candidateDistance;
                    }
                } else if (candidateTime < bestTime - kSkin) {
                    bestIndex = i32(index);
                    bestTime = candidateTime;
                    bestDistance = candidateDistance;
                }
            } else if (candidateTime - kSkin < bestTime && candidateDistance < bestDistance) {
                bestIndex = i32(index);
                bestTime = candidateTime;
                bestDistance = candidateDistance;
            }
        }
    } else {
        for (u32 index = passFirst_; index < reportCount_; index++) {
            const Report& candidate = reports_[index];
            if (!(candidate.flags & contact::Embedded)) continue;
            const f32 candidateDistance = distanceFromOld(candidate);
            if (candidateDistance < bestDistance) {
                bestIndex = i32(index);
                bestDistance = candidateDistance;
            }
        }
    }

    if (bestIndex == -1 && (colFlags & kPassBackFace)) {
        for (u32 index = passFirst_; index < reportCount_; index++) {
            const Report& candidate = reports_[index];
            if (!(candidate.flags & contact::BackFace)) continue;
            const f32 candidateDistance = distanceFromOld(candidate);
            if (candidateDistance < bestDistance) {
                bestIndex = i32(index);
                bestDistance = candidateDistance;
            }
        }
    }

    if (bestIndex == -1) {
        stop = true;
        owner.cur.t = savedOldPosition;
        return nullptr;
    }

    Report& taken = reports_[size_t(bestIndex)];
    owner.cur = taken.matrix;  // 0x62F880
    if (taken.flags & kGround) groundLatch_ = true;
    taken.taken = true;
    if (!(taken.flags & kWall)) {
        reportFlags_ |= kGround;
        flags_ |= flag::OnGround;

        // A COB whose modifier has 0x20000 takes the character as its child (a lift, a secret
        // door); any other COB drops the father (docs/formats/physics.md, 2.4)
        const auto* instance = static_cast<const LyN::CollisionObject::Instance*>(taken.cob);
        if (objects_ && instance) objects_->groundOn(*instance, (instance->cob.mdfFlags & kModifierTakesChild) != 0);
    } else {
        reportFlags_ |= kWall;
        if (prePass) owner.cur.t = {owner.cur.t.x, owner.cur.t.y, savedOldPosition.z};
    }

    if (prePass) owner.old = taken.matrix;
    keptCount_++;
    if (lastKept_ == -1) {
        lastKept_ = firstKept_ = bestIndex;
        taken.link = -1;
    } else {
        taken.link = lastKept_;
        lastKept_ = bestIndex;
    }

    return &taken;
}

// 0x7B8F60: the COBs the DYN's broadphase pairs it with. The game reads the pairs of its
// sweep-and-prune reference; here, every COB whose world box overlaps the shapes' spheres at the
// old and current transforms (a superset of the pairs; the triangle tests decide).
void Dyn::collideCandidates(Owner& owner, bool prePass, u32 iteration, u32& colFlags) {
    if (!world_ || zdms_.empty()) return;
    Vec3 boxMin{kFar, kFar, kFar};
    Vec3 boxMax{-kFar, -kFar, -kFar};
    for (const Zdm& shape : zdms_) {
        f32 radius = 0;
        if (shape.type == Zdm::kSphere) {
            radius = shape.radius;
        } else if (shape.type == Zdm::kEllipsoid) {
            radius = maxOf3(shape.radii);
        }

        if (shape.type == Zdm::kBox) {
            radius = std::sqrt(LyN::Math::lengthSq(scale(sub(shape.max, shape.min), 0.5f)));
        }

        if (owner.cur.scaled() && !(shape.flags & Zdm::kFlagRadiusUnscaled)) {
            radius *= maxOf3(LyN::Math::scaleOf(owner.cur));
        }

        radius += kBroadphaseMargin;
        for (const LyN::Math::TrMatrix* transform : {&owner.cur, &owner.old}) {
            const Vec3 center = LyN::Math::mulPoint(*transform, shape.center);
            boxMin = {std::min(boxMin.x, center.x - radius), std::min(boxMin.y, center.y - radius),
                      std::min(boxMin.z, center.z - radius)};
            boxMax = {std::max(boxMax.x, center.x + radius), std::max(boxMax.y, center.y + radius),
                      std::max(boxMax.z, center.z + radius)};
        }
    }

    std::vector<const LyN::CollisionObject::Instance*> candidates;
    world_->query(boxMin, boxMax, candidates);
    for (const LyN::CollisionObject::Instance* instance : candidates) {
        // The pair filter: an active object, an applied modifier of type 0 whose object isn't in
        // the DYN's list (DYN_UnColAdd, 0x74F610); the father's COB only from the second pass
        if (!instance->active || !(instance->cob.mdfFlags & kModifierApplied) || instance->cob.type != 0 ||
            unCol(instance->objectKey)) {
            continue;
        }

        if (objects_ && !objects_->inRange(*instance)) continue;
        if (objects_ && objects_->isFather(*instance) && (prePass || iteration == 0)) continue;
        collideCob(owner, *instance, prePass, colFlags);
    }
}

void Dyn::unColAdd(u32 objectKey) {
    // 0x74D940 (the array grows by 5)
    if (objectKey) unCol_.push_back(objectKey);
}

void Dyn::unColRemove(u32 objectKey) {
    // 0x74E4B0: the first match, the last entry moved into its place
    if (!objectKey) return;
    for (size_t i = 0; i < unCol_.size(); i++) {
        if (unCol_[i] != objectKey) continue;
        if (i != unCol_.size() - 1) unCol_[i] = unCol_.back();
        unCol_.pop_back();
        return;
    }
}

bool Dyn::unCol(u32 objectKey) const {
    // 0x74F610
    if (!objectKey) return false;
    for (u32 key : unCol_)
        if (key == objectKey) return true;

    return false;
}

// 0x7BAD20.
void Dyn::collideCob(Owner& owner, const LyN::CollisionObject::Instance& instance, bool prePass, u32& colFlags) {
    if (!prePass) {
        // Every shape up to the first disabled one: a disabled shape ends the loop (the exe's
        // `while (i < n && !(flags & 2))`; known-bugs.md)
        for (u32 zdmIndex = 0; zdmIndex < zdms_.size() && !(zdms_[zdmIndex].flags & Zdm::kFlagDisabled); zdmIndex++) {
            computeShapeGlobalVars(owner, zdmIndex, instance);
            collideShapeWithCob(zdmIndex, colFlags);
        }

        return;
    }

    // The pre-pass: carry the character from the COB's old transform to its current one; collide
    // from there if that moves it more than 1 mm (doors pushing the player)
    const Vec3 offset = sub(owner.cur.t, instance.oldMatrix.t);
    const Vec3 localOffset = LyN::Math::mulVector(LyN::Math::invert(instance.oldMatrix), offset);  // 0xB65330
    const Vec3 carried = add(LyN::Math::mulVector(instance.matrix, localOffset), instance.matrix.t);

    if (!LyN::Math::isNear(carried, owner.cur.t, kSkin)) {
        owner.old.t = carried;
        collideCob(owner, instance, false, colFlags);
    }
}

// 0x7B90F0 ComputeShapeGlobalVars: the shape's old and new centres in the COB's space, the sweep
// and the swept cube.
void Dyn::computeShapeGlobalVars(Owner& owner, u32 zdmIndex, const LyN::CollisionObject::Instance& instance) {
    Sweep& sweep = sweep_;
    if (zdmIndex == 0) {
        sweep.cobMatrix = instance.matrix;  // +0x1C8
        if (!LyN::Math::uniformScale(sweep.cobMatrix)) LyN::Math::dropScale(sweep.cobMatrix);
        sweep.cobInverse = LyN::Math::invert(sweep.cobMatrix);  // +0x138
        sweep.cob = &instance;  // +0xA4
    }

    const Zdm& shape = zdms_[zdmIndex];
    Vec3 center = shape.center;
    f32 radius = 0;

    if (shape.type == Zdm::kSphere) {
        radius = shape.radius;
    } else if (shape.type == Zdm::kEllipsoid) {
        radius = maxOf3(shape.radii);
    } else {
        // Box: the centre of its box and half its diagonal (not used by any shipped .dyn)
        center = add(scale(add(shape.min, shape.max), 0.5f), shape.center);
        radius = std::sqrt(LyN::Math::lengthSq(scale(sub(shape.max, shape.min), 0.5f)));
    }

    sweep.worldRadius = radius;
    if (!(shape.flags & Zdm::kFlagRadiusUnscaled) && owner.cur.scaled()) {
        sweep.worldRadius = sweep.worldRadius * maxOf3(LyN::Math::scaleOf(owner.cur));
    }

    const Vec3 worldNewCenter = LyN::Math::mulPoint(owner.cur, center);
    sweep.newCenter = LyN::Math::mulPoint(sweep.cobInverse, worldNewCenter);
    const Vec3 worldOldCenter = LyN::Math::mulPoint(owner.old, center);
    sweep.oldCenter = LyN::Math::mulPoint(sweep.cobInverse, worldOldCenter);
    sweep.displacement = sub(sweep.newCenter, sweep.oldCenter);
    sweep.length = std::sqrt(LyN::Math::lengthSq(sweep.displacement));
    sweep.direction = LyN::Math::isZero(sweep.displacement) ? Vec3{0, 0, 0} : LyN::Math::normalized(sweep.displacement);
    sweep.midpoint = add(scale(sub(sweep.newCenter, sweep.oldCenter), 0.5f), sweep.oldCenter);
    sweep.halfSize = LyN::Math::distance(sweep.midpoint, sweep.oldCenter);
    sweep.radius = sweep.worldRadius;
    if (sweep.cobMatrix.scaled()) {
        sweep.radius = (1.0f / maxOf3(LyN::Math::scaleOf(sweep.cobMatrix))) * sweep.radius;
    }

    sweep.halfSize = sweep.halfSize + sweep.radius;
    if (shape.type == Zdm::kEllipsoid) {
        sweep.sphereCenter = {sweep.oldCenter.x / shape.radii.x, sweep.oldCenter.y / shape.radii.y,
                              sweep.oldCenter.z / shape.radii.z};
        sweep.sphereRadius = 1.0f;
    } else {
        sweep.sphereCenter = sweep.oldCenter;
        sweep.sphereRadius = sweep.radius;
    }
}

// 0x7BB470: one shape against one COB, by its octree or every triangle.
void Dyn::collideShapeWithCob(u32 zdmIndex, u32& colFlags) {
    const LyN::CollisionObject::Instance& instance = *sweep_.cob;
    if (instance.cob.crossable & crossable_) return;  // a crossable COB for this DYN
    const Vec3 sweptMax = {sweep_.midpoint.x + sweep_.halfSize, sweep_.midpoint.y + sweep_.halfSize,
                           sweep_.midpoint.z + sweep_.halfSize};  // 0x7BA230
    const Vec3 sweptMin = {sweep_.midpoint.x - sweep_.halfSize, sweep_.midpoint.y - sweep_.halfSize,
                           sweep_.midpoint.z - sweep_.halfSize};
    const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
    static const bool bruteForce = Gear::switchGet("ZD_DYN_BRUTE") != nullptr;  // debugging: skip the octree

    if (geometry.octree.nodes.empty() || bruteForce) {
        for (u32 elementIndex = 0; elementIndex < geometry.elements.size(); elementIndex++) {
            const LyN::CollisionObject::Geometry::Element& element = geometry.elements[elementIndex];
            if (element.normals.empty()) continue;
            for (u32 triangleIndex = 0; triangleIndex < element.triangles.size(); triangleIndex++) {
                if (crossable_ && !geometry.materials.empty()) {
                    // The layer-0 material's crossable mask (0x737480; the 4-entry cache doesn't change the result)
                    const LyN::CollisionObject::GameMaterial& gameMaterial = LyN::CollisionObject::findMaterial(
                        instance.gml.get(), geometry.materialId(0, elementIndex, triangleIndex));
                    if (gameMaterial.crossable & crossable_) continue;
                }

                testAndCollideTriangle(zdmIndex, elementIndex, triangleIndex, sweptMin, sweptMax, colFlags);
            }
        }

        return;
    }

    visited_.assign((geometry.triangleCount >> kBitsetWordShift) + 1, 0);
    collideOctreeNode(zdmIndex, 0, colFlags);
}

// 0x7BB370 ZDMCollideOctreeNodeRecursive.
void Dyn::collideOctreeNode(u32 zdmIndex, u16 node, u32& colFlags) {
    const LyN::K3D::Octree& octree = sweep_.cob->geometry->octree;
    if (node >= octree.nodes.size()) return;
    const LyN::K3D::Octree::Node& treeNode = octree.nodes[node];
    const Vec3 nodeMin = nodeCorner(octree, treeNode.qmin);
    const Vec3 nodeMax = nodeCorner(octree, treeNode.qmax);

    if (nodeMin.x == kNodeUnused) return;  // 0xCA9538
    if (!boxTouches(sweep_.midpoint, sweep_.halfSize, nodeMin, nodeMax)) return;
    collideOctreeLeaf(zdmIndex, node, colFlags);
    const u32 kind = treeNode.info & kNodeKindMask;

    // kept: an if chain compiles to other instructions (checked)
    const u16 count = kind == kNodeKindTwoChildren     ? 2
                      : kind == kNodeKindFourChildren  ? 4
                      : kind == kNodeKindEightChildren ? 8
                                                       : 0;  // 0x512290
    const u16 firstChild = kind ? u16(treeNode.info >> kNodeFirstChildShift) : 0;

    for (u16 child = 0; child < count; child++) collideOctreeNode(zdmIndex, u16(firstChild + child), colFlags);
}

// 0x7BB010 ZDMCollideOctreeNode: a leaf's triangles, each once per shape (the visited bitset).
void Dyn::collideOctreeLeaf(u32 zdmIndex, u16 node, u32& colFlags) {
    const LyN::CollisionObject::Instance& instance = *sweep_.cob;
    if (instance.cob.crossable & crossable_) return;
    const Vec3 sweptMax = {sweep_.midpoint.x + sweep_.halfSize, sweep_.midpoint.y + sweep_.halfSize,
                           sweep_.midpoint.z + sweep_.halfSize};
    const Vec3 sweptMin = {sweep_.midpoint.x - sweep_.halfSize, sweep_.midpoint.y - sweep_.halfSize,
                           sweep_.midpoint.z - sweep_.halfSize};
    const LyN::CollisionObject::Geometry& geometry = *instance.geometry;

    for (const LyN::K3D::Octree::List& list : geometry.octree.nodes[node].lists) {
        const u32 elementIndex = list.element;
        if (elementIndex >= geometry.elements.size()) continue;
        const LyN::CollisionObject::Geometry::Element& element = geometry.elements[elementIndex];
        if (element.triangles.empty() || element.normals.empty()) continue;
        const u32 base = geometry.firstTriangle[elementIndex];
        for (u16 triangleIndex : list.triangles) {
            if (triangleIndex >= element.triangles.size()) continue;
            if (crossable_ && !geometry.materials.empty()) {
                const LyN::CollisionObject::GameMaterial& gameMaterial = LyN::CollisionObject::findMaterial(
                    instance.gml.get(), geometry.materialId(0, elementIndex, triangleIndex));
                if (gameMaterial.crossable & crossable_) continue;
            }

            const u32 bit = base + triangleIndex;

            // kept: the bit is built twice, a named local changes the code (checked)
            if (visited_[bit >> kBitsetWordShift] & (1u << (bit & kBitsetBitMask))) continue;  // 0x7BE220
            visited_[bit >> kBitsetWordShift] |= 1u << (bit & kBitsetBitMask);  // 0x7BA600
            testAndCollideTriangle(zdmIndex, elementIndex, triangleIndex, sweptMin, sweptMax, colFlags);
        }
    }
}

// 0x7BA650 TestAndCollideTriangleIfNeeded: the back-face bit, the swept cube against the
// triangle's box, then the shape's test.
void Dyn::testAndCollideTriangle(u32 zdmIndex, u32 elementIndex, u32 triangleIndex, Vec3 sweptMin, Vec3 sweptMax,
                                 u32& colFlags) {
    const LyN::CollisionObject::Geometry& geometry = *sweep_.cob->geometry;

    // 0x7BA650 snaps the face normal in place, on its first test
    const Vec3 faceNormal = geometry.normalSnapped(elementIndex, triangleIndex);
    if (LyN::Math::isZero(faceNormal)) return;
    if (kBackFaceEpsilon <
        (faceNormal.x * sweep_.direction.x + faceNormal.y * sweep_.direction.y) + faceNormal.z * sweep_.direction.z) {
        colFlags |= kPassBackFace;
    }

    const auto& triangle = geometry.elements[elementIndex].triangles[triangleIndex];

    // The triangle's corners (the exe's a, b, c)
    const Vec3 cornerA = geometry.points[triangle[0]];
    const Vec3 cornerB = geometry.points[triangle[1]];
    const Vec3 cornerC = geometry.points[triangle[2]];

    auto maxOf = [](f32 valueA, f32 valueB, f32 valueC) {
        f32 largest = valueB;
        if (0 <= valueA - largest) largest = valueA;
        return 0 <= largest - valueC ? largest : valueC;
    };

    auto minOf = [](f32 valueA, f32 valueB, f32 valueC) {
        f32 smallest = valueB;
        if (0 <= smallest - valueA) smallest = valueA;
        return 0 <= valueC - smallest ? smallest : valueC;
    };

    if (!(sweptMin.x <= maxOf(cornerA.x, cornerB.x, cornerC.x)) ||
        !(minOf(cornerA.x, cornerB.x, cornerC.x) <= sweptMax.x)) {
        return;
    }

    if (!(sweptMin.y <= maxOf(cornerA.y, cornerB.y, cornerC.y)) ||
        !(minOf(cornerA.y, cornerB.y, cornerC.y) <= sweptMax.y)) {
        return;
    }

    if (!(sweptMin.z <= maxOf(cornerA.z, cornerB.z, cornerC.z)) ||
        !(minOf(cornerA.z, cornerB.z, cornerC.z) <= sweptMax.z)) {
        return;
    }

    switch (zdms_[zdmIndex].type) {
        case Zdm::kSphere:
            collideSphereTriangle(zdmIndex, elementIndex, triangleIndex, faceNormal, colFlags);
            break;
        default: {
            // Boxes (0x7BB9F0) and ellipsoids (0x7BD2D0): no shipped .dyn uses them (OT-0471)

            break;
        }
    }
}

// 0x7BD850: the sphere swept against a triangle (Wml's FindIntersection, 0xBBA750), then the
// contact: the centre stops 1 mm short, or is pushed out (666: along the face normal to r + 1 mm;
// 667: along it until it clears the edge point).
void Dyn::collideSphereTriangle(u32 zdmIndex, u32 elementIndex, u32 triangleIndex, Vec3 faceNormal, u32& colFlags) {
    const LyN::CollisionObject::Geometry& geometry = *sweep_.cob->geometry;
    const auto& triangle = geometry.elements[elementIndex].triangles[triangleIndex];

    // The triangle's corners (the exe's a, b, c)
    const Vec3 cornerA = geometry.points[triangle[0]];
    const Vec3 cornerB = geometry.points[triangle[1]];
    const Vec3 cornerC = geometry.points[triangle[2]];
    const LyN::Math::Wml::Triangle wmlTriangle{cornerA, sub(cornerB, cornerA), sub(cornerC, cornerA)};  // 0xBBA5B0
    const Vec3 velocity = scale(sweep_.direction, sweep_.length);  // 0x7B8F10
    const LyN::Math::Wml::Sphere sphere{sweep_.sphereCenter, sweep_.sphereRadius};
    f32 time = 0;
    int quantity = 0;
    Vec3 points[kMaxContactPoints];

    if (!LyN::Math::Wml::findIntersection(wmlTriangle, {0, 0, 0}, sphere, velocity, time, kTMax, quantity, points)) {
        return;
    }

    if (!(time <= 1.0f)) return;
    if (0 < time && kSnapTime > time) time = 0;
    f32 distance = time * sweep_.length;
    distance = distance - kSkin;
    u32 localFlags = 0;
    Report contactReport;

    if (f32(quantity) == kQuantityEmbedded) {
        localFlags |= kPassEmbedded;
        const Vec3 contactPoint = points[0];
        Vec3 push = LyN::Math::normalized(faceNormal);
        push = scale(push, sweep_.sphereRadius + kSkin);
        Vec3 newCenter = add(contactPoint, push);
        if (buildReport(contactReport, zdmIndex, contactPoint, newCenter, faceNormal, triangleIndex, elementIndex,
                        distance, localFlags)) {
            colFlags |= localFlags;
            contactReport.flags |= contact::Embedded;
            pushReport(contactReport);
        }
    } else if (f32(quantity) == kQuantityEdge) {
        localFlags |= kPassEdge;
        const Vec3 contactPoint = points[0];
        Vec3 offset;
        if (distance == -1.0f) {  // never true in practice: dist is already t·len − 1 mm here (known-bugs.md)
            localFlags |= kPassEmbedded;
            offset = sub(contactPoint, sweep_.sphereCenter);
        } else {
            offset = sub(contactPoint, sweep_.newCenter);
        }

        const Vec3 normal = faceNormal;
        const f32 lengthSquared = LyN::Math::lengthSq(offset);
        const f32 radiusSquared = sweep_.radius * sweep_.radius;
        const f32 normalDotOffset = (offset.x * normal.x + offset.y * normal.y) + offset.z * normal.z;
        const f32 pushDistance =
            std::sqrt((normalDotOffset * normalDotOffset + radiusSquared) - lengthSquared) + normalDotOffset;
        const Vec3 push = scale(normal, pushDistance + kSkin);

        if (0 > pushDistance || !std::isfinite(f64(pushDistance))) return;
        Vec3 newCenter = add(distance == -1.0f ? sweep_.sphereCenter : sweep_.newCenter, push);
        if (buildReport(contactReport, zdmIndex, contactPoint, newCenter, faceNormal, triangleIndex, elementIndex,
                        distance, localFlags)) {
            colFlags |= localFlags;
            contactReport.flags |= contact::Edge;
            pushReport(contactReport);
        }
    } else {
        Vec3 newCenter = add(scale(sweep_.direction, distance), sweep_.oldCenter);
        for (int k = 0; k < quantity; k++) {
            if (buildReport(contactReport, zdmIndex, points[k], newCenter, faceNormal, triangleIndex, elementIndex,
                            distance, localFlags)) {
                pushReport(contactReport);
                colFlags |= localFlags;
            }
        }
    }
}

// 0x7BBF60 b_ComputeReport: the report in world space, ground or wall, the max-step test, and the
// object's transform at the contact.
bool Dyn::buildReport(Report& contactReport, u32 zdmIndex, Vec3 contactPoint, Vec3& newCenter, Vec3 faceNormal,
                      u32 triangleIndex, u32 elementIndex, f32 distance, u32& localFlags) {
    const Sweep& sweep = sweep_;
    const LyN::CollisionObject::Instance& instance = *sweep.cob;
    contactReport = Report{};
    contactReport.cob = &instance;
    contactReport.triangleNormal = LyN::Math::normalized(LyN::Math::mulVector(sweep.cobMatrix, faceNormal));
    contactReport.point = LyN::Math::mulPoint(sweep.cobMatrix, contactPoint);
    contactReport.speed = speed_;
    Vec3 gravityDirection = LyN::Math::isZero(gravity_) ? Vec3{0, 0, -1.0f} : LyN::Math::normalized(gravity_);
    const Vec3 up{-gravityDirection.x, -gravityDirection.y, -gravityDirection.z};
    const f32 upDotNormal = (up.x * contactReport.triangleNormal.x + up.y * contactReport.triangleNormal.y) +
                            up.z * contactReport.triangleNormal.z;
    const Zdm& shape = zdms_[zdmIndex];

    if (!(shape.flags & Zdm::kFlagWallOnly)) {
        contactReport.flags |= wallCos_ <= std::fabs(upDotNormal) ? kGround : kWall;  // a ceiling counts as ground
    } else {
        if (wallCos_ <= upDotNormal) return false;  // wall-only shape: floor-like contacts are dropped
        contactReport.flags |= kWall;
    }

    if ((contactReport.flags & kWall) && maxStep_ != 0) {
        // Max step: walk the COB's surface up from the contact (RAY_ReaperParamSetI(2, 1, 1),
        // RAY_ReaperParamSetF(3, r, 1), F0 = √(1 − MaxStep²)); a wall whose top is less than
        // MaxStep above the bottom of the sphere at its old centre is no wall
        LyN::CollisionObject::ReaperParams params;
        params.floorValue = 1;
        params.floorFlag = 1;
        params.maxHeight = sweep.worldRadius;
        params.maxHeightFlag = 1;
        const f32 oneMinusStepSquared = 1.0f - maxStep_ * maxStep_;
        params.floorCos = std::sqrt(oneMinusStepSquared);
        const Vec3 negatedNormal{-contactReport.triangleNormal.x, -contactReport.triangleNormal.y,
                                 -contactReport.triangleNormal.z};
        LyN::CollisionObject::ReaperResult result;

        LyN::CollisionObject::reaperStartOnDynCol(instance.matrix, contactReport.point, negatedNormal, up,
                                                  *instance.geometry, elementIndex, triangleIndex, params, result);
        const f32 down = -sweep.worldRadius;
        const Vec3 lift{up.x * down, up.y * down, up.z * down};
        const Vec3 foot = add(LyN::Math::mulPoint(sweep.cobMatrix, sweep.oldCenter), lift);
        const Vec3 offset = sub(result.point, foot);

        if ((offset.x * up.x + offset.y * up.y) + offset.z * up.z < maxStep_) return false;
    }

    contactReport.triangle = triangleIndex;
    contactReport.element = elementIndex;
    contactReport.zdm = zdmIndex;
    contactReport.link = -1;
    contactReport.distance = distance;
    const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
    contactReport.gmat0 =
        &LyN::CollisionObject::findMaterial(instance.gml.get(), geometry.materialId(0, elementIndex, triangleIndex));
    contactReport.gmat1 =
        &LyN::CollisionObject::findMaterial(instance.gml2.get(), geometry.materialId(1, elementIndex, triangleIndex));
    contactReport.material = i32(contactReport.gmat0->id);
    contactReport.soundMaterial = i32(contactReport.gmat1->soundId);
    if (localFlags & kPassEmbedded) contactReport.flags |= contact::Embedded;
    if (localFlags & kPassEdge) contactReport.flags |= contact::Edge;
    if (localFlags & kPassBackFace) contactReport.flags |= contact::BackFace;
    bool rotate = false;
    if (!groundLatch_) {
        f32 along = 0;
        if (LyN::Math::lengthSq(speed_) != 0) {
            const Vec3 speedDirection = LyN::Math::normalized(speed_);
            const Vec3 localDirection = LyN::Math::normalized(LyN::Math::mulVector(sweep.cobInverse, speedDirection));
            along = (localDirection.x * sweep.direction.x + localDirection.y * sweep.direction.y) +
                    localDirection.z * sweep.direction.z;
        }

        const Vec3 off = LyN::Math::mulVector(owner_->cur, shape.center);
        rotate = !((std::fabs(off.x) <= kOffAxisLimit && std::fabs(off.y) <= kOffAxisLimit) || kAlongLimit <= along);
    }

    contactReport.matrix = owner_->cur;
    const Vec3 delta = sub(newCenter, sweep.oldCenter);
    if (rotate) {
        // A shape off the object's Z axis turns the object about it (0x7BBF60's other branch);
        // no shipped .dyn has one: the turn isn't implemented (OT-0052)
    }

    const f32 length = std::sqrt(LyN::Math::lengthSq(delta));
    if (!(kMinCenterMove < length) && !(contactReport.flags & contact::Embedded)) {
        newCenter = sweep.oldCenter;  // the caller's centre too
        contactReport.flags |= contact::NoMove;
        localFlags |= kPassNoMove;
        contactReport.matrix = owner_->old;
    } else {
        const Vec3 worldDelta = LyN::Math::mulVector(sweep.cobMatrix, delta);
        contactReport.matrix = owner_->old;
        contactReport.matrix.t = add(worldDelta, owner_->old.t);
    }

    if (shape.type == Zdm::kBox) {
        contactReport.responseNormal = contactReport.triangleNormal;
        return true;
    }

    if (shape.type != Zdm::kSphere && shape.type != Zdm::kEllipsoid) return true;
    contactReport.responseNormal =
        LyN::Math::normalized(LyN::Math::mulVector(sweep.cobMatrix, sub(newCenter, contactPoint)));
    return true;
}

// 0x7C1B30 UpdateLinearSpeedAfterCollision: keep the tangential part × slide and the normal part
// × bounce; on the ground, slow contacts fade the slide over TimeToStop.
void Dyn::updateLinearSpeedAfterCollision(const Report& contactReport) {
    f32 slide = contactReport.gmat0 ? contactReport.gmat0->slide : 1.0f;
    const f32 bounce = contactReport.gmat0 ? contactReport.gmat0->bounce : 0.0f;
    const Vec3 normal =
        (contactReport.flags & contact::Edge) ? contactReport.triangleNormal : contactReport.responseNormal;
    const f32 speedLength = std::sqrt(LyN::Math::lengthSq(speed_));

    if (!(contactReport.flags & kWall)) {
        const f32 tractionLength = std::sqrt(LyN::Math::lengthSq(traction_));
        if (minSpeed_ < speedLength || minTraction_ < tractionLength) {
            stopTimer_ = 0;
        } else {
            stopTimer_ = stopTimer_ + frameDt_;
            if (timeToStop_ < stopTimer_) stopTimer_ = timeToStop_;
            slide = ((timeToStop_ - stopTimer_) / timeToStop_) * slide;
        }
    }

    const f32 normalSpeed = -((normal.x * speed_.x + normal.y * speed_.y) + normal.z * speed_.z);
    const f32 bounceFactor = 0.0f <= normalSpeed ? bounce : 1.0f;
    const Vec3 normalVelocity{normal.x * normalSpeed, normal.y * normalSpeed, normal.z * normalSpeed};
    const Vec3 tangential{speed_.x + normalVelocity.x, speed_.y + normalVelocity.y, speed_.z + normalVelocity.z};
    const Vec3 normalPart{normalVelocity.x * bounceFactor, normalVelocity.y * bounceFactor,
                          normalVelocity.z * bounceFactor};
    const Vec3 slid{tangential.x * slide, tangential.y * slide, tangential.z * slide};

    speed_ = {normalPart.x + slid.x, normalPart.y + slid.y, normalPart.z + slid.z};
}

}  // namespace LyN::Dynamics
