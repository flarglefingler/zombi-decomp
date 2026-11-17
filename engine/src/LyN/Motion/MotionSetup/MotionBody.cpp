#include "Motion/MotionSetup/MotionBody.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "Motion/HitSurface.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MtnEffector.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsWorld.h"
#include "Math/matrix.h"
#include "Math/matrix_interp.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// MotionBody (source): the engine's side of a .mtn body (0x73C050 and its type's vtables, the
// per-frame calls 0x741220 pre-physics, 0x741D70 write-back and 0x742030 evolutions;
// docs/formats/motion.md 1c, 4.3, 4.5, 4.8). create() makes the library body and its wrapper,
// applyProperties() applies the properties (0x73E0F0), createShapes() makes the shapes (0x7A7020
// and each shape's vt+8); target(), prePhysics() and writeBack() follow the body's object or bone.
// Built with -ffp-contract=off: a function that mirrors one exe routine stays whole.

namespace LyN::Motion {

namespace {

// The wrapper's move modes (PhysicsBody::moveMode, vt+0x14C)
constexpr u32 kMoveModeLimp = 0;       // keyframed off, the parent's motor off: teleported to its target when left
constexpr u32 kMoveModeKeyframed = 1;  // keyframed on: driven by velocity (0x7267B0)
constexpr u32 kMoveModePowered = 2;    // the parent's motor on: its joint's motor toward the animation (0x7264D0)
constexpr u32 kMoveModeStatic = 3;     // a static body: teleported to its target

// m_linkedEntityType (+0x2C): what the body follows
constexpr u32 kLinkedToObject = 0;  // the object's matrix
constexpr u32 kLinkedToBone = 1;    // a skeleton bone's matrix in the world

// The .mtn shape's m_flags bits (+0x88, Shape::flags)
constexpr u32 kShapeFlagNoDetection = 0x1;       // no collision detection (0x7A7020)
constexpr u32 kShapeFlagNoContactReports = 0x2;  // no contact reports (0x7A7020)
constexpr u32 kShapeFlagEntryFlag10 = 0x4;       // the library entry's flag 0x10 (0x7433E0)

// A repulsive zone's skeleton bones: A0, A1, B0, B1 (RepulsiveZone::adaptToSkeletonBone)
constexpr int kRepulsiveBoneCount = 4;

// 0x7A7360 -> 0x7366E0 -> 0x881980: the quickhull's tolerance (0x3CF5C28F)
constexpr f32 kHullTolerance = 0.03f;

// A body's density times this is its library entry's (kg/m^3, docs/formats/motion.md 1c: "x 1000")
constexpr f32 kDensityToEntryDensity = 1000.0f;

// 0xD0E1D0's lane 2: a body within 1e-4 of its target on every row's x, y and z is left where it is
constexpr f32 kAtTargetTolerance = std::bit_cast<f32>(0x38D1B717u);

// 0x7267B0's limits: 100 m/s (0xC6B154), 1000 x pi rad/s (0xD25100 x 0xCA2E80, MULSS)
constexpr f32 kDriveMaxLinearSpeed = 100.0f;
constexpr f32 kDriveMaxAngularSpeed = 1000.0f * 3.1415927f;

}  // namespace

void MotionBody::create(PhysicsEntity& entity) {
    // A floating zone's effects first (its vt+0x18, 0x73CEB0, which 0x7C8150 runs before 0x750C90)
    if (data_.type == Body::kFloating) resolveFloatingEffects();

    // vt+0xC by type: the library body (0x878D90 static, 0x8801F0 rigid), its wrapper (0x7237B0)
    std::unique_ptr<LyN::MotionLibrary::Body> libraryBody;
    const bool isStatic = data_.type == Body::kStatic || data_.type == Body::kFloating;
    if (isStatic) {
        libraryBody = std::make_unique<LyN::MotionLibrary::Body>(LyN::MotionLibrary::Body::kStatic);
    } else {
        libraryBody = std::make_unique<LyN::MotionLibrary::RigidBody>();
    }

    PhysicsBody& physicsBody = entity.addBody(std::move(libraryBody));

    switch (data_.type) {
        case Body::kFloating:  // 0x724F70: a phantom (0x878C80), overlaps (0x79BAC0), floating (0x7291A0)
            physicsBody.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            physicsBody.flags |= PhysicsBody::kFlagOverlaps | PhysicsBody::kFlagFloatingZone;
            break;
        case Body::kRepulsive:  // 0x725000: a keyframed phantom, overlaps, repulsive (0x79D760)
            physicsBody.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            physicsBody.flags |= PhysicsBody::kFlagOverlaps | PhysicsBody::kFlagRepulsiveZone;
            physicsBody.setKeyframed(true);
            break;
        case Body::kDoor:  // 0x724E50: a keyframed phantom, overlaps, door (0x79EC40)
            physicsBody.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            physicsBody.flags |= PhysicsBody::kFlagOverlaps | PhysicsBody::kFlagDoorZone;
            physicsBody.setKeyframed(true);
            break;
        default:
            break;
    }

    // 0x741160: bound both ways
    wrapper_ = &physicsBody;
    physicsBody.motionBody = this;

    // 0x741160: binding the wrapper also sets its applied bit from the modifier and
    // its object's vt+0x68 (0x710B60). An initially disabled object need not produce
    // a later apply-change notification, so the creation path must set it here.
    physicsBody.setApplied(owner_.applied() && (!owner_.owner() || owner_.owner()->controlAppliedGet()));
    applyProperties();

    if (data_.type == Body::kRepulsive && data_.repulsive) {
        // 0x73E8C0's tail: the strength (vt+0x138) and rotation factor (vt+0x140), all round (the
        // .mtn flag 0x400 -> 0x200, 0x743020), the centrifugal and movement influences, the
        // skeleton-following capsule (0x2000 -> 0x4000, 0x742FB0) and its bones
        const RepulsiveZone& zone = *data_.repulsive;
        physicsBody.repulsive.strength = zone.strength;
        physicsBody.repulsive.rotationFactor = zone.rotationFactor;
        physicsBody.flags = (data_.flags & kBodyFlagRepulsiveAllRound)
                                ? physicsBody.flags | PhysicsBody::kFlagRepulsiveAllRound
                                : physicsBody.flags & ~PhysicsBody::kFlagRepulsiveAllRound;
        physicsBody.repulsive.centrifugal = zone.centrifugalInfluence;
        physicsBody.repulsive.movement = zone.movementInfluence;
        physicsBody.flags = (data_.flags & kBodyFlagSkeletonCapsule)
                                ? physicsBody.flags | PhysicsBody::kFlagSkeletonCapsule
                                : physicsBody.flags & ~PhysicsBody::kFlagSkeletonCapsule;
        for (int i = 0; i < kRepulsiveBoneCount; i++) physicsBody.repulsive.bones[i] = zone.adaptToSkeletonBone[i];
    }

    // 0x73E4E0: a door zone's strengths (its .mtn's +0xE0, +0xE4 into the wrapper's +0xE4, +0xE8)
    if (data_.type == Body::kDoor && data_.door) {
        physicsBody.door.rotationStrength = data_.door->rotationStrength;
        physicsBody.door.centrifugalStrength = data_.door->centrifugalStrength;
    }

    // 0x73E630's tail: a floating zone's parameters into its wrapper (the density, the dampings by
    // their setters vt+0x110 .. +0x128, the rest as they are); the shot factor (+0x118) stays the
    // constructor's
    if (data_.type == Body::kFloating && data_.floating) {
        const FloatingZone& zone = *data_.floating;
        PhysicsBody::Floating& floating = physicsBody.floating;
        floating.density = zone.density;                                        // vt+0x110 (0x729230)
        floating.linearHorizontalDamping = zone.appliedLinearHorizontalDamping;  // vt+0x118 (0x729250)
        floating.linearVerticalDamping = zone.appliedLinearVerticalDamping;      // vt+0x120 (0x729270)
        floating.angularDamping = zone.appliedAngularDamping;                   // vt+0x128 (0x729210)
        floating.velocityUpMaxNorm = zone.velocityUpMaxNorm;
        floating.sleepingLinearVelocity = zone.appliedSleepingLinearVelocity;
        floating.sleepingAngularVelocity = zone.appliedSleepingAngularVelocity;
        floating.sleepingStillDuration = zone.appliedSleepingStillDuration;
        floating.wavePeriod = zone.wavePeriod;
        floating.waveHalfAmplitude = zone.waveHalfAmplitude;
        floating.waveSpeed = zone.waveSpeed;
    }
}

void MotionBody::resolveFloatingEffects() {
    // The after-loading's 0x73CEB0 (the body's vt+0x18, from 0x7C8150 before its physics side):
    // 0x742250 for both visual keys: the loader's object of that key (DAT_00DB9258 vt+0x28, a
    // reference taken, vt+0x1C), the templates the zone copies. [I] Here the world's model of the
    // key (wor::Objects::model: read once from its .obj), the engine's loaded objects by key; an
    // object-less (level) modifier has none. The sound (0x742140, at the file's read): its key and
    // SLib type, loaded as the contact sounds are
    if (!data_.floating) return;
    LyN::Objects::GameObject* object = owner_.owner();

    for (u32 i = 0; i < kFloatingEffectCount; i++) {
        floatingEffects_[i] = nullptr;
        const u32 key = i < data_.floating->visualFx.size() ? data_.floating->visualFx[i] : 0;
        if (key && object) floatingEffects_[i] = object->world().model(key);
    }

    floatingSound_ = {};
    if (!data_.floating->soundFx.empty()) {
        const FloatingZone::SoundFx& soundFx = data_.floating->soundFx[0];
        if (soundFx.key && soundFx.fileType) {
            floatingSound_ = {soundFx.key, soundFx.fileType};  // 0x742140: key and type both set
        }
    }
}

const SLibSound* MotionBody::floatingSound(u32 i) const {
    // +0xF8 + 4i (the one sound every shipped zone has, or none)
    if (i != 0 || !floatingSound_.key) return nullptr;
    return reinterpret_cast<const SLibSound*>(&floatingSound_);
}

void MotionBody::createShapes() {
    // Each .mtn shape's vt+8: the library shape on the library body at m_transformInBody (0x79FA10),
    // with the body's density (vt+0x4C, read before it's added) unless static (0x87B210), its
    // engine wrapper, then its properties (0x7A7020)
    PhysicsBody& physicsBody = *wrapper_;

    for (const Shape& fileShape : data_.shapes) {
        const LyN::MotionLibrary::Transform local = LyN::MotionLibrary::Transform::fromMat4(fileShape.transform());
        std::unique_ptr<LyN::MotionLibrary::Shape> libraryShape;
        f32 density = 0.0f;
        const bool volumetric = fileShape.type == Shape::kSphere || fileShape.type == Shape::kBox ||
                                fileShape.type == Shape::kCapsule || fileShape.type == Shape::kHull;

        if (volumetric && !physicsBody.isStatic()) density = physicsBody.density();

        switch (fileShape.type) {
            case Shape::kSphere:
                // 0x735850
                libraryShape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(fileShape.radius);
                break;
            case Shape::kBox:
                // 0x736270
                libraryShape = std::make_unique<LyN::MotionLibrary::ShapeBox>(fileShape.halfExtents);
                break;
            case Shape::kCapsule:
                // 0x735E90
                libraryShape =
                    std::make_unique<LyN::MotionLibrary::ShapeCapsule>(fileShape.halfLength, fileShape.radius);
                break;
            case Shape::kMesh: {  // 0x7A7430 -> 0x736A80 -> 0x881D10, the object's scale (0x881F10)
                std::shared_ptr<const MeshGeometry> geometry = owner_.meshGeometry(fileShape.geoKey);
                if (!geometry || !geometry->data) continue;

                auto meshShape = std::make_unique<LyN::MotionLibrary::ShapeMesh>(geometry->data);
                meshShape->scale = owner_.objectScale();
                setTriangleMaterials(*meshShape, *geometry);
                libraryShape = std::move(meshShape);

                break;
            }
            case Shape::kHull: {  // 0x7A7360 -> 0x7366E0 -> 0x881980 (quickhull within 0.03, 0x3CF5C28F)
                std::shared_ptr<const LyN::MotionLibrary::MeshData> mesh = owner_.meshData(fileShape.geoKey);
                if (!mesh) continue;

                const Gear::Vec3 scale = owner_.objectScale();
                std::vector<Gear::Vec3> points;
                for (const Gear::Vec3& point : mesh->points()) {
                    points.push_back({point.x * scale.x, point.y * scale.y, point.z * scale.z});
                }

                libraryShape =
                    LyN::MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), kHullTolerance);

                // [I] On a quickhull failure 0x881980 adds no library shape and 0x7366E0 goes on
                // with the null entry; the shape is skipped here (no .mtn hull of the data fails,
                // docs/deviations.md T49)
                if (!libraryShape) continue;

                break;
            }
            default:
                continue;
        }

        const u32 entry = physicsBody.library().addShape(std::move(libraryShape), local);
        if (density != 0.0f) {
            if (LyN::MotionLibrary::RigidBody* rigidBody = physicsBody.rigid()) {
                rigidBody->setShapeDensity(entry, density * kDensityToEntryDensity);
            }
        }

        physicsBody.shapes().push_back(std::make_unique<PhysicsShape>(physicsBody, entry, &fileShape));
        PhysicsShape& physicsShape = *physicsBody.shapes().back();

        // 0x7A7020: the group with its table rules (0x7A85A0), then the rules as loaded (0x7A8660:
        // the table's with m_flags 0x8, 0x7A82A0), the local group and rules, the query flags (the
        // table's with m_flags 0x10), the material (0x7A8750, [I] the .gml's: the library's
        // package), the detection and the reports (not on a mesh of a body that isn't static), the
        // entry's flag 0x10 (a sphere, box or capsule of a body that isn't static)
        physicsShape.setGroup(fileShape.collisionGroup, true);
        physicsShape.setRules(collisionRules(fileShape));
        physicsShape.setLocalGroup(fileShape.localGroup);
        physicsShape.setLocalRules(fileShape.localRules);
        physicsShape.setQueryFlags(queryFlags(fileShape));

        // 0x7A8750: the .gml's material of its game-material id (null, the default record's
        // handle, for an id the list lacks or without a list)
        if (auto gameMaterials = owner_.gameMaterials()) {
            physicsBody.library().entries()[entry].shape->material = gameMaterials->find(fileShape.gameMaterialId);
        } else {
            physicsBody.library().entries()[entry].shape->material = nullptr;
        }

        const bool meshOfMovable = fileShape.type == Shape::kMesh && !physicsBody.isStatic();
        if (!meshOfMovable) physicsShape.setDetects(!(fileShape.flags & kShapeFlagNoDetection));
        if (!meshOfMovable) physicsShape.setReports(!(fileShape.flags & kShapeFlagNoContactReports));
        if (!physicsBody.isStatic() && volumetric) {
            physicsShape.setFlag10(fileShape.flags & kShapeFlagEntryFlag10);  // 0x7433E0
        }
    }
}

void MotionBody::setTriangleMaterials(LyN::MotionLibrary::ShapeMesh& mesh, const MeshGeometry& geometry) {
    // 0x7A7A10, with a .gml and the .geo: each triangle's game material (0x511E00), the distinct
    // library materials in the order met (0x736D90 -> 0x881E60), each triangle's pick written at
    // its index within its element (known-bugs.md #64: the elements after the first overwrite the
    // first ones' picks; [I] the slots never written read 0), then each kept triangle's pick from
    // its original index (0x881810)
    std::shared_ptr<const GameMaterials> gameMaterials = owner_.gameMaterials();
    if (!gameMaterials) return;

    size_t total = 0;
    for (const auto& element : geometry.materialIds) total += element.size();

    std::vector<u32> pick(total, 0);
    std::vector<const LyN::MotionLibrary::Material*> table;
    for (const auto& element : geometry.materialIds) {
        for (size_t triangle = 0; triangle < element.size(); triangle++) {
            const LyN::MotionLibrary::Material* material = gameMaterials->find(element[triangle]);
            size_t tableIndex = 0;
            while (tableIndex < table.size() && table[tableIndex] != material) tableIndex++;
            if (tableIndex == table.size()) table.push_back(material);
            pick[triangle] = u32(tableIndex);
        }
    }

    mesh.triangleMaterials = std::move(table);
    const LyN::MotionLibrary::MeshData& meshData = *mesh.data;
    mesh.triangleMaterial.resize(meshData.triangles().size());
    for (size_t i = 0; i < meshData.triangles().size(); i++) {
        const u32 original = meshData.originalIndex(u32(i));
        mesh.triangleMaterial[i] = u8(original < pick.size() ? pick[original] : 0);
    }
}

void MotionBody::enableWriteBack() {
    // 0x72A2A0
    if (wrapper_) disabled = !wrapper_->enabled();
}

void MotionBody::applyProperties() {
    // 0x73E0F0, in its order
    PhysicsBody& physicsBody = *wrapper_;
    createShapes();
    const u32 flags = data_.flags;

    if (flags & kBodyFlagMass) {
        // 0x742DF0: the mass when it differs, is positive and the body has a volume
        if (!physicsBody.isStatic() && data_.mass != physicsBody.mass() && 0.0f < data_.mass &&
            physicsBody.volume() != 0.0f) {
            physicsBody.setMass(data_.mass);
        }
    } else {
        // 0x742A30: the density likewise
        if (!physicsBody.isStatic() && data_.density != physicsBody.density() && 0.0f < data_.density &&
            physicsBody.volume() != 0.0f) {
            physicsBody.setDensity(data_.density);
        }
    }

    physicsBody.setFlag4(flags & kBodyFlagContactAnalysis);          // 0x742F60 (vt+0xE4)
    physicsBody.setContactReports(flags & kBodyFlagContactReports);  // 0x742F10 (vt+0xEC)
    physicsBody.setEffectorOnContact(flags & kBodyFlagEffectorOnContact);  // 0x79B9B0
    if (!physicsBody.isStatic()) {
        physicsBody.setLinearDamping(data_.linearDamping);                      // 0x742D80
        physicsBody.setAngularDamping(data_.angularDamping);                    // 0x742900
        physicsBody.setSleepingLinearVelocity(data_.sleepingLinearVelocity);    // 0x743260
        physicsBody.setSleepingAngularVelocity(data_.sleepingAngularVelocity);  // 0x7431E0
        physicsBody.setSleepingStillDuration(data_.sleepingStillDuration);      // 0x7432E0

        // 0x743160, 0x742C20, 0x743090, 0x742BA0: each sensibility when not negative
        if (0.0f <= data_.shootSensibility) physicsBody.shootSensibility = data_.shootSensibility;
        if (0.0f <= data_.floatingZonesSensibility) physicsBody.floatingSensibility = data_.floatingZonesSensibility;
        if (0.0f <= data_.repulsiveZonesSensibility) {
            physicsBody.repulsiveSensibility = data_.repulsiveZonesSensibility;
        }

        if (0.0f <= data_.doorZonesSensibility) physicsBody.doorSensibility = data_.doorZonesSensibility;

        // 0x742970: the centre of mass, given (flag 0x4) or computed
        if (flags & kBodyFlagCenterOfMass) {
            physicsBody.setLocalCenterOfMass(data_.localCenterOfMass);
        } else {
            physicsBody.setAutomaticCenterOfMass();
        }

        // 0x742D10: type 1 or 2: keyframed for type 2
        if (data_.type == Body::kDynamic || data_.type == Body::kKeyframed) {
            physicsBody.setKeyframed(data_.type == Body::kKeyframed);
        }

        physicsBody.setGravityDisabled(flags & kBodyFlagNoGravity);  // 0x742CA0
    }

    physicsBody.setEnabled(!disabled);  // 0x742B50 (the flag 0x40)
    if (!physicsBody.isStatic()) physicsBody.setCanSleep(!(flags & kBodyFlagNeverSleeps));  // 0x742890

    // 0x743360: the object's matrix without its scale (0xB652B0)
    physicsBody.setMatrix(owner_.objectRotationMatrix());
    physicsBody.setIgnoreOverlapOnUnkeyframe(flags & kBodyFlagIgnoreOverlap);  // 0x743110
    physicsBody.setFlag1000(flags & kBodyFlagLibraryBit6);                      // 0x7429E0
}

Gear::Mat4 MotionBody::target() const {
    // 0x73F200
    Gear::Mat4 matrix;
    if (data_.linkedEntityType == kLinkedToObject) {
        matrix = owner_.objectMatrix();  // 0x73F3A0 -> 0x638CD0
    } else if (data_.linkedEntityType == kLinkedToBone) {
        LyN::Skeleton::Modifier* skeleton = owner_.skeleton();  // +0x2C
        if (!skeleton || skeleton->skeleton().find(data_.boneChannel) < 0) {
            matrix = Gear::Mat4::identity();  // "[PHYSICS] ... SKL ..." / "Body rank is invalid.", never printed
        } else {
            matrix = LyN::Math::mulAffine(skeleton->bone(data_.boneChannel), owner_.objectMatrix());  // 0x637A70
        }
    }

    LyN::Math::orthonormalize(matrix);  // 0xB6B760
    return matrix;
}

void MotionBody::resetToTarget() {
    // 0x740350
    if (!wrapper_) return;
    wrapper_->setMatrix(target());
    if (!wrapper_->isStatic()) {
        wrapper_->setLinearVelocity({}, true);
        wrapper_->setAngularVelocity({}, true);
    }
}

MotionBody* MotionBody::parentBody() const {
    // +0x34 into the modifier's bodies (+0x34 / +0x38; null past their count)
    if (data_.parentBodyIndex < 0 || size_t(data_.parentBodyIndex) >= owner_.bodyCount()) return nullptr;
    return &owner_.body(size_t(data_.parentBodyIndex));
}

Gear::Mat4 MotionBody::parentFrame() const {
    // The parent body's physics matrix (0x73F400 on its wrapper), or the object's (0x73F3A0) for a
    // root
    if (data_.parentBodyIndex == -1) return owner_.objectMatrix();
    const MotionBody* parent = parentBody();

    return parent && parent->wrapper_ ? parent->wrapper_->physicsMatrix() : Gear::Mat4::identity();
}

Gear::Mat4 MotionBody::animLocal() const {
    // 0x73CEF0: with the object's skeleton (mdf +0x2C), its bone's matrix in the object (0x635660,
    // 0x637F50), against its parent body's bone's
    LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
    if (!skeleton) return Gear::Mat4::identity();  // [I] the caller's buffer is left as it was

    const Gear::Mat4 boneMatrix = skeleton->bone(data_.boneChannel);
    if (data_.parentBodyIndex == -1) return boneMatrix;
    const MotionBody* parent = parentBody();

    return LyN::Math::mulRigidInverse(boneMatrix, skeleton->bone(parent ? parent->data_.boneChannel : 0));
}

void MotionBody::prePhysics(f32 dt) {
    // 0x741220: a body with a wrapper whose library body is enabled (0x878B10)
    if (!wrapper_ || !wrapper_->library().enabled()) return;

    switch (wrapper_->moveMode()) {  // vt+0x14C
        case kMoveModeLimp: {
            if (data_.linkedEntityType == kLinkedToBone) break;
            const Gear::Mat4 targetMatrix = target();
            const Gear::Mat4 current = wrapper_->physicsMatrix();

            // Every row's x, y, z within 1e−4 (0xD0E1D0's lane 2): left where it is. Row r of the 4 rows
            // of the matrix, component i of x, y, z
            bool atTarget = true;
            for (int r = 0; r < 4; r++)
                for (int i = 0; i < 3; i++)
                    if (!(std::fabs(current.m[4 * r + i] - targetMatrix.m[4 * r + i]) <= kAtTargetTolerance)) {
                        atTarget = false;
                    }

            if (!atTarget) wrapper_->teleport(targetMatrix);  // 0x729C50

            break;
        }
        case kMoveModeKeyframed: {
            Gear::Mat4 targetMatrix;
            if (evolutionType == kEvolutionPoseBlend) {
                // The pose blend: from the captured pose to the animation's local matrix by the
                // progress (0xBB8290), into the parent body's frame (0xB6AD40)
                const Gear::Mat4 blendedLocal = LyN::Math::matrixInterp(evolutionStart, animLocal(), evolutionProgress);
                targetMatrix = LyN::Math::mulAffine(blendedLocal, parentFrame());
            } else {
                targetMatrix = target();
            }

            // 0x7267B0(T, dt, 100 (0xC6B154), 1000 × π (0xD25100 × 0xCA2E80, MULSS))
            wrapper_->driveTo(targetMatrix, dt, kDriveMaxLinearSpeed, kDriveMaxAngularSpeed);
            break;
        }
        case kMoveModePowered:
            // The inverse of the animation's local matrix (inlined; mth::rigidInverse)
            wrapper_->driveParentMotor(LyN::Math::rigidInverse(animLocal()));  // 0x7264D0
            break;
        case kMoveModeStatic:
            wrapper_->teleport(target());
            break;
        default:
            break;
    }
}

void MotionBody::bindInBetween() {
    // 0x740E40: a bone-linked body with a parent body: from its bone's father up to the parent
    // body's bone (excluded), each bone's local back at the skeleton's bind local (+0xC), the owners
    // out of date (skl+0x64 = 0, +0x65 = 1)
    if (data_.linkedEntityType != kLinkedToBone || data_.parentBodyIndex == -1) return;

    LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
    if (!skeleton) return;

    const LyN::Skeleton::Skeleton& skeletonData = skeleton->skeleton();
    const int ownBone = skeletonData.find(data_.boneChannel);
    const MotionBody* parent = parentBody();
    const int stopBone = skeletonData.find(parent ? parent->data_.boneChannel : 0);

    if (ownBone < 0) return;
    for (int k = skeletonData.parents()[size_t(ownBone)]; k != stopBone && k >= 0;
         k = skeletonData.parents()[size_t(k)]) {
        skeleton->localSet(skeletonData.bones()[size_t(k)].hash, skeletonData.bones()[size_t(k)].local);
    }
}

void MotionBody::writeBack() {
    bindInBetween();

    // 0x741D70: a body with a wrapper whose library body is enabled
    if (!wrapper_ || !wrapper_->library().enabled()) return;

    const u32 mode = wrapper_->moveMode();
    if (mode == kMoveModeStatic) return;
    if (mode == kMoveModeKeyframed && evolutionType != kEvolutionPoseBlend) return;
    if (mode == kMoveModeLimp && wrapper_->asleep() && data_.linkedEntityType == kLinkedToObject) return;

    const Gear::Mat4 physics = wrapper_->physicsMatrix();  // 0x73F400

    // 0x740540
    if (data_.linkedEntityType == kLinkedToObject) {
        LyN::Objects::GameObject* object = owner_.owner();
        if (!object) return;

        // 0x740540 calls the rotation setter, not the full matrix setter.
        // 0x62FA40 -> 0x4B5EF0 keeps the authored scale (the USB is 0.01).
        const Gear::Vec3 axes[3] = {
            {physics.m[0], physics.m[1], physics.m[2]},
            {physics.m[4], physics.m[5], physics.m[6]},
            {physics.m[8], physics.m[9], physics.m[10]},
        };
        object->rotationSet(axes);

        const Gear::Vec3 position{physics.m[12], physics.m[13], physics.m[14]};
        object->posSet(&position);  // 0x62FBE0(W.T, 1, 1)
    } else if (data_.linkedEntityType == kLinkedToBone) {
        LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
        if (!skeleton) return;

        const LyN::Skeleton::Skeleton& skeletonData = skeleton->skeleton();
        const int bone = skeletonData.find(data_.boneChannel);
        if (bone < 0) return;
        const int father = skeletonData.parents()[size_t(bone)];

        // The father's world matrix (0x637A70: its matrix in the object through the object's), or
        // the object's for the skeleton's root
        const Gear::Mat4 fatherWorld =
            father < 0 ? owner_.objectMatrix()
                       : LyN::Math::mulAffine(skeleton->bone(skeletonData.bones()[size_t(father)].hash),
                                              owner_.objectMatrix());

        skeleton->localSet(data_.boneChannel, LyN::Math::mulRigidInverse(physics, fatherWorld));  // 0x73C930

        // [I] A level object's skinned visual follows its skeleton once posed (wor::Objects::
        // renderUpdate, docs/deviations.md T22 (1)): its bodies pose it as the gamecode's natives do
        skeleton->posedSet();
    }
}

void MotionBody::startPoseBlend(f32 rate) {
    // 0x73F4B0: the pose it starts from: a bone-linked body's physics matrix against its parent
    // body's (0x73D830), another's own (0x73F400). (A body without a wrapper has no physics side)
    if (!wrapper_) return;
    evolutionType = kEvolutionPoseBlend;
    evolutionRate = rate;
    evolutionProgress = 0;

    if (data_.linkedEntityType == kLinkedToBone) {
        evolutionStart = LyN::Math::mulRigidInverse(wrapper_->physicsMatrix(), parentFrame());
    } else {
        evolutionStart = wrapper_->physicsMatrix();
    }

    PhysicsWorld::listAdd(wrapper_->entity().managerWorld().evolutions, this);  // 0x73CA00
    wrapper_->entity().updateLists();                                            // 0x72F9A0
}

void MotionBody::startMotorEvolution(f32 rate, f32 goal) {
    // 0x73F570
    if (!wrapper_) return;
    evolutionType = kEvolutionMotor;
    evolutionRate = rate;
    evolutionGoal = goal;
    PhysicsWorld::listAdd(wrapper_->entity().managerWorld().evolutions, this);  // 0x73CA00
}

void MotionBody::updateEvolution(f32 dt) {
    // 0x742030: ends when the progress crosses 1 / the strength crosses the goal (their products
    // with the previous value's distance not positive)
    if (evolutionType == kEvolutionPoseBlend) {
        const f32 before = evolutionProgress;
        evolutionProgress = dt * evolutionRate + evolutionProgress;
        if ((before - 1.0f) * (evolutionProgress - 1.0f) <= 0.0f) endEvolution();
    } else if (evolutionType == kEvolutionMotor) {
        const f32 strength = motorStrength();
        f32 nextStrength = strength - dt * evolutionRate;
        if ((strength - evolutionGoal) * (nextStrength - evolutionGoal) <= 0.0f) {
            nextStrength = evolutionGoal;
            endEvolution();
        }

        setMotorStrength(nextStrength);
    }
}

void MotionBody::endEvolution() {
    // 0x741EA0
    if (!wrapper_) return;
    evolutionRate = 0;
    evolutionGoal = -1;
    evolutionProgress = 0;
    evolutionStart = Gear::Mat4::identity();
    evolutionType = kEvolutionNone;
    PhysicsWorld::listRemove(wrapper_->entity().managerWorld().evolutions, this);  // 0x740230
    wrapper_->entity().updateLists();                                               // 0x72F9A0
}

f32 MotionBody::motorStrength() const {
    // 0x73F160: 0 without such a constraint
    const MtnConstraint* constraint = owner_.constraintOfAttached(*this);  // 0x7A8990
    return constraint ? constraint->strength : 0.0f;
}

void MotionBody::setMotorStrength(f32 strength) {
    // 0x740460: a hinge's (file type 1) or a spherical joint's (3) strength, through its joint when
    // it's made (0x72B5E0 / 0x72B790)
    MtnConstraint* constraint = owner_.constraintOfAttached(*this);
    if (!constraint ||
        (constraint->info.type != Constraint::kHinge && constraint->info.type != Constraint::kSpherical)) {
        return;
    }

    constraint->strength = strength;
    if (constraint->joint) constraint->joint->setStrength(strength);
}

}  // namespace LyN::Motion
