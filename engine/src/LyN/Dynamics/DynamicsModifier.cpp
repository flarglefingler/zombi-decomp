#include "Dynamics/DynamicsModifier.h"

#include <algorithm>

#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

// The DYN modifier and its natives.
//   OwnerHierarchy   the owner's hierarchy as the DYN's apply sees it (0x62ED80, 0x62F1D0): in range, father, ground
//                    contact that makes a COB's object the owner's father.
//   Modifier         loads the .dyn and runs the DYN's apply (0x74DA20 -> BasicApply 0x7BEC80) on the owner's matrix.
//   DYN_*            the AI function table's natives (404 .. 447, addresses at each) on a DYN modifier: they forward to
//                    dyn::Dyn; a handle that isn't a DYN modifier does nothing (reads give zeros).
// Was: DynamicsModifier.cpp (the DYN modifier), DynamicsNatives.cpp (the DYN_* natives).
// Docs: docs/formats/physics.md (2.4 the lift that carries the character, 2.7 the reports),
// docs/formats/census.md (the .dyn files).

namespace LyN::Dynamics {

namespace {

// The COB file's control flag 0x20000 and the run-time flag 0x632250 sets from it: the object's 0x40000, "active
// whatever the sectors" (0x602FE0 reads the object's run-time flags)
constexpr u32 kCobFileControlAlwaysActive = 0x20000u;
constexpr u32 kObjectControlAlwaysActive = 0x40000u;

// The object's flags (+0x18): its sector's
constexpr u32 kObjectFlagSectorAsleep = 0x10000;  // 0x74DA40: the object's sector is asleep

// The report fields the integer getter answers (0x7BA2E0; docs/formats/physics.md 2.7): any field from
// kReportFieldLimit on answers 0
constexpr i64 kReportFieldLimit = 0xD0;
constexpr i64 kReportFlags = 200;              // the report's flag bits
constexpr i64 kReportMaterial = 201;           // the layer-0 game material id
constexpr i64 kReportSoundMaterial = 202;      // the layer-1 sound material id
constexpr i64 kReportMaterialParam1 = 203;     // the layer-0 game material's param 1
constexpr i64 kReportMaterialParam2 = 204;     // the layer-0 game material's param 2
constexpr i64 kReportMaterialCrossable = 205;  // the layer-0 game material's crossable bits
constexpr i64 kReportCobModifier = 206;        // the COB's modifier (the instance's, here)
constexpr i64 kReportZdm = 207;                // the shape index

// The report fields the vector getter answers (0x7BA2E0)
constexpr i64 kReportResponseNormal = 0;
constexpr i64 kReportTriangleNormal = 1;
constexpr i64 kReportPoint = 3;
constexpr i64 kReportSpeed = 4;

// The owner's hierarchy as BasicApply sees it (zd_OBJ_CreateHierarchy 0x62ED80, 0x62F1D0)
class OwnerHierarchy final : public ObjectLayer {
public:
    explicit OwnerHierarchy(LyN::Objects::GameObject& owner) : owner_(owner) {}

    bool hasFather() const override { return owner_.father != nullptr; }

    bool inRange(const LyN::CollisionObject::Instance& cob) const override {
        // A COB the world runs is its object's, with the sectors it is in now; the others' are the
        // scene's
        if (LyN::Objects::GameObject* object = objectOf(cob)) {
            return object->world().sectorsActive(object->sectors, object->control);
        }

        // (the scene keeps the file's control flags; 0x602FE0 reads the object's run-time ones, whose
        // 0x40000, "active whatever the sectors", 0x632250 sets from the file's 0x20000)
        return owner_.world().sectorsActive(
            cob.sectors, (cob.controlFlags & kCobFileControlAlwaysActive) ? kObjectControlAlwaysActive : 0u);
    }

    bool isFather(const LyN::CollisionObject::Instance& cob) const override {
        return owner_.father && objectOf(cob) == owner_.father;
    }

    bool isOwn(const LyN::CollisionObject::Instance& cob) const override { return objectOf(cob) == &owner_; }

    void groundOn(const LyN::CollisionObject::Instance& cob, bool parents) override {
        if (!parents) {
            // 0x62F1D0(0): out of its father's children, where it is
            if (owner_.father) owner_.fatherSet(nullptr);
            return;
        }

        LyN::Objects::GameObject* father = objectOf(cob);
        if (!father || father == &owner_ || father == owner_.father) return;

        // 0x62ED80 / 0x62F1D0: the COB's object becomes the father and the owner keeps its place:
        // its local is its matrix in the father's space (0x62EC80)
        owner_.fatherSet(father);
        owner_.hierarchyLocal = LyN::Math::mul(owner_.matrix, LyN::Math::invertAffine(father->matrix));
    }

private:
    // The COB modifier's object: a COB the engine's world runs (a lift, a door) has its instance
    // linked to its modifier; a level COB that no object runs has none to parent to [I]
    static LyN::Objects::GameObject* objectOf(const LyN::CollisionObject::Instance& cob) {
        LyN::Objects::Modifier* modifier = LyN::Objects::Modifier::from(reinterpret_cast<MDF*>(cob.modifier));
        return modifier ? modifier->owner() : nullptr;
    }

    LyN::Objects::GameObject& owner_;
};

// The DYN of a handle (null when it isn't a DYN modifier)
Dyn* dynOf(MDF* handle) {
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(handle, kComponent);
    return modifier ? &modifier->dyn : nullptr;
}

}  // namespace

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 dynKey, u32 objectKey) {
    auto bytes = library.read(dynKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", dynKey));
    return std::make_unique<Modifier>(Dyn::load(LyN::Resource::Resource(std::move(*bytes))), dynKey, objectKey);
}

void Modifier::enterWorld() { matrixSourceSet(); }

void Modifier::matrixSourceSet() {
    // The matrix 0xB7FCC0 links: the object's, whenever it is asked for
    if (!owner()) return;

    LyN::Objects::GameObject* object = owner();
    dyn.snpMatrixSourceSet([object] { return LyN::Math::TrMatrix::fromMat4(object->matrix); });
}

void Modifier::applyChanged(bool applies, bool flag) {
    // vt+0x9C, 0x74DA40: acts only when the change is the apply bit's (flag clear) of an object whose sector isn't asleep
    // (its +0x18 & 0x10000), or the sector's (flag set) of an object that applies (its +0x14 & 0x400); then the reference
    // is made for applies != 0 and suspended for 0
    if (!owner()) return;
    if (!flag && (owner()->flags & kObjectFlagSectorAsleep)) return;
    if (flag && !(owner()->control & LyN::Objects::GameObject::kControlApplied)) return;

    matrixSourceSet();
    dyn.snpApply(owner()->world().collision(), applies);
}

void Modifier::apply(f32 dt) {
    // 0x74DA20 -> DYN::BasicApply (0x7BEC80), on the owner's matrix
    LyN::Objects::GameObject& object = *owner();
    matrixSourceSet();
    Gear::Mat4 next = object.matrix;
    OwnerHierarchy hierarchy(object);

    dyn.apply(dt, next, object.world().collision(), &hierarchy);

    // 0x7BEC80 commits the contact transform through 0x62F880 or 0x62FA40.
    // [I, T288] Publish the final transform once. The flush places the skin with it.
    if (!std::equal(std::begin(next.m), std::end(next.m), std::begin(object.matrix.m))) object.matrixSetM44(&next);

    // 0x7BF909: the commit is a set of the object's matrix whether or not it moved
    dyn.snpChanged();
}

void Modifier::frameEnd() { dyn.frameEnd(owner()->matrix); }

void DYN_CrossableSet(MDF* handle, i64 set, i64 clear) {
    if (Dyn* dyn = dynOf(handle)) dyn->crossableSet(u32(set), u32(clear));
}

i64 DYN_FlagsGet(MDF* handle) {
    // 0x7B2600: +0x308 (0x10000000: the last apply ran out of iterations)
    const Dyn* dyn = dynOf(handle);
    return dyn ? i64(dyn->flags()) : 0;
}

void DYN_FlagsSet(MDF* handle, i64 set, i64 clear) {
    if (Dyn* dyn = dynOf(handle)) dyn->flagsSet(u32(set), u32(clear));
}

void DYN_FrictionGet(MDF* handle, Gear::Vec3* friction) {
    if (Dyn* dyn = dynOf(handle)) *friction = dyn->friction();
}

void DYN_FrictionModel_MinSpeedSet(MDF* handle, f32 minSpeed) {
    if (Dyn* dyn = dynOf(handle)) dyn->frictionModelMinSpeedSet(minSpeed);
}

void DYN_FrictionModel_MinTractionSet(MDF* handle, f32 minTraction) {
    if (Dyn* dyn = dynOf(handle)) dyn->frictionModelMinTractionSet(minTraction);
}

void DYN_FrictionModel_TimeToStopSet(MDF* handle, f32 timeToStop) {
    if (Dyn* dyn = dynOf(handle)) dyn->frictionModelTimeToStopSet(timeToStop);
}

void DYN_FrictionSet(MDF* handle, const Gear::Vec3* friction) {
    if (Dyn* dyn = dynOf(handle)) dyn->frictionSet(*friction);
}

void DYN_GravitySet(MDF* handle, const Gear::Vec3* gravity) {
    if (Dyn* dyn = dynOf(handle)) dyn->gravitySet(*gravity);
}

i64 DYN_HasGroundReport(MDF* handle) {
    const Dyn* dyn = dynOf(handle);
    return dyn && dyn->hasGroundReport() ? 1 : 0;
}

i64 DYN_HasWallReport(MDF* handle) {
    // 0x7B3600: the report flags (+0x40) & 1
    const Dyn* dyn = dynOf(handle);
    return dyn && dyn->hasWallReport() ? 1 : 0;
}

void DYN_MaxRecSet(MDF* handle, i64 count) {
    if (Dyn* dyn = dynOf(handle)) dyn->maxRecSet(u32(count));
}

void DYN_MaxStepSet(MDF* handle, f32 maxStep) {
    if (Dyn* dyn = dynOf(handle)) dyn->maxStepSet(maxStep);
}

i64 DYN_ReportGetI(MDF* handle, i64 n, i64 typeMask, i64 field) {
    // 0x7BA2E0: the n-th kept report of the type, counting back from the newest; the integer fields
    // (docs/formats/physics.md, 2.7), 0 for another field or without a report
    const Dyn* dyn = dynOf(handle);
    const Dyn::Report* report = dyn && n >= 0 ? dyn->report(u32(n), u32(typeMask)) : nullptr;
    if (!report || field < 0 || field >= kReportFieldLimit) return 0;

    switch (field) {
        case kReportFlags:
            return i64(report->flags);
        case kReportMaterial:
            return report->gmat0 ? i64(u32(report->gmat0->id)) : 0;
        case kReportSoundMaterial:
            return report->gmat1 ? i64(report->gmat1->soundId) : 0;
        case kReportMaterialParam1:
            return report->gmat0 ? i64(report->gmat0->param1) : 0;
        case kReportMaterialParam2:
            return report->gmat0 ? i64(report->gmat0->param2) : 0;
        case kReportMaterialCrossable:
            return report->gmat0 ? i64(report->gmat0->crossable) : 0;
        case kReportCobModifier: {
            // [I] the report's COB is its instance here: the modifier of the run-time object it follows
            const auto* instance = static_cast<const LyN::CollisionObject::Instance*>(report->cob);
            return instance ? i64(reinterpret_cast<intptr_t>(instance->modifier)) : 0;
        }
        case kReportZdm:
            return i64(report->zdm);
        default:
            return 0;
    }
}

void DYN_ReportGetV(MDF* handle, i64 n, i64 typeMask, i64 field, Gear::Vec3* out) {
    // 0x7BA2E0: the n-th kept report of the type, counting back from the newest; the vector
    // fields (docs/formats/physics.md, 2.7)
    const Dyn* dyn = dynOf(handle);
    const Dyn::Report* report = dyn ? dyn->report(u32(n), u32(typeMask)) : nullptr;
    if (!report) return;
    switch (field) {
        case kReportResponseNormal:
            *out = report->responseNormal;
            break;
        case kReportTriangleNormal:
            *out = report->triangleNormal;
            break;
        case kReportPoint:
            *out = report->point;
            break;
        case kReportSpeed:
            *out = report->speed;
            break;
        default:
            break;
    }
}

void DYN_SpeedGet(MDF* handle, Gear::Vec3* speed) {
    if (Dyn* dyn = dynOf(handle)) *speed = dyn->speed();
}

void DYN_SpeedSet(MDF* handle, const Gear::Vec3* speed) {
    if (Dyn* dyn = dynOf(handle)) dyn->speedSet(*speed);
}

void DYN_TractionGet(MDF* handle, Gear::Vec3* traction) {
    if (Dyn* dyn = dynOf(handle)) *traction = dyn->traction();
}

void DYN_TractionSet(MDF* handle, const Gear::Vec3* traction) {
    if (Dyn* dyn = dynOf(handle)) dyn->tractionSet(*traction);
}

void DYN_UnColAdd(MDF* handle, OBJ* object) {
    // 0x7B50E0
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(handle, kComponent);
    if (!object || !modifier) return;
    LyN::Objects::GameObject* otherObject = LyN::Objects::GameObject::from(object);
    modifier->dyn.unColAdd(otherObject->key());
    if (auto* otherModifier = static_cast<Modifier*>(otherObject->modifier(kComponent, 0));
        otherModifier && modifier->owner())
        otherModifier->dyn.unColAdd(modifier->owner()->key());
}

void DYN_UnColRemove(MDF* handle, OBJ* object) {
    // 0x7B5260
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(handle, kComponent);
    if (!object || !modifier) return;
    LyN::Objects::GameObject* otherObject = LyN::Objects::GameObject::from(object);
    modifier->dyn.unColRemove(otherObject->key());
    if (auto* otherModifier = static_cast<Modifier*>(otherObject->modifier(kComponent, 0));
        otherModifier && modifier->owner())
        otherModifier->dyn.unColRemove(modifier->owner()->key());
}

void DYN_WallCosAngleSet(MDF* handle, f32 wallCos) {
    if (Dyn* dyn = dynOf(handle)) dyn->wallCosAngleSet(wallCos);
}

// (A shape index past the DYN's shapes does nothing here; the exe's handling isn't traced.)
void DYN_ZDMFlagsSet(MDF* handle, i64 zdm, i64 set, i64 clear) {
    Dyn* dyn = dynOf(handle);
    if (dyn && zdm >= 0 && size_t(zdm) < dyn->zdmCount()) dyn->zdmFlagsSet(size_t(zdm), u8(set), u8(clear));
}

i64 DYN_ZDMTypeGet(MDF* handle, i64 zdm) {
    Dyn* dyn = dynOf(handle);
    if (!dyn || zdm < 0 || size_t(zdm) >= dyn->zdmCount()) return -1;
    return i64(dyn->zdm(size_t(zdm)).type);
}

i64 DYN_ZDMFlagsGet(MDF* handle, i64 zdm) {
    // 0x7B5AE0 (the index unsigned against the count +0x2A4). [I] −1 without a DYN too.
    Dyn* dyn = dynOf(handle);
    if (!dyn || zdm < 0 || size_t(zdm) >= dyn->zdmCount()) return -1;
    return i64(dyn->zdm(size_t(zdm)).flags);
}

// One exe routine (0x7B5F10 -> 0x74E0B0), kept whole: its float expressions are written in the exe's order.
void DYN_ZDMGlobalPosGet(MDF* handle, i64 zdm, Gear::Vec3* position) {
    // 0x7B5F10 -> 0x74E0B0: the shape's centre (0x74E240) turned by the owner's transform block's
    // rotation rows (0x479230: x·X + y·Y + z·Z, the sums in its order) and moved by its position
    // (0x498AD0); either flag-1 branch the same. Then 0x74D4E0, the DYN's box from its shapes [I: no
    // box is kept here]. Out untouched past the last
#pragma clang fp contract(off)
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(handle, kComponent);
    Dyn* dyn = modifier ? &modifier->dyn : nullptr;
    if (!dyn || zdm < 0 || size_t(zdm) >= dyn->zdmCount() || !modifier->owner()) return;
    const Gear::Vec3 centre = dyn->zdm(size_t(zdm)).center;
    const Gear::Mat4& ownerMatrix = modifier->owner()->matrix;

    // The matrix's three axes (columns 0..2 of its rotation block) and its position (column 3)
    const Gear::Vec3 axisX{ownerMatrix.at(0, 0), ownerMatrix.at(1, 0), ownerMatrix.at(2, 0)};
    const Gear::Vec3 axisY{ownerMatrix.at(0, 1), ownerMatrix.at(1, 1), ownerMatrix.at(2, 1)};
    const Gear::Vec3 axisZ{ownerMatrix.at(0, 2), ownerMatrix.at(1, 2), ownerMatrix.at(2, 2)};
    const Gear::Vec3 turned{(axisY.x * centre.y + centre.x * axisX.x) + axisZ.x * centre.z,
                            (axisX.y * centre.x + axisY.y * centre.y) + axisZ.y * centre.z,
                            (axisX.z * centre.x + axisY.z * centre.y) + axisZ.z * centre.z};

    *position = {turned.x + ownerMatrix.at(0, 3), turned.y + ownerMatrix.at(1, 3), turned.z + ownerMatrix.at(2, 3)};
}

void DYN_ZDMLocalPosGet(MDF* handle, i64 zdm, Gear::Vec3* center) {
    // 0x7B60B0 -> 0x74E240: the shape's centre (object space) for its three types; out untouched
    // past the last
    Dyn* dyn = dynOf(handle);
    if (dyn && zdm >= 0 && size_t(zdm) < dyn->zdmCount()) *center = dyn->zdm(size_t(zdm)).center;
}

f32 DYN_ZDMSizeGet(MDF* handle, i64 zdm) {
    // 0x7B6430 -> 0x74F680: a sphere's radius, a box's largest extent (max − min), an ellipsoid's
    // largest radius; −1 past the last
    Dyn* dyn = dynOf(handle);
    if (!dyn || zdm < 0 || size_t(zdm) >= dyn->zdmCount()) return -1.0f;
    const Zdm& shape = dyn->zdm(size_t(zdm));
    switch (shape.type) {
        case Zdm::kSphere:
            return shape.radius;
        case Zdm::kBox: {
            // The largest of the three extents, found by the exe's chain of compares
            const f32 extentX = shape.max.x - shape.min.x;
            f32 extentY = shape.max.y - shape.min.y;
            f32 extentZ = shape.max.z - shape.min.z;

            if (0.0f <= extentX - extentY) extentY = extentX;
            if (0.0f <= extentY - extentZ) extentZ = extentY;
            return extentZ;
        }
        case Zdm::kEllipsoid: {
            f32 radiusY = shape.radii.y;
            f32 radiusZ = shape.radii.z;
            if (0.0f <= shape.radii.x - radiusY) radiusY = shape.radii.x;
            if (0.0f <= radiusY - radiusZ) radiusZ = radiusY;

            return radiusZ;
        }
    }

    return -1.0f;
}

void DYN_ZDMSizeSet(MDF* handle, i64 zdm, const Gear::Vec3* size) {
    // 0x7B6600 -> 0x74E6A0: resize the shape about its stored centre.
    Dyn* dyn = dynOf(handle);
    if (dyn && zdm >= 0 && size_t(zdm) < dyn->zdmCount()) dyn->zdmSizeSet(size_t(zdm), *size);
}

void DYN_ZDMLocalPosSet(MDF* handle, i64 zdm, const Gear::Vec3* center) {
    Dyn* dyn = dynOf(handle);
    if (dyn && zdm >= 0 && size_t(zdm) < dyn->zdmCount()) dyn->zdmLocalPosSet(size_t(zdm), *center);
}

}  // namespace LyN::Dynamics
