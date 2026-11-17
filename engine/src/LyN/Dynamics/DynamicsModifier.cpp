#include "Dynamics/DynamicsModifier.h"

#include <algorithm>

#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

// DynamicsModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DynamicsModifier.cpp               (no class of its own)
//   DynamicsNatives.cpp                (no class of its own)

namespace LyN::Dynamics {

namespace {

// The owner's hierarchy as BasicApply sees it (zd_OBJ_CreateHierarchy 0x62ED80, 0x62F1D0)
class OwnerHierarchy final : public ObjectLayer {
public:
    explicit OwnerHierarchy(LyN::Objects::GameObject& owner) : owner_(owner) {}

    bool hasFather() const override { return owner_.father != nullptr; }

    bool inRange(const LyN::CollisionObject::Instance& cob) const override {
        // A COB the world runs is its object's, with the sectors it is in now; the others' are the
        // scene's
        if (LyN::Objects::GameObject* o = objectOf(cob)) return o->world().sectorsActive(o->sectors, o->control);

        // (the scene keeps the file's control flags; 0x602FE0 reads the object's run-time ones, whose
        // 0x40000, "active whatever the sectors", 0x632250 sets from the file's 0x20000)
        return owner_.world().sectorsActive(cob.sectors, (cob.controlFlags & 0x20000u) ? 0x40000u : 0u);
    }

    bool isFather(const LyN::CollisionObject::Instance& cob) const override {
        return owner_.father && objectOf(cob) == owner_.father;
    }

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
        LyN::Objects::Modifier* m = LyN::Objects::Modifier::from(reinterpret_cast<MDF*>(cob.modifier));
        return m ? m->owner() : nullptr;
    }

    LyN::Objects::GameObject& owner_;
};

}  // namespace

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 dynKey, u32 objectKey) {
    auto bytes = library.read(dynKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", dynKey));
    return std::make_unique<Modifier>(Dyn::load(LyN::Resource::Resource(std::move(*bytes))), dynKey, objectKey);
}

void Modifier::apply(f32 dt) {
    // 0x74DA20 -> DYN::BasicApply (0x7BEC80), on the owner's matrix
    LyN::Objects::GameObject& o = *owner();
    Gear::Mat4 next = o.matrix;
    OwnerHierarchy hierarchy(o);

    dyn.apply(dt, next, o.world().collision(), &hierarchy);

    // 0x7BEC80 commits the contact transform through 0x62F880 or 0x62FA40.
    // [I, T288] Publish the final transform once. The flush places the skin with it.
    if (!std::equal(std::begin(next.m), std::end(next.m), std::begin(o.matrix.m))) o.matrixSetM44(&next);
}

void Modifier::frameEnd() { dyn.frameEnd(owner()->matrix); }

namespace {
Dyn* of(MDF* m) {
    Modifier* d = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    return d ? &d->dyn : nullptr;
}
}  // namespace

void DYN_CrossableSet(MDF* m, i64 set, i64 clear) {
    if (Dyn* d = of(m)) d->crossableSet(u32(set), u32(clear));
}

i64 DYN_FlagsGet(MDF* m) {
    // 0x7B2600: +0x308 (0x10000000: the last apply ran out of iterations)
    const Dyn* d = of(m);
    return d ? i64(d->flags()) : 0;
}

void DYN_FlagsSet(MDF* m, i64 set, i64 clear) {
    if (Dyn* d = of(m)) d->flagsSet(u32(set), u32(clear));
}

void DYN_FrictionGet(MDF* m, Gear::Vec3* friction) {
    if (Dyn* d = of(m)) *friction = d->friction();
}

void DYN_FrictionModel_MinSpeedSet(MDF* m, f32 v) {
    if (Dyn* d = of(m)) d->frictionModelMinSpeedSet(v);
}

void DYN_FrictionModel_MinTractionSet(MDF* m, f32 v) {
    if (Dyn* d = of(m)) d->frictionModelMinTractionSet(v);
}

void DYN_FrictionModel_TimeToStopSet(MDF* m, f32 v) {
    if (Dyn* d = of(m)) d->frictionModelTimeToStopSet(v);
}

void DYN_FrictionSet(MDF* m, const Gear::Vec3* friction) {
    if (Dyn* d = of(m)) d->frictionSet(*friction);
}

void DYN_GravitySet(MDF* m, const Gear::Vec3* gravity) {
    if (Dyn* d = of(m)) d->gravitySet(*gravity);
}

i64 DYN_HasGroundReport(MDF* m) {
    const Dyn* d = of(m);
    return d && d->hasGroundReport() ? 1 : 0;
}

i64 DYN_HasWallReport(MDF* m) {
    // 0x7B3600: the report flags (+0x40) & 1
    const Dyn* d = of(m);
    return d && d->hasWallReport() ? 1 : 0;
}

void DYN_MaxRecSet(MDF* m, i64 count) {
    if (Dyn* d = of(m)) d->maxRecSet(u32(count));
}

void DYN_MaxStepSet(MDF* m, f32 v) {
    if (Dyn* d = of(m)) d->maxStepSet(v);
}

i64 DYN_ReportGetI(MDF* m, i64 n, i64 typeMask, i64 field) {
    // 0x7BA2E0: the n-th kept report of the type, counting back from the newest; the integer fields
    // (docs/formats/physics.md, 2.7), 0 for another field or without a report
    const Dyn* d = of(m);
    const Dyn::Report* r = d && n >= 0 ? d->report(u32(n), u32(typeMask)) : nullptr;
    if (!r || field < 0 || field >= 0xD0) return 0;

    switch (field) {
        case 200:
            return i64(r->flags);
        case 201:
            return r->gmat0 ? i64(u32(r->gmat0->id)) : 0;
        case 202:
            return r->gmat1 ? i64(r->gmat1->soundId) : 0;
        case 203:
            return r->gmat0 ? i64(r->gmat0->param1) : 0;
        case 204:
            return r->gmat0 ? i64(r->gmat0->param2) : 0;
        case 205:
            return r->gmat0 ? i64(r->gmat0->crossable) : 0;
        case 206: {
            // [I] the report's COB is its instance here: the modifier of the run-time object it follows
            const auto* inst = static_cast<const LyN::CollisionObject::Instance*>(r->cob);
            return inst ? i64(reinterpret_cast<intptr_t>(inst->modifier)) : 0;
        }
        case 207:
            return i64(r->zdm);
        default:
            return 0;
    }
}

void DYN_ReportGetV(MDF* m, i64 n, i64 typeMask, i64 field, Gear::Vec3* out) {
    // 0x7BA2E0: the n-th kept report of the type, counting back from the newest; the vector
    // fields (docs/formats/physics.md, 2.7)
    const Dyn* d = of(m);
    const Dyn::Report* r = d ? d->report(u32(n), u32(typeMask)) : nullptr;
    if (!r) return;
    switch (field) {
        case 0:
            *out = r->responseNormal;
            break;
        case 1:
            *out = r->triangleNormal;
            break;
        case 3:
            *out = r->point;
            break;
        case 4:
            *out = r->speed;
            break;
        default:
            break;
    }
}

void DYN_SpeedGet(MDF* m, Gear::Vec3* speed) {
    if (Dyn* d = of(m)) *speed = d->speed();
}

void DYN_SpeedSet(MDF* m, const Gear::Vec3* speed) {
    if (Dyn* d = of(m)) d->speedSet(*speed);
}

void DYN_TractionGet(MDF* m, Gear::Vec3* traction) {
    if (Dyn* d = of(m)) *traction = d->traction();
}

void DYN_TractionSet(MDF* m, const Gear::Vec3* traction) {
    if (Dyn* d = of(m)) d->tractionSet(*traction);
}

void DYN_UnColAdd(MDF* m, OBJ* object) {
    // 0x7B50E0
    Modifier* d = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!object || !d) return;
    LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(object);
    d->dyn.unColAdd(o->key());
    if (auto* other = static_cast<Modifier*>(o->modifier(kComponent, 0)); other && d->owner())
        other->dyn.unColAdd(d->owner()->key());
}

void DYN_UnColRemove(MDF* m, OBJ* object) {
    // 0x7B5260
    Modifier* d = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    if (!object || !d) return;
    LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(object);
    d->dyn.unColRemove(o->key());
    if (auto* other = static_cast<Modifier*>(o->modifier(kComponent, 0)); other && d->owner())
        other->dyn.unColRemove(d->owner()->key());
}

void DYN_WallCosAngleSet(MDF* m, f32 v) {
    if (Dyn* d = of(m)) d->wallCosAngleSet(v);
}

// (A shape index past the DYN's shapes does nothing here; the exe's handling isn't traced.)
void DYN_ZDMFlagsSet(MDF* m, i64 zdm, i64 set, i64 clear) {
    Dyn* d = of(m);
    if (d && zdm >= 0 && size_t(zdm) < d->zdmCount()) d->zdmFlagsSet(size_t(zdm), u8(set), u8(clear));
}

i64 DYN_ZDMTypeGet(MDF* m, i64 zdm) {
    Dyn* d = of(m);
    if (!d || zdm < 0 || size_t(zdm) >= d->zdmCount()) return -1;
    return i64(d->zdm(size_t(zdm)).type);
}

i64 DYN_ZDMFlagsGet(MDF* m, i64 zdm) {
    // 0x7B5AE0 (the index unsigned against the count +0x2A4). [I] −1 without a DYN too.
    Dyn* d = of(m);
    if (!d || zdm < 0 || size_t(zdm) >= d->zdmCount()) return -1;
    return i64(d->zdm(size_t(zdm)).flags);
}

void DYN_ZDMGlobalPosGet(MDF* m, i64 zdm, Gear::Vec3* position) {
    // 0x7B5F10 -> 0x74E0B0: the shape's centre (0x74E240) turned by the owner's transform block's
    // rotation rows (0x479230: x·X + y·Y + z·Z, the sums in its order) and moved by its position
    // (0x498AD0); either flag-1 branch the same. Then 0x74D4E0, the DYN's box from its shapes [I: no
    // box is kept here]. Out untouched past the last
#pragma clang fp contract(off)
    Modifier* md = LyN::Objects::modifierOf<Modifier>(m, kComponent);
    Dyn* d = md ? &md->dyn : nullptr;
    if (!d || zdm < 0 || size_t(zdm) >= d->zdmCount() || !md->owner()) return;
    const Gear::Vec3 c = d->zdm(size_t(zdm)).center;
    const Gear::Mat4& w = md->owner()->matrix;
    const Gear::Vec3 x{w.at(0, 0), w.at(1, 0), w.at(2, 0)}, y{w.at(0, 1), w.at(1, 1), w.at(2, 1)},
        z{w.at(0, 2), w.at(1, 2), w.at(2, 2)};
    const Gear::Vec3 r{(y.x * c.y + c.x * x.x) + z.x * c.z, (x.y * c.x + y.y * c.y) + z.y * c.z,
                       (x.z * c.x + y.z * c.y) + z.z * c.z};

    *position = {r.x + w.at(0, 3), r.y + w.at(1, 3), r.z + w.at(2, 3)};
}

void DYN_ZDMLocalPosGet(MDF* m, i64 zdm, Gear::Vec3* center) {
    // 0x7B60B0 -> 0x74E240: the shape's centre (object space) for its three types; out untouched
    // past the last
    Dyn* d = of(m);
    if (d && zdm >= 0 && size_t(zdm) < d->zdmCount()) *center = d->zdm(size_t(zdm)).center;
}

f32 DYN_ZDMSizeGet(MDF* m, i64 zdm) {
    // 0x7B6430 -> 0x74F680: a sphere's radius, a box's largest extent (max − min), an ellipsoid's
    // largest radius; −1 past the last
    Dyn* d = of(m);
    if (!d || zdm < 0 || size_t(zdm) >= d->zdmCount()) return -1.0f;
    const Zdm& z = d->zdm(size_t(zdm));
    switch (z.type) {
        case Zdm::kSphere:
            return z.radius;
        case Zdm::kBox: {
            const f32 ex = z.max.x - z.min.x;
            f32 ey = z.max.y - z.min.y;
            f32 ez = z.max.z - z.min.z;

            if (0.0f <= ex - ey) ey = ex;
            if (0.0f <= ey - ez) ez = ey;
            return ez;
        }
        case Zdm::kEllipsoid: {
            f32 ry = z.radii.y, rz = z.radii.z;
            if (0.0f <= z.radii.x - ry) ry = z.radii.x;
            if (0.0f <= ry - rz) rz = ry;
            return rz;
        }
    }

    return -1.0f;
}

void DYN_ZDMSizeSet(MDF* m, i64 zdm, const Gear::Vec3* size) {
    // 0x7B6600 -> 0x74E6A0: resize the shape about its stored centre.
    Dyn* d = of(m);
    if (d && zdm >= 0 && size_t(zdm) < d->zdmCount()) d->zdmSizeSet(size_t(zdm), *size);
}

void DYN_ZDMLocalPosSet(MDF* m, i64 zdm, const Gear::Vec3* center) {
    Dyn* d = of(m);
    if (d && zdm >= 0 && size_t(zdm) < d->zdmCount()) d->zdmLocalPosSet(size_t(zdm), *center);
}

}  // namespace LyN::Dynamics
