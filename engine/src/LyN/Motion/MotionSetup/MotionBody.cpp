#include "Motion/MotionSetup/MotionBody.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "Motion/collision_group.h"
#include "Motion/game_materials.h"
#include "Motion/geometry.h"
#include "Motion/Joint.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/mtn_constraint.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"
#include "Math/matrix.h"
#include "Math/matrix_interp.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

namespace LyN::Motion {

void MotionBody::create(PhysicsEntity& entity) {
    // A floating zone's effects first (its vt+0x18, 0x73CEB0, which 0x7C8150 runs before 0x750C90)
    if (data_.type == Body::kFloating) resolveFloatingEffects();

    // vt+0xC by type: the library body (0x878D90 static, 0x8801F0 rigid), its wrapper (0x7237B0)
    std::unique_ptr<LyN::MotionLibrary::Body> body;
    const bool isStatic = data_.type == Body::kStatic || data_.type == Body::kFloating;
    if (isStatic)
        body = std::make_unique<LyN::MotionLibrary::Body>(LyN::MotionLibrary::Body::kStatic);
    else
        body = std::make_unique<LyN::MotionLibrary::RigidBody>();
    PhysicsBody& w = entity.addBody(std::move(body));

    switch (data_.type) {
        case Body::kFloating:  // 0x724F70: a phantom (0x878C80), overlaps (0x79BAC0), floating (0x7291A0)
            w.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            w.flags |= 0x40 | 0x400;
            break;
        case Body::kRepulsive:  // 0x725000: a keyframed phantom, overlaps, repulsive (0x79D760)
            w.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            w.flags |= 0x40 | 0x100;
            w.setKeyframed(true);
            break;
        case Body::kDoor:  // 0x724E50: a keyframed phantom, overlaps, door (0x79EC40)
            w.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
            w.flags |= 0x40 | 0x8000;
            w.setKeyframed(true);
            break;
        default:
            break;
    }

    // 0x741160: bound both ways
    wrapper_ = &w;
    w.motionBody = this;

    // 0x741160: binding the wrapper also sets its applied bit from the modifier and
    // its object's vt+0x68 (0x710B60). An initially disabled object need not produce
    // a later apply-change notification, so the creation path must set it here.
    w.setApplied(owner_.applied() && (!owner_.owner() || owner_.owner()->controlAppliedGet()));
    applyProperties();
    if (data_.type == Body::kRepulsive && data_.repulsive) {
        // 0x73E8C0's tail: the strength (vt+0x138) and rotation factor (vt+0x140), all round (the
        // .mtn flag 0x400 -> 0x200, 0x743020), the centrifugal and movement influences, the
        // skeleton-following capsule (0x2000 -> 0x4000, 0x742FB0) and its bones
        const RepulsiveZone& z = *data_.repulsive;
        w.repulsive.strength = z.strength;
        w.repulsive.rotationFactor = z.rotationFactor;
        w.flags = (data_.flags & 0x400) ? w.flags | 0x200 : w.flags & ~0x200u;
        w.repulsive.centrifugal = z.centrifugalInfluence;
        w.repulsive.movement = z.movementInfluence;
        w.flags = (data_.flags & 0x2000) ? w.flags | 0x4000 : w.flags & ~0x4000u;
        for (int i = 0; i < 4; i++) w.repulsive.bones[i] = z.adaptToSkeletonBone[i];
    }

    // 0x73E4E0: a door zone's strengths (its .mtn's +0xE0, +0xE4 into the wrapper's +0xE4, +0xE8)
    if (data_.type == Body::kDoor && data_.door) {
        w.door.rotationStrength = data_.door->rotationStrength;
        w.door.centrifugalStrength = data_.door->centrifugalStrength;
    }

    // 0x73E630's tail: a floating zone's parameters into its wrapper (the density, the dampings by
    // their setters vt+0x110 .. +0x128, the rest as they are); the shot factor (+0x118) stays the
    // constructor's
    if (data_.type == Body::kFloating && data_.floating) {
        const FloatingZone& z = *data_.floating;
        PhysicsBody::Floating& f = w.floating;
        f.density = z.density;                                    // vt+0x110 (0x729230)
        f.linearHorizontalDamping = z.appliedLinearHorizontalDamping;  // vt+0x118 (0x729250)
        f.linearVerticalDamping = z.appliedLinearVerticalDamping;      // vt+0x120 (0x729270)
        f.angularDamping = z.appliedAngularDamping;               // vt+0x128 (0x729210)
        f.velocityUpMaxNorm = z.velocityUpMaxNorm;
        f.sleepingLinearVelocity = z.appliedSleepingLinearVelocity;
        f.sleepingAngularVelocity = z.appliedSleepingAngularVelocity;
        f.sleepingStillDuration = z.appliedSleepingStillDuration;
        f.wavePeriod = z.wavePeriod;
        f.waveHalfAmplitude = z.waveHalfAmplitude;
        f.waveSpeed = z.waveSpeed;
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
    LyN::Objects::GameObject* o = owner_.owner();
    for (u32 i = 0; i < 2; i++) {
        floatingEffects_[i] = nullptr;
        const u32 key = i < data_.floating->visualFx.size() ? data_.floating->visualFx[i] : 0;
        if (key && o) floatingEffects_[i] = o->world().model(key);
    }

    floatingSound_ = {};
    if (!data_.floating->soundFx.empty()) {
        const FloatingZone::SoundFx& s = data_.floating->soundFx[0];
        if (s.key && s.fileType) floatingSound_ = {s.key, s.fileType};  // 0x742140: key and type both set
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
    PhysicsBody& w = *wrapper_;
    for (const Shape& s : data_.shapes) {
        const LyN::MotionLibrary::Transform local = LyN::MotionLibrary::Transform::fromMat4(s.transform());
        std::unique_ptr<LyN::MotionLibrary::Shape> shape;
        f32 density = 0.0f;
        const bool volumetric =
            s.type == Shape::kSphere || s.type == Shape::kBox || s.type == Shape::kCapsule || s.type == Shape::kHull;

        if (volumetric && !w.isStatic()) density = w.density();
        switch (s.type) {
            case Shape::kSphere:
                shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(s.radius);
                break;      // 0x735850
            case Shape::kBox:
                shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(s.halfExtents);
                break;       // 0x736270
            case Shape::kCapsule:                                                                   // 0x735E90
                shape = std::make_unique<LyN::MotionLibrary::ShapeCapsule>(s.halfLength, s.radius);
                break;
            case Shape::kMesh: {  // 0x7A7430 -> 0x736A80 -> 0x881D10, the object's scale (0x881F10)
                std::shared_ptr<const MeshGeometry> geometry = owner_.meshGeometry(s.geoKey);
                if (!geometry || !geometry->data) continue;
                auto m = std::make_unique<LyN::MotionLibrary::ShapeMesh>(geometry->data);
                m->scale = owner_.objectScale();
                setTriangleMaterials(*m, *geometry);
                shape = std::move(m);

                break;
            }
            case Shape::kHull: {  // 0x7A7360 -> 0x7366E0 -> 0x881980 (quickhull within 0.03, 0x3CF5C28F)
                std::shared_ptr<const LyN::MotionLibrary::MeshData> mesh = owner_.meshData(s.geoKey);
                if (!mesh) continue;
                const Gear::Vec3 sc = owner_.objectScale();
                std::vector<Gear::Vec3> points;
                for (const Gear::Vec3& p : mesh->points()) points.push_back({p.x * sc.x, p.y * sc.y, p.z * sc.z});
                shape = LyN::MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), 0.03f);

                // [I] On a quickhull failure 0x881980 adds no library shape and 0x7366E0 goes on
                // with the null entry; the shape is skipped here (no .mtn hull of the data fails,
                // docs/deviations.md T49)
                if (!shape) continue;

                break;
            }
            default:
                continue;
        }

        const u32 entry = w.library().addShape(std::move(shape), local);
        if (density != 0.0f)
            if (LyN::MotionLibrary::RigidBody* r = w.rigid()) r->setShapeDensity(entry, density * 1000.0f);
        w.shapes().push_back(std::make_unique<PhysicsShape>(w, entry, &s));
        PhysicsShape& ps = *w.shapes().back();

        // 0x7A7020: the group with its table rules (0x7A85A0), then the rules as loaded (0x7A8660:
        // the table's with m_flags 0x8, 0x7A82A0), the local group and rules, the query flags (the
        // table's with m_flags 0x10), the material (0x7A8750, [I] the .gml's: the library's
        // package), the detection and the reports (not on a mesh of a body that isn't static), the
        // entry's flag 0x10 (a sphere, box or capsule of a body that isn't static)
        ps.setGroup(s.collisionGroup, true);
        ps.setRules(collisionRules(s));
        ps.setLocalGroup(s.localGroup);
        ps.setLocalRules(s.localRules);
        ps.setQueryFlags(queryFlags(s));

        // 0x7A8750: the .gml's material of its game-material id (null, the default record's
        // handle, for an id the list lacks or without a list)
        if (auto gml = owner_.gameMaterials())
            w.library().entries()[entry].shape->material = gml->find(s.gameMaterialId);
        else
            w.library().entries()[entry].shape->material = nullptr;
        const bool meshOfMovable = s.type == Shape::kMesh && !w.isStatic();
        if (!meshOfMovable) ps.setDetects(!(s.flags & 1));
        if (!meshOfMovable) ps.setReports(!(s.flags & 2));
        if (!w.isStatic() && volumetric) ps.setFlag10(s.flags & 4);  // 0x7433E0
    }
}

void MotionBody::setTriangleMaterials(LyN::MotionLibrary::ShapeMesh& mesh, const MeshGeometry& geometry) {
    // 0x7A7A10, with a .gml and the .geo: each triangle's game material (0x511E00), the distinct
    // library materials in the order met (0x736D90 -> 0x881E60), each triangle's pick written at
    // its index within its element (known-bugs.md #64: the elements after the first overwrite the
    // first ones' picks; [I] the slots never written read 0), then each kept triangle's pick from
    // its original index (0x881810)
    std::shared_ptr<const GameMaterials> gml = owner_.gameMaterials();
    if (!gml) return;
    size_t total = 0;
    for (const auto& e : geometry.materialIds) total += e.size();
    std::vector<u32> pick(total, 0);
    std::vector<const LyN::MotionLibrary::Material*> table;
    for (const auto& element : geometry.materialIds) {
        for (size_t t = 0; t < element.size(); t++) {
            const LyN::MotionLibrary::Material* m = gml->find(element[t]);
            size_t k = 0;
            while (k < table.size() && table[k] != m) k++;
            if (k == table.size()) table.push_back(m);
            pick[t] = u32(k);
        }
    }

    mesh.triangleMaterials = std::move(table);
    const LyN::MotionLibrary::MeshData& data = *mesh.data;
    mesh.triangleMaterial.resize(data.triangles().size());
    for (size_t i = 0; i < data.triangles().size(); i++) {
        const u32 original = data.originalIndex(u32(i));
        mesh.triangleMaterial[i] = u8(original < pick.size() ? pick[original] : 0);
    }
}

void MotionBody::enableWriteBack() {
    // 0x72A2A0
    if (wrapper_) disabled = !wrapper_->enabled();
}

void MotionBody::applyProperties() {
    // 0x73E0F0, in its order
    PhysicsBody& w = *wrapper_;
    createShapes();
    const u32 f = data_.flags;
    if (f & 0x1) {
        // 0x742DF0: the mass when it differs, is positive and the body has a volume
        if (!w.isStatic() && data_.mass != w.mass() && 0.0f < data_.mass && w.volume() != 0.0f) w.setMass(data_.mass);
    } else {
        // 0x742A30: the density likewise
        if (!w.isStatic() && data_.density != w.density() && 0.0f < data_.density && w.volume() != 0.0f)
            w.setDensity(data_.density);
    }

    w.setFlag4(f & 0x2);                 // 0x742F60 (vt+0xE4)
    w.setContactReports(f & 0x80);       // 0x742F10 (vt+0xEC)
    w.setEffectorOnContact(f & 0x100);   // 0x79B9B0
    if (!w.isStatic()) {
        w.setLinearDamping(data_.linearDamping);    // 0x742D80
        w.setAngularDamping(data_.angularDamping);  // 0x742900
        w.setSleepingLinearVelocity(data_.sleepingLinearVelocity);    // 0x743260
        w.setSleepingAngularVelocity(data_.sleepingAngularVelocity);  // 0x7431E0
        w.setSleepingStillDuration(data_.sleepingStillDuration);      // 0x7432E0

        // 0x743160, 0x742C20, 0x743090, 0x742BA0: each sensibility when not negative
        if (0.0f <= data_.shootSensibility) w.shootSensibility = data_.shootSensibility;
        if (0.0f <= data_.floatingZonesSensibility) w.floatingSensibility = data_.floatingZonesSensibility;
        if (0.0f <= data_.repulsiveZonesSensibility) w.repulsiveSensibility = data_.repulsiveZonesSensibility;
        if (0.0f <= data_.doorZonesSensibility) w.doorSensibility = data_.doorZonesSensibility;

        // 0x742970: the centre of mass, given (flag 0x4) or computed
        if (f & 0x4)
            w.setLocalCenterOfMass(data_.localCenterOfMass);
        else
            w.setAutomaticCenterOfMass();

        // 0x742D10: type 1 or 2: keyframed for type 2
        if (data_.type == Body::kDynamic || data_.type == Body::kKeyframed)
            w.setKeyframed(data_.type == Body::kKeyframed);
        w.setGravityDisabled(f & 0x20);  // 0x742CA0
    }

    w.setEnabled(!disabled);  // 0x742B50 (the flag 0x40)
    if (!w.isStatic()) w.setCanSleep(!(f & 0x8));  // 0x742890

    // 0x743360: the object's matrix without its scale (0xB652B0)
    w.setMatrix(owner_.objectRotationMatrix());
    w.setIgnoreOverlapOnUnkeyframe(f & 0x800);  // 0x743110
    w.setFlag1000(f & 0x1000);                   // 0x7429E0
}

Gear::Mat4 MotionBody::target() const {
    // 0x73F200
    Gear::Mat4 t;
    if (data_.linkedEntityType == 0) {
        t = owner_.objectMatrix();  // 0x73F3A0 -> 0x638CD0
    } else if (data_.linkedEntityType == 1) {
        LyN::Skeleton::Modifier* skeleton = owner_.skeleton();  // +0x2C
        if (!skeleton || skeleton->skeleton().find(data_.boneChannel) < 0)
            t = Gear::Mat4::identity();  // "[PHYSICS] ... SKL ..." / "Body rank is invalid.", never printed
        else
            t = LyN::Math::mulAffine(skeleton->bone(data_.boneChannel), owner_.objectMatrix());  // 0x637A70
    }

    LyN::Math::orthonormalize(t);  // 0xB6B760
    return t;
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
    const MotionBody* p = parentBody();

    return p && p->wrapper_ ? p->wrapper_->physicsMatrix() : Gear::Mat4::identity();
}

Gear::Mat4 MotionBody::animLocal() const {
    // 0x73CEF0: with the object's skeleton (mdf +0x2C), its bone's matrix in the object (0x635660,
    // 0x637F50), against its parent body's bone's
    LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
    if (!skeleton) return Gear::Mat4::identity();  // [I] the caller's buffer is left as it was
    const Gear::Mat4 b = skeleton->bone(data_.boneChannel);
    if (data_.parentBodyIndex == -1) return b;
    const MotionBody* p = parentBody();

    return LyN::Math::mulRigidInverse(b, skeleton->bone(p ? p->data_.boneChannel : 0));
}

void MotionBody::prePhysics(f32 dt) {
    // 0x741220: a body with a wrapper whose library body is enabled (0x878B10)
    if (!wrapper_ || !wrapper_->library().enabled()) return;
    switch (wrapper_->moveMode()) {  // vt+0x14C
        case 0: {
            if (data_.linkedEntityType == 1) break;
            const Gear::Mat4 t = target();
            const Gear::Mat4 c = wrapper_->physicsMatrix();

            // Every row's x, y, z within 1e−4 (0xD0E1D0's lane 2): left where it is
            const f32 near = std::bit_cast<f32>(0x38D1B717u);
            bool at = true;
            for (int r = 0; r < 4; r++)
                for (int i = 0; i < 3; i++)
                    if (!(std::fabs(c.m[4 * r + i] - t.m[4 * r + i]) <= near)) at = false;
            if (!at) wrapper_->teleport(t);  // 0x729C50

            break;
        }
        case 1: {
            Gear::Mat4 t;
            if (evolutionType == 0) {
                // The pose blend: from the captured pose to the animation's local matrix by the
                // progress (0xBB8290), into the parent body's frame (0xB6AD40)
                const Gear::Mat4 m = LyN::Math::matrixInterp(evolutionStart, animLocal(), evolutionProgress);
                t = LyN::Math::mulAffine(m, parentFrame());
            } else {
                t = target();
            }

            // 0x7267B0(T, dt, 100 (0xC6B154), 1000 × π (0xD25100 × 0xCA2E80, MULSS))
            wrapper_->driveTo(t, dt, 100.0f, 1000.0f * 3.1415927f);
            break;
        }
        case 2:
            // The inverse of the animation's local matrix (inlined; mth::rigidInverse)
            wrapper_->driveParentMotor(LyN::Math::rigidInverse(animLocal()));  // 0x7264D0
            break;
        case 3:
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
    if (data_.linkedEntityType != 1 || data_.parentBodyIndex == -1) return;
    LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
    if (!skeleton) return;
    const LyN::Skeleton::Skeleton& s = skeleton->skeleton();
    const int own = s.find(data_.boneChannel);
    const MotionBody* p = parentBody();
    const int stop = s.find(p ? p->data_.boneChannel : 0);

    if (own < 0) return;
    for (int k = s.parents()[size_t(own)]; k != stop && k >= 0; k = s.parents()[size_t(k)])
        skeleton->localSet(s.bones()[size_t(k)].hash, s.bones()[size_t(k)].local);
}

void MotionBody::writeBack() {
    bindInBetween();

    // 0x741D70: a body with a wrapper whose library body is enabled
    if (!wrapper_ || !wrapper_->library().enabled()) return;
    const u32 mode = wrapper_->moveMode();
    if (mode == 3) return;
    if (mode == 1 && evolutionType != 0) return;
    if (mode == 0 && wrapper_->asleep() && data_.linkedEntityType == 0) return;
    const Gear::Mat4 w = wrapper_->physicsMatrix();  // 0x73F400

    // 0x740540
    if (data_.linkedEntityType == 0) {
        LyN::Objects::GameObject* o = owner_.owner();
        if (!o) return;

        // 0x740540 calls the rotation setter, not the full matrix setter.
        // 0x62FA40 -> 0x4B5EF0 keeps the authored scale (the USB is 0.01).
        const Gear::Vec3 axes[3] = {{w.m[0], w.m[1], w.m[2]}, {w.m[4], w.m[5], w.m[6]}, {w.m[8], w.m[9], w.m[10]}};
        o->rotationSet(axes);
        const Gear::Vec3 t{w.m[12], w.m[13], w.m[14]};
        o->posSet(&t);  // 0x62FBE0(W.T, 1, 1)
    } else if (data_.linkedEntityType == 1) {
        LyN::Skeleton::Modifier* skeleton = owner_.skeleton();
        if (!skeleton) return;
        const LyN::Skeleton::Skeleton& s = skeleton->skeleton();
        const int bone = s.find(data_.boneChannel);
        if (bone < 0) return;
        const int father = s.parents()[size_t(bone)];

        // The father's world matrix (0x637A70: its matrix in the object through the object's), or
        // the object's for the skeleton's root
        const Gear::Mat4 p =
            father < 0 ? owner_.objectMatrix()
                       : LyN::Math::mulAffine(skeleton->bone(s.bones()[size_t(father)].hash), owner_.objectMatrix());

        skeleton->localSet(data_.boneChannel, LyN::Math::mulRigidInverse(w, p));  // 0x73C930

        // [I] A level object's skinned visual follows its skeleton once posed (wor::Objects::
        // renderUpdate, docs/deviations.md T22 (1)): its bodies pose it as the gamecode's natives do
        skeleton->posedSet();
    }
}

void MotionBody::startPoseBlend(f32 rate) {
    // 0x73F4B0: the pose it starts from: a bone-linked body's physics matrix against its parent
    // body's (0x73D830), another's own (0x73F400). (A body without a wrapper has no physics side)
    if (!wrapper_) return;
    evolutionType = 0;
    evolutionRate = rate;
    evolutionProgress = 0;
    if (data_.linkedEntityType == 1)
        evolutionStart = LyN::Math::mulRigidInverse(wrapper_->physicsMatrix(), parentFrame());
    else
        evolutionStart = wrapper_->physicsMatrix();
    PhysicsWorld::listAdd(wrapper_->entity().managerWorld().evolutions, this);  // 0x73CA00
    wrapper_->entity().updateLists();                                            // 0x72F9A0
}

void MotionBody::startMotorEvolution(f32 rate, f32 goal) {
    // 0x73F570
    if (!wrapper_) return;
    evolutionType = 1;
    evolutionRate = rate;
    evolutionGoal = goal;
    PhysicsWorld::listAdd(wrapper_->entity().managerWorld().evolutions, this);  // 0x73CA00
}

void MotionBody::updateEvolution(f32 dt) {
    // 0x742030: ends when the progress crosses 1 / the strength crosses the goal (their products
    // with the previous value's distance not positive)
    if (evolutionType == 0) {
        const f32 before = evolutionProgress;
        evolutionProgress = dt * evolutionRate + evolutionProgress;
        if ((before - 1.0f) * (evolutionProgress - 1.0f) <= 0.0f) endEvolution();
    } else if (evolutionType == 1) {
        const f32 s = motorStrength();
        f32 next = s - dt * evolutionRate;
        if ((s - evolutionGoal) * (next - evolutionGoal) <= 0.0f) {
            next = evolutionGoal;
            endEvolution();
        }

        setMotorStrength(next);
    }
}

void MotionBody::endEvolution() {
    // 0x741EA0
    if (!wrapper_) return;
    evolutionRate = 0;
    evolutionGoal = -1;
    evolutionProgress = 0;
    evolutionStart = Gear::Mat4::identity();
    evolutionType = -1;
    PhysicsWorld::listRemove(wrapper_->entity().managerWorld().evolutions, this);  // 0x740230
    wrapper_->entity().updateLists();                                               // 0x72F9A0
}

f32 MotionBody::motorStrength() const {
    // 0x73F160: 0 without such a constraint
    const MtnConstraint* c = owner_.constraintOfAttached(*this);  // 0x7A8990
    return c ? c->strength : 0.0f;
}

void MotionBody::setMotorStrength(f32 s) {
    // 0x740460: a hinge's (file type 1) or a spherical joint's (3) strength, through its joint when
    // it's made (0x72B5E0 / 0x72B790)
    MtnConstraint* c = owner_.constraintOfAttached(*this);
    if (!c || (c->info.type != Constraint::kHinge && c->info.type != Constraint::kSpherical)) return;
    c->strength = s;
    if (c->joint) c->joint->setStrength(s);
}

}  // namespace LyN::Motion
