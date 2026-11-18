#include "Zones/ZoneModifier.h"

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "World/WorldNatives.h"
#include "Zones/Zone.h"

// ZoneModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ZoneModifier.cpp                  (no class of its own)
//   ZoneNatives.cpp                   (no class of its own)

namespace LyN::Zones {

namespace {

// DAT_00D2509C
constexpr f32 kHalf = 0.5f;

// The block 0x75E6E0 compares: +0x44's nine floats, the centre, then the box's min and max (a sphere's radius
// is the first of the min's)
std::array<f32, 9> dataOf(const Zone& z) {
    if (z.shape == 0) return {z.center.x, z.center.y, z.center.z, z.radius, 0, 0, 0, 0, 0};
    return {z.center.x, z.center.y, z.center.z, z.min.x, z.min.y, z.min.z, z.max.x, z.max.y, z.max.z};
}

}  // namespace

Modifier::Modifier(Zone zone, u32 fileKey, u32 objectKey)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), zone_(zone), flags_(zone.flags),
      customBits_(zone.designFlags) {
    appliedSet((zone.headerFlags & 1) != 0);
    renderedSet((zone.headerFlags & 4) != 0);
}

Modifier::Modifier(const Modifier& o)
    : LyN::Objects::Modifier(o), zone_(o.zone_), flags_(o.flags_), customBits_(o.customBits_) {
    appliedSet((zone_.headerFlags & 1) != 0);
    renderedSet((zone_.headerFlags & 4) != 0);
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
    if (!flag && (owner()->flags & 0x10000)) return;
    controlApply(applies);
}

void Modifier::controlApply(bool on) {
    // 0x75CA50 / 0x75DB20: flag 8, then 0x75E3B0
    flags_ = on ? u8(flags_ | 8) : u8(flags_ & ~8);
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
    entity_ = std::make_unique<LyN::Motion::PhysicsEntity>(std::string(), 1);
    entity_->zone = this;
    LyN::Motion::PhysicsBody& body = entity_->addBody(std::make_unique<LyN::MotionLibrary::RigidBody>());
    body.setKeyframed(true);
    body.library().proxy.flags |= LyN::MotionLibrary::Proxy::Phantom;
    body.flags |= 0x40;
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
    if (zone_.shape == 0) {
        shape = std::make_unique<LyN::MotionLibrary::ShapeSphere>(zone_.radius);
    } else if (zone_.shape < 4) {
        const Gear::Vec3 half{(zone_.max.x - zone_.min.x) * kHalf, (zone_.max.y - zone_.min.y) * kHalf,
                              (zone_.max.z - zone_.min.z) * kHalf};
        shape = std::make_unique<LyN::MotionLibrary::ShapeBox>(half);
    }

    if (shape) {
        const f32 density = body.isStatic() ? 0.0f : body.density();
        const u32 entry = body.library().addShape(std::move(shape), LyN::MotionLibrary::Transform());
        if (density != 0.0f)
            if (LyN::MotionLibrary::RigidBody* r = body.rigid()) r->setShapeDensity(entry, density * 1000.0f);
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
    const std::array<f32, 9> now = dataOf(zone_);
    auto differs = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; i++)
            if (!(now[i] == placed_[i])) return true;  // (UCOMISS: a NaN differs)
        return false;
    };

    if (zone_.shape == 0) {
        if (differs(0, 4)) {
            shape.setRadius(zone_.radius);
            Gear::Mat4 m = Gear::Mat4::identity();
            m.at(0, 3) = zone_.center.x;
            m.at(1, 3) = zone_.center.y;
            m.at(2, 3) = zone_.center.z;
            shape.setTransform(m);
        }
    } else if (zone_.shape < 4) {
        if (differs(0, 9)) {
#pragma clang fp contract(off)
            const Gear::Vec3 span{zone_.max.x - zone_.min.x, zone_.max.y - zone_.min.y, zone_.max.z - zone_.min.z};
            const Gear::Vec3 half{span.x * kHalf, span.y * kHalf, span.z * kHalf};
            shape.setHalfExtents(half);
            Gear::Mat4 m = Gear::Mat4::identity();
            m.at(0, 3) = (zone_.center.x + half.x) + zone_.min.x;
            m.at(1, 3) = (zone_.center.y + half.y) + zone_.min.y;
            m.at(2, 3) = (zone_.center.z + half.z) + zone_.min.z;
            shape.setTransform(m);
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
    u64 bit = 0x100;

    switch (zone_.layer) {
        case 2:
            bit = 0x200;
            break;
        case 3:
            bit = 0x400;
            break;
        case 4:
            bit = 0x8000;
            break;
        default:
            break;
    }

    shape.setGroup(group, true);
    shape.setQueryFlags(bit);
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
    if (zone_.shape == 0) {
        zone_.radius = size.x;
        shapePlace();
    } else if (zone_.shape <= 3) {
        const Gear::Vec3 h{size.x * kHalf, size.y * kHalf, size.z * kHalf};
        zone_.min = {zone_.center.x - h.x, zone_.center.y - h.y, zone_.center.z - h.z};
        shapePlace();
        zone_.max = {zone_.center.x + h.x, zone_.center.y + h.y, zone_.center.z + h.z};
        shapePlace();
    }
}

Gear::Mat4 Modifier::block() const {
    // 0x75CEA0: the shape types 0 and 1 copy the object's transform (+0x74's block, whose out-of-date flag
    // 0x8000000 the engine never has: its matrix is always current); 2 and 3 only its translation; the block is
    // otherwise the identity it started as
    Gear::Mat4 b = Gear::Mat4::identity();
    if (!owner()) return b;
    const Gear::Mat4& m = owner()->matrix;
    switch (zone_.shape) {
        case 0:
        case 1:
            b = m;
            break;
        case 2:
        case 3:
            b.at(0, 3) = m.at(0, 3);
            b.at(1, 3) = m.at(1, 3);
            b.at(2, 3) = m.at(2, 3);
            break;
        default:
            break;
    }

    return b;
}

void Modifier::prePhysics() {
    // 0x75E4E0: the block (0x75CEA0); when its rotation (0x75D7B0: the three rows' x, y and z equal) and its
    // translation equal the ones the body was last carried to (+0x15C, +0x19C; a NaN is a difference) nothing
    // more; else the body's matrix set (0xB652B0, vt+0x78: the library body woken) and the block kept (+0x11C)
    if (!entity_ || !owner()) return;
    const Gear::Mat4 b = block();
    bool same = true;
    for (int row = 0; row < 3 && same; row++)
        for (int col = 0; col < 3; col++)
            if (!(b.at(row, col) == followed_.at(row, col))) {
                same = false;
                break;
            }
    for (int col = 0; col < 3 && same; col++)
        if (!(b.at(col, 3) == followed_.at(col, 3))) same = false;
    if (same) return;
    entity_->body(0).setMatrix(b);
    followed_ = b;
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

namespace {
Modifier* zoneOf(MDF* zde) { return LyN::Objects::modifierOf<Modifier>(zde, kComponent); }
}  // namespace

i64 ZDE_OverlapBvPos(MDF* zde, const Gear::Vec3* position) {
    const Modifier* m = zoneOf(zde);
    return m && position && m->overlapPos(*position) ? 1 : 0;
}

namespace {
// 0x75D090 / 0x75D240 / 0x75D150 read the shape (0x603E10): a sphere (shape 0) gives its centre and
// (its radius, 0, 0) for the min and max, a box (1..3) its centre, min and max (from the centre),
// no shape (0xFF) zeros
void shapeRead(MDF* zde, int what, Gear::Vec3* out) {
    const Modifier* m = LyN::Objects::modifierOf<Modifier>(zde, kComponent);
    if (!m || !out) return;
    const Zone& z = m->zone();
    if (z.shape == 0xFF) {
        *out = {};
    } else if (z.shape == 0) {
        *out = what == 0 ? z.center : Gear::Vec3{z.radius, 0.0f, 0.0f};
    } else if (z.shape < 4) {
        *out = what == 0 ? z.center : what == 1 ? z.min : z.max;
    }
}
}  // namespace

void ZDE_LocalPosGet(MDF* zde, Gear::Vec3* out) {
    // 1839, 0x80A300: the centre (0x75D090). [I] Its call of the modifier's vt+0x64 after isn't traced
    shapeRead(zde, 0, out);
}

void ZDE_GetMin(MDF* zde, Gear::Vec3* out) { shapeRead(zde, 1, out); }  // 1834, 0x809DC0 -> 0x75D240
void ZDE_GetMax(MDF* zde, Gear::Vec3* out) { shapeRead(zde, 2, out); }  // 1833, 0x809C80 -> 0x75D150

i64 ZDE_OverlapSnPBvBvGetAllObj(MDF* zde, OBJ** out, i64 max) {
    // 0x80A9F0: 0x7752E0(out, max, no point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapObjects(*m, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(n);
}

i64 ZDE_OverlapSnPBvPosGetAllObj(MDF* zde, OBJ** out, i64 max) {
    // 0x80ABF0: 0x7752E0(out, max, the point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapObjectsAt(*m, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(n);
}

i64 ZDE_OverlapSnPBvBvGetAllMdf(MDF* zde, MDF** out, i64 max) {
    // 0x80A7F0: 0x7752E0(out, max, no point test, modifiers), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapModifiers(*m, out, size_t(max)) : 0;
    LyN::World::queryFilters().clear();

    return i64(n);
}

void ZDE_GlobalPosGet(MDF* zde, Gear::Vec3* out) {
    // [I] The exe reads through a null zone; nothing is written without one here
    if (const Modifier* m = zoneOf(zde); m && out) *out = m->globalPos();
}

f32 ZDE_SizeGet(MDF* zde) {
    const Modifier* m = zoneOf(zde);
    return m ? m->zone().size() : 0.0f;
}

i64 ZDE_TypeGet(MDF* zde) {
    const Modifier* m = zoneOf(zde);
    return m ? i64(m->zone().shape) : 0;
}

void ZDE_SizeSet(MDF* zde, const Gear::Vec3* size) {
    if (Modifier* m = zoneOf(zde); m && size) m->sizeSet(*size);
}

i64 ZDE_CustomBitsGet(MDF* zde) {
    // (EAX only: the DLL's users read the low dword)
    const Modifier* m = zoneOf(zde);
    return m ? i64(m->customBits()) : 0;
}

void ZDE_CustomBitsSet(MDF* zde, i64 set, i64 clear) {
    if (Modifier* m = zoneOf(zde)) m->customBitsSet(u32(set), u32(clear));
}

void ZDE_LayerSet(MDF* zde, i64 layer) {
    if (Modifier* m = zoneOf(zde)) m->layerSet(u8(layer));
}

}  // namespace LyN::Zones
