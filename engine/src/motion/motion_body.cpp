#include "motion/motion_body.h"

#include "mot/rigid_body.h"
#include "mot/shape_box.h"
#include "mot/shape_capsule.h"
#include "mot/shape_convex.h"
#include "mot/shape_mesh.h"
#include "mot/shape_sphere.h"
#include "motion/collision_group.h"
#include "motion/game_materials.h"
#include "motion/geometry.h"
#include "motion/modifier.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "mth/matrix.h"
#include "skl/modifier.h"

namespace motion {

void MotionBody::create(PhysicsEntity& entity) {
    // vt+0xC by type: the library body (0x878D90 static, 0x8801F0 rigid), its wrapper (0x7237B0)
    std::unique_ptr<mot::Body> body;
    const bool isStatic = data_.type == Body::Static || data_.type == Body::Floating;
    if (isStatic)
        body = std::make_unique<mot::Body>(mot::Body::Static);
    else
        body = std::make_unique<mot::RigidBody>();
    PhysicsBody& w = entity.addBody(std::move(body));
    switch (data_.type) {
        case Body::Floating:  // 0x724F70: a phantom (0x878C80), overlaps (0x79BAC0), floating (0x7291A0)
            w.library().proxy.flags |= mot::Proxy::Phantom;
            w.flags |= 0x40 | 0x400;
            break;
        case Body::Repulsive:  // 0x725000: a keyframed phantom, overlaps, repulsive (0x79D760)
            w.library().proxy.flags |= mot::Proxy::Phantom;
            w.flags |= 0x40 | 0x100;
            w.setKeyframed(true);
            break;
        case Body::Door:  // 0x724E50: a keyframed phantom, overlaps, door (0x79EC40)
            w.library().proxy.flags |= mot::Proxy::Phantom;
            w.flags |= 0x40 | 0x8000;
            w.setKeyframed(true);
            break;
        default: break;
    }
    // 0x741160: bound both ways
    wrapper_ = &w;
    w.motionBody = this;
    applyProperties();
    // [I] the zones' tails (0x73E630's floating parameters, 0x73E8C0's repulsive ones, 0x73E4E0's
    // door strengths) go to the wrapper with the zones' package (docs/formats/motion.md 11, 6)
}

void MotionBody::createShapes() {
    // Each .mtn shape's vt+8: the library shape on the library body at m_transformInBody (0x79FA10),
    // with the body's density (vt+0x4C, read before it's added) unless static (0x87B210), its
    // engine wrapper, then its properties (0x7A7020)
    PhysicsBody& w = *wrapper_;
    for (const Shape& s : data_.shapes) {
        const mot::Transform local = mot::Transform::fromMat4(s.transform());
        std::unique_ptr<mot::Shape> shape;
        f32 density = 0.0f;
        const bool volumetric = s.type == Shape::Sphere || s.type == Shape::Box || s.type == Shape::Capsule;
        if (volumetric && !w.isStatic()) density = w.density();
        switch (s.type) {
            case Shape::Sphere: shape = std::make_unique<mot::ShapeSphere>(s.radius); break;      // 0x735850
            case Shape::Box: shape = std::make_unique<mot::ShapeBox>(s.halfExtents); break;       // 0x736270
            case Shape::Capsule:                                                                   // 0x735E90
                shape = std::make_unique<mot::ShapeCapsule>(s.halfLength, s.radius);
                break;
            case Shape::Mesh: {  // 0x7A7430 -> 0x736A80 -> 0x881D10, the object's scale (0x881F10)
                std::shared_ptr<const MeshGeometry> geometry = owner_.meshGeometry(s.geoKey);
                if (!geometry || !geometry->data) continue;
                auto m = std::make_unique<mot::ShapeMesh>(geometry->data);
                m->scale = owner_.objectScale();
                setTriangleMaterials(*m, *geometry);
                shape = std::move(m);
                break;
            }
            case Shape::Hull: {  // 0x7A7360 -> 0x7366E0 -> 0x881980 [I: the points only, mot/shape_convex.h]
                std::shared_ptr<const mot::MeshData> mesh = owner_.meshData(s.geoKey);
                if (!mesh) continue;
                const core::Vec3 sc = owner_.objectScale();
                std::vector<core::Vec3> points;
                for (const core::Vec3& p : mesh->points()) points.push_back({p.x * sc.x, p.y * sc.y, p.z * sc.z});
                shape = std::make_unique<mot::ShapeConvex>(std::move(points));
                break;
            }
            default: continue;
        }
        const u32 entry = w.library().addShape(std::move(shape), local);
        if (density != 0.0f)
            if (mot::RigidBody* r = w.rigid()) r->setShapeDensity(entry, density * 1000.0f);
        w.shapes().push_back(std::make_unique<PhysicsShape>(w, entry, s));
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
        const bool meshOfMovable = s.type == Shape::Mesh && !w.isStatic();
        if (!meshOfMovable) ps.setDetects(!(s.flags & 1));
        if (!meshOfMovable) ps.setReports(!(s.flags & 2));
        if (!w.isStatic() && volumetric) ps.setFlag10(s.flags & 4);  // 0x7433E0
    }
}

void MotionBody::setTriangleMaterials(mot::ShapeMesh& mesh, const MeshGeometry& geometry) {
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
    std::vector<const mot::Material*> table;
    for (const auto& element : geometry.materialIds) {
        for (size_t t = 0; t < element.size(); t++) {
            const mot::Material* m = gml->find(element[t]);
            size_t k = 0;
            while (k < table.size() && table[k] != m) k++;
            if (k == table.size()) table.push_back(m);
            pick[t] = u32(k);
        }
    }
    mesh.triangleMaterials = std::move(table);
    const mot::MeshData& data = *mesh.data;
    mesh.triangleMaterial.resize(data.triangles().size());
    for (size_t i = 0; i < data.triangles().size(); i++) {
        const u32 original = data.originalIndex(u32(i));
        mesh.triangleMaterial[i] = u8(original < pick.size() ? pick[original] : 0);
    }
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
        if (data_.type == Body::Dynamic || data_.type == Body::Keyframed) w.setKeyframed(data_.type == Body::Keyframed);
        w.setGravityDisabled(f & 0x20);  // 0x742CA0
    }
    w.setEnabled(!(f & 0x40));  // 0x742B50
    if (!w.isStatic()) w.setCanSleep(!(f & 0x8));  // 0x742890
    // 0x743360: the object's matrix without its scale (0xB652B0)
    w.setMatrix(owner_.objectRotationMatrix());
    w.setIgnoreOverlapOnUnkeyframe(f & 0x800);  // 0x743110
    w.setFlag1000(f & 0x1000);                   // 0x7429E0
}

core::Mat4 MotionBody::target() const {
    // 0x73F200
    core::Mat4 t;
    if (data_.linkedEntityType == 0) {
        t = owner_.objectMatrix();  // 0x73F3A0 -> 0x638CD0
    } else if (data_.linkedEntityType == 1) {
        skl::Modifier* skeleton = owner_.skeleton();  // +0x2C
        if (!skeleton || skeleton->skeleton().find(data_.boneChannel) < 0)
            t = core::Mat4::identity();  // "[PHYSICS] ... SKL ..." / "Body rank is invalid.", never printed
        else
            t = mth::mulAffine(skeleton->bone(data_.boneChannel), owner_.objectMatrix());  // 0x637A70
    }
    mth::orthonormalize(t);  // 0xB6B760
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

void MotionBody::prePhysics(f32 dt) {
    // 0x741220 (for an enabled body). [I] A keyframed body (move mode 1) is placed on its target
    // (docs/deviations.md T50); the drive by velocity (0x7267B0), the pose blend, the motors'
    // targets (mode 2, 0x7264D0) and the teleports (modes 0 and 3, 0x729C50) come with the engine's
    // ragdoll's package (docs/formats/motion.md 11, 4)
    (void)dt;
    if (!wrapper_ || !wrapper_->enabled()) return;
    if (!wrapper_->isStatic() && wrapper_->keyframed()) wrapper_->setMatrix(target());
}

}  // namespace motion
