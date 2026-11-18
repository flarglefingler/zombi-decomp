#include "Zones/ZoneModifier.h"

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "World/WorldNatives.h"
#include "Zones/Zone.h"

// ZoneModifier (source): the ZDE zone modifier and the ZDE_* natives that read it.
//   Modifier   builds the zone's phantom body (entity, rigid body, shape, collision group) in the physics manager's
//              Zde world, carries it to its object's transform before each frame, and answers the point test.
//   ZDE_*      the natives of the AI function table on ZDE modifiers; the overlap queries go through
//              World/WorldNatives.h (the filters SCR_AddFilter queued) and the Zde world's pairs.
// Was: modifier.cpp (the modifier), natives.cpp (the ZDE_* natives).
// Docs: docs/formats/physics.md 3.3 and A.4 (the .zde and the Zde world), docs/deviations.md T26 (the overlap pairs).

namespace LyN::Zones {

namespace {

// DAT_00D2509C
constexpr f32 kHalf = 0.5f;

// The modifier header's flag bits (0x63EBC0): the zone applies from the load, and renders
constexpr u32 kHeaderApplied = 1;
constexpr u32 kHeaderRendered = 4;

// Bit 0x10000 of the object's run-time flags (+0x18): its apply is not handed on to the zone (0x75CA50). [I] Named
// by its use here (0x627F00 is its only other reader, GameObject.h)
constexpr u32 kObjectFlagApplyFrozen = 0x10000;

// The zone's shape types (+0x32): 0 is a sphere, 1 to 3 a box; the shape types 2 and 3 follow only their object's
// translation (0x75CEA0)
constexpr u8 kShapeSphere = 0;
constexpr u8 kShapeBoxFirst = 1;
constexpr u8 kShapeBoxTranslationOnly = 2;
constexpr u8 kShapeBoxLast = 3;

// "Physics Zde World": the physics manager's world index of the zones' entities (0x72CE40(name, 1))
constexpr u32 kZdeWorldIndex = 1;

// A sphere's data (the centre and the radius), the floats of dataOf that a sphere's fit compares
constexpr size_t kSphereFloats = 4;

// The shape's density goes to the library in units of 1000 (the body's density times it, 0x87B210)
constexpr f32 kShapeDensityScale = 1000.0f;

// The matrix's three axes (its rotation's rows and columns), and the column that holds its translation
constexpr int kAxisCount = 3;
constexpr int kTranslationColumn = 3;

// The shape's query flags by layer (0x75E5D0): the group's bit, for the layers 1 to 4
constexpr u64 kQueryFlagsLayer1 = 0x100;
constexpr u64 kQueryFlagsLayer2 = 0x200;
constexpr u64 kQueryFlagsLayer3 = 0x400;
constexpr u64 kQueryFlagsLayer4 = 0x8000;

// The part of the shape a ZDE_LocalPosGet / ZDE_GetMin / ZDE_GetMax native reads (shapeRead)
enum class ShapeField { Centre, Minimum, Maximum };

// The block 0x75E6E0 compares: +0x44's nine floats, the centre, then the box's min and max (a sphere's radius
// is the first of the min's)
std::array<f32, Modifier::kPlacedFloats> dataOf(const Zone& zone) {
    if (zone.shape == kShapeSphere) {
        return {zone.center.x, zone.center.y, zone.center.z, zone.radius, 0, 0, 0, 0, 0};
    }

    return {zone.center.x, zone.center.y, zone.center.z, zone.min.x, zone.min.y,
            zone.min.z,    zone.max.x,    zone.max.y,    zone.max.z};
}

}  // namespace

Modifier::Modifier(Zone zone, u32 fileKey, u32 objectKey)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), zone_(zone), flags_(zone.flags),
      customBits_(zone.designFlags) {
    appliedSet((zone.headerFlags & kHeaderApplied) != 0);
    renderedSet((zone.headerFlags & kHeaderRendered) != 0);
}

Modifier::Modifier(const Modifier& other)
    : LyN::Objects::Modifier(other), zone_(other.zone_), flags_(other.flags_), customBits_(other.customBits_) {
    appliedSet((zone_.headerFlags & kHeaderApplied) != 0);
    renderedSet((zone_.headerFlags & kHeaderRendered) != 0);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 zdeKey, u32 objectKey) {
    auto bytes = library.read(zdeKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", zdeKey));

    return std::make_unique<Modifier>(parse(LyN::Resource::Resource(std::move(*bytes))), zdeKey, objectKey);
}

Modifier::~Modifier() = default;  // the entity (0x75CD90 -> 0x72CEA0) with its body, out of the world first

void Modifier::enterWorld() {
    // 0x75DB20: flag 8 is the modifier's apply flag (+0xC & 2, from the header's bit 0) with its object's
    // run-time control flag 0x400 [I] (above); the body is made at the constructor in the exe (0x75CC90),
    // here when the zone enters its world
    physicsCreate();
    controlApply(applied() && owner() && (owner()->control & LyN::Objects::GameObject::kControlApplied) != 0);
}

void Modifier::applyChanged(bool applies, bool flag) {
    // 0x75CA50
    if (!owner()) return;
    if (flag && !(owner()->control & LyN::Objects::GameObject::kControlApplied)) return;
    if (!flag && (owner()->flags & kObjectFlagApplyFrozen)) return;

    controlApply(applies);
}

void Modifier::controlApply(bool on) {
    // 0x75CA50 / 0x75DB20: flag 8, then 0x75E3B0
    flags_ = on ? u8(flags_ | kFlagApplied) : u8(flags_ & ~kFlagApplied);
    worldUpdate();
}

void Modifier::worldUpdate() {
    // 0x75E3B0: with a body, in its world (vt+0x18) when active, else out of it (vt+0x1C). (The zone's second vtable,
    // +0x2C, is also handed to the world's vt+0xC with 0x2000 / vt+0x10: the world's item list, whose methods for
    // it are all empty, 0x403CA0 / 0x41EB70: nothing to mirror)
    if (!entity_) return;

    if (active())
        entity_->addToWorld();
    else
        entity_->removeFromWorld();
}

void Modifier::physicsCreate() {
    // 0x75CC90: an entity in world 1 (0x72CE40(name, 1); the name, 0x75CF90, is empty), its rigid body
    // (0x724F00 -> 0x8801F0, the wrapper 0x7237B0), made keyframed (vt+0xFC(1)) and a phantom (0x878C80(1)), with
    // the overlap reports on (0x79BAC0(1)), the flag 0x80 off (0x79B8B0(0): whose only other effect, for the entity's
    // vt+8, 0x608520, is empty). Then the shape the file's type asks (0x75EC10)
    LyN::Motion::Physics* physics = LyN::Motion::Physics::instance();
    if (entity_ || !physics) return;

    entity_ = std::make_unique<LyN::Motion::PhysicsEntity>(std::string(), kZdeWorldIndex);
    entity_->zone = this;

    LyN::Motion::PhysicsBody& body = entity_->addBody(std::make_unique<LyN::MotionLibrary::RigidBody>());
    body.setKeyframed(true);
    body.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
    body.flags |= LyN::Motion::PhysicsBody::kFlagOverlaps;
    body.updateLists(false);

    shapeCreate();
}

void Modifier::shapeCreate() {
    // 0x75EC10: when the type differs from the one the shape was made for (+0x33): the entity's body 0 gets a
    // sphere of the radius (0x735850) or a box of half extents (max − min) · 0.5 (0x736270, for the types 1 to 3) at
    // the identity, with the body's density when it isn't static (0x87B210); then it is fitted (0x75E6E0) and put in
    // its collision group (0x75E5D0)
    if (!entity_ || zone_.shape == shapeMade_) return;

    LyN::Motion::PhysicsBody& body = entity_->body(0);
    std::unique_ptr<LyN::MotionLibrary::Shape> shape;

    if (zone_.shape == kShapeSphere) {
        shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(zone_.radius);
    } else if (zone_.shape <= kShapeBoxLast) {
        const Gear::Vec3 half{(zone_.max.x - zone_.min.x) * kHalf, (zone_.max.y - zone_.min.y) * kHalf,
                              (zone_.max.z - zone_.min.z) * kHalf};
        shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(half);
    }

    if (shape) {
        const f32 density = body.isStatic() ? 0.0f : body.density();
        const u32 entry = body.library().addShape(std::move(shape), LyN::MotionLibrary::Transform());
        if (density != 0.0f)
            if (LyN::MotionLibrary::RigidBody* rigid = body.rigid())
                rigid->setShapeDensity(entry, density * kShapeDensityScale);
        body.shapes().push_back(std::make_unique<LyN::Motion::PhysicsShape>(body, entry, nullptr));
    }

    shapeMade_ = zone_.shape;
    shapePlace();
    groupApply();
}

void Modifier::shapePlace() {
    // 0x75E6E0: only with a shape. A sphere whose centre or radius changed since the last fit: the radius (vt+0x98)
    // and the local transform, the identity at the centre (vt+0x1C); a box (types 1 to 3) whose centre, min or max
    // changed: the half extents (max − min) · 0.5 and the transform at (centre + half) + min; the data fitted to
    // is then kept (+0x68)
    if (!entity_ || entity_->body(0).shapes().empty()) return;

    LyN::Motion::PhysicsShape& shape = *entity_->body(0).shapes().front();
    const std::array<f32, kPlacedFloats> now = dataOf(zone_);
    auto differs = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; i++)
            if (!(now[i] == placed_[i])) return true;  // (UCOMISS: a NaN differs)
        return false;
    };

    if (zone_.shape == kShapeSphere) {
        if (differs(0, kSphereFloats)) {
            shape.setRadius(zone_.radius);

            Gear::Mat4 transform = Gear::Mat4::identity();
            transform.at(0, kTranslationColumn) = zone_.center.x;
            transform.at(1, kTranslationColumn) = zone_.center.y;
            transform.at(2, kTranslationColumn) = zone_.center.z;
            shape.setTransform(transform);
        }
    } else if (zone_.shape <= kShapeBoxLast) {
        if (differs(0, kPlacedFloats)) {
#pragma clang fp contract(off)
            const Gear::Vec3 span{zone_.max.x - zone_.min.x, zone_.max.y - zone_.min.y, zone_.max.z - zone_.min.z};
            const Gear::Vec3 half{span.x * kHalf, span.y * kHalf, span.z * kHalf};
            shape.setHalfExtents(half);

            Gear::Mat4 transform = Gear::Mat4::identity();
            transform.at(0, kTranslationColumn) = (zone_.center.x + half.x) + zone_.min.x;
            transform.at(1, kTranslationColumn) = (zone_.center.y + half.y) + zone_.min.y;
            transform.at(2, kTranslationColumn) = (zone_.center.z + half.z) + zone_.min.z;
            shape.setTransform(transform);
        }
    }

    placed_ = now;
}

void Modifier::groupApply() {
    // 0x75E5D0: with a shape and a layer (+0x30) other than the one it was set for (+0x31): the layer's group
    // 1 → 8, 2 → 9, 3 → 10, 4 → 17 (any other 8) with its rules from the table, and the group's bit as the
    // query flags (0x100, 0x200, 0x400, 0x8000); the layer then kept
    if (!entity_ || entity_->body(0).shapes().empty() || zone_.layer == layerApplied_) return;

    LyN::Motion::PhysicsShape& shape = *entity_->body(0).shapes().front();
    const u32 group = collisionGroup();
    u64 queryFlags = kQueryFlagsLayer1;

    switch (zone_.layer) {
        case kLayer2:
            queryFlags = kQueryFlagsLayer2;
            break;
        case kLayer3:
            queryFlags = kQueryFlagsLayer3;
            break;
        case kLayer4:
            queryFlags = kQueryFlagsLayer4;
            break;
        default:
            break;
    }

    shape.setGroup(group, true);
    shape.setQueryFlags(queryFlags);
    layerApplied_ = zone_.layer;
}

void Modifier::layerSet(u8 layer) {
    // ZDE_LayerSet: +0x30, then 0x75E5D0
    zone_.layer = layer;
    groupApply();
}

void Modifier::sizeSet(Gear::Vec3 size) {
#pragma clang fp contract(off)
    // 0x75E150
    if (zone_.shape == kShapeSphere) {
        zone_.radius = size.x;
        shapePlace();
    } else if (zone_.shape <= kShapeBoxLast) {
        const Gear::Vec3 halfSize{size.x * kHalf, size.y * kHalf, size.z * kHalf};
        zone_.min = {zone_.center.x - halfSize.x, zone_.center.y - halfSize.y, zone_.center.z - halfSize.z};
        shapePlace();

        zone_.max = {zone_.center.x + halfSize.x, zone_.center.y + halfSize.y, zone_.center.z + halfSize.z};
        shapePlace();
    }
}

Gear::Mat4 Modifier::block() const {
    // 0x75CEA0: the shape types 0 and 1 copy the object's transform (+0x74's block, whose out-of-date flag
    // 0x8000000 the engine never has: its matrix is always current); 2 and 3 only its translation; the block is
    // otherwise the identity it started as
    Gear::Mat4 result = Gear::Mat4::identity();
    if (!owner()) return result;

    const Gear::Mat4& objectMatrix = owner()->matrix;
    switch (zone_.shape) {
        case kShapeSphere:
        case kShapeBoxFirst:
            result = objectMatrix;
            break;
        case kShapeBoxTranslationOnly:
        case kShapeBoxLast:
            result.at(0, kTranslationColumn) = objectMatrix.at(0, kTranslationColumn);
            result.at(1, kTranslationColumn) = objectMatrix.at(1, kTranslationColumn);
            result.at(2, kTranslationColumn) = objectMatrix.at(2, kTranslationColumn);
            break;
        default:
            break;
    }

    return result;
}

void Modifier::prePhysics() {
    // 0x75E4E0: the block (0x75CEA0); when its rotation (0x75D7B0: the three rows' x, y and z equal) and its
    // translation equal the ones the body was last carried to (+0x15C, +0x19C; a NaN is a difference) nothing
    // more; else the body's matrix set (0xB652B0, vt+0x78: the library body woken) and the block kept (+0x11C)
    if (!entity_ || !owner()) return;

    const Gear::Mat4 target = block();
    bool same = true;

    for (int row = 0; row < kAxisCount && same; row++)
        for (int col = 0; col < kAxisCount; col++)
            if (!(target.at(row, col) == followed_.at(row, col))) {
                same = false;
                break;
            }

    for (int axis = 0; axis < kAxisCount && same; axis++)
        if (!(target.at(axis, kTranslationColumn) == followed_.at(axis, kTranslationColumn))) same = false;

    if (same) return;

    entity_->body(0).setMatrix(target);
    followed_ = target;
}

Gear::Vec3 Modifier::globalPos() const {
    // 0x75CFA0 (then the zone's vt+0x64, [I] its effect isn't traced: the position is the result)
    return owner() ? zone_.worldCenter(owner()->matrix) : Gear::Vec3{};
}

bool Modifier::overlapPos(Gear::Vec3 point) const {
    // 0x775D90: the zone active (0x775DE0: its body in its world, vt+0x14) and body 0's shape wrapper (0x75D330:
    // the entity's first body when it has shapes, its first shape) asked (vt+0x94)
    if (!active() || !entity_ || !entity_->inWorld()) return false;

    LyN::Motion::PhysicsBody& body = entity_->body(0);
    if (body.shapes().empty()) return false;

    return body.shapes().front()->containsPoint(point);
}

// The ZDE_* natives of the AI function table, on ZDE modifiers. A null or non-ZDE modifier reads as outside.
namespace {

Modifier* zoneOf(MDF* zde) { return LyN::Objects::modifierOf<Modifier>(zde, kComponent); }

// 0x75D090 / 0x75D240 / 0x75D150 read the shape (0x603E10): a sphere (shape 0) gives its centre and
// (its radius, 0, 0) for the min and max, a box (1..3) its centre, min and max (from the centre),
// no shape (0xFF) zeros
void shapeRead(MDF* zde, ShapeField field, Gear::Vec3* out) {
    const Modifier* modifier = zoneOf(zde);
    if (!modifier || !out) return;

    const Zone& zone = modifier->zone();
    if (zone.shape == Modifier::kShapeNone) {
        *out = {};
    } else if (zone.shape == kShapeSphere) {
        *out = field == ShapeField::Centre ? zone.center : Gear::Vec3{zone.radius, 0.0f, 0.0f};
    } else if (zone.shape <= kShapeBoxLast) {
        if (field == ShapeField::Centre)
            *out = zone.center;
        else if (field == ShapeField::Minimum)
            *out = zone.min;
        else
            *out = zone.max;
    }
}

}  // namespace

i64 ZDE_OverlapBvPos(MDF* zde, const Gear::Vec3* position) {
    const Modifier* modifier = zoneOf(zde);

    return modifier && position && modifier->overlapPos(*position) ? 1 : 0;
}

void ZDE_LocalPosGet(MDF* zde, Gear::Vec3* out) {
    // 1839, 0x80A300: the centre (0x75D090). [I] Its call of the modifier's vt+0x64 after isn't traced
    shapeRead(zde, ShapeField::Centre, out);
}

void ZDE_GetMin(MDF* zde, Gear::Vec3* out) { shapeRead(zde, ShapeField::Minimum, out); }  // 1834, 0x809DC0 -> 0x75D240
void ZDE_GetMax(MDF* zde, Gear::Vec3* out) { shapeRead(zde, ShapeField::Maximum, out); }  // 1833, 0x809C80 -> 0x75D150

i64 ZDE_OverlapSnPBvBvGetAllObj(MDF* zde, OBJ** out, i64 max) {
    // 0x80A9F0: 0x7752E0(out, max, no point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* modifier = zoneOf(zde);
    const size_t count = modifier && max > 0 ? World::overlapObjects(*modifier, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(count);
}

i64 ZDE_OverlapSnPBvPosGetAllObj(MDF* zde, OBJ** out, i64 max) {
    // 0x80ABF0: 0x7752E0(out, max, the point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* modifier = zoneOf(zde);
    const size_t count = modifier && max > 0 ? World::overlapObjectsAt(*modifier, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(count);
}

i64 ZDE_OverlapSnPBvBvGetAllMdf(MDF* zde, MDF** out, i64 max) {
    // 0x80A7F0: 0x7752E0(out, max, no point test, modifiers), then the filters cleared (0x63C8C0)
    const Modifier* modifier = zoneOf(zde);
    const size_t count = modifier && max > 0 ? World::overlapModifiers(*modifier, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(count);
}

void ZDE_GlobalPosGet(MDF* zde, Gear::Vec3* out) {
    // [I] The exe reads through a null zone; nothing is written without one here
    if (const Modifier* modifier = zoneOf(zde); modifier && out) *out = modifier->globalPos();
}

f32 ZDE_SizeGet(MDF* zde) {
    const Modifier* modifier = zoneOf(zde);

    return modifier ? modifier->zone().size() : 0.0f;
}

i64 ZDE_TypeGet(MDF* zde) {
    const Modifier* modifier = zoneOf(zde);

    return modifier ? i64(modifier->zone().shape) : 0;
}

void ZDE_SizeSet(MDF* zde, const Gear::Vec3* size) {
    if (Modifier* modifier = zoneOf(zde); modifier && size) modifier->sizeSet(*size);
}

i64 ZDE_CustomBitsGet(MDF* zde) {
    // (EAX only: the DLL's users read the low dword)
    const Modifier* modifier = zoneOf(zde);

    return modifier ? i64(modifier->customBits()) : 0;
}

void ZDE_CustomBitsSet(MDF* zde, i64 set, i64 clear) {
    if (Modifier* modifier = zoneOf(zde)) modifier->customBitsSet(u32(set), u32(clear));
}

void ZDE_LayerSet(MDF* zde, i64 layer) {
    if (Modifier* modifier = zoneOf(zde)) modifier->layerSet(u8(layer));
}

}  // namespace LyN::Zones
