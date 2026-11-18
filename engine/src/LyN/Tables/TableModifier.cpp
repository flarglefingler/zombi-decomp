#include "Tables/TableModifier.h"

#include <algorithm>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/ObjectModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// TableModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   TableModifier.cpp                 (no class of its own)
//   TableNatives.cpp                  (no class of its own)
//   group.cpp                         (no class of its own)
//   shape.cpp                         (no class of its own)

namespace LyN::Tables {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Group> group,
                   std::shared_ptr<const ShapeTable> shapes, u32 defaultShape, u32 defaultSkeleton)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), group_(std::move(group)), shapes_(std::move(shapes)),
      defaultShape_(defaultShape), defaultSkeleton_(defaultSkeleton) {}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 tblKey, u32 objectKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    // 0x73B780: the modifier header (0x6ECBB0), the group (big::RefSerializer, loaded with
    // 0x7A66B0) and shape (0x73BCA0) references, u32 po_New->mu32_Default, u32
    // po_New->mu32_DefaultSkl, the modifier's tail (0x6ECC40)
    const LyN::Resource::Resource tbl = read(tblKey);
    LyN::Resource::Reader r(tbl.data());
    LyN::Objects::readModifierHeader(tbl);
    r.skip(18);
    const u32 groupKey = tbl.keyAt(r.pos(), r.readU32());
    const u32 shapeKey = tbl.keyAt(r.pos(), r.readU32());
    const u32 defaultShape = r.readU32();
    const u32 defaultSkeleton = r.readU32();
    auto group = groupKey ? std::make_shared<const Group>(parseGroup(read(groupKey))) : nullptr;
    auto shapes = shapeKey ? std::make_shared<const ShapeTable>(parseShapeTable(read(shapeKey))) : nullptr;

    return std::make_unique<Modifier>(tblKey, objectKey, std::move(group), std::move(shapes), defaultShape,
                                      defaultSkeleton);
}

u32 Modifier::groupKey(const LyN::Resource::Resource& tbl) {
    // (0x73B780's first reference, as load reads it)
    LyN::Resource::Reader r(tbl.data());
    LyN::Objects::readModifierHeader(tbl);
    r.skip(18);

    return tbl.keyAt(r.pos(), r.readU32());
}

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto m = std::make_unique<Modifier>(fileKey(), objectKey(), group_, shapes_, defaultShape_, defaultSkeleton_);
    m->setId(id());
    return m;
}

void Modifier::init() {
    // 0x69EAC0
    LyN::Objects::GameObject* o = owner();
    if (!o || !o->inWorld()) return;
    skeleton_ = static_cast<LyN::Skeleton::Modifier*>(
        o->modifierById(LyN::Skeleton::kComponent, i32(defaultSkeleton_)));  // 0x6339A0
    if (skeleton_) shapeSet(i32(defaultShape_) - 1);
}

void Modifier::shapeSet(i32 shape) {
    // 0x69EC70 (with shape + 1)
    LyN::Objects::GameObject* o = owner();
    if (!o || !skeleton_ || skeleton_->skeleton().bones().empty() || !group_ || !shapes_) return;

    // 0x6A0460: each shape link's object loses its apply and render bits and is destroyed
    // (0x632A60), and the link goes; the others stay
    for (size_t i = 0; i < links_.size();) {
        if (links_[i].type & 1) {
            i++;
            continue;
        }

        LyN::Objects::GameObject* linked = links_[i].object;
        linked->controlApplySet(false);
        linked->controlRenderSet(false);
        linked->world().destroy(*linked);
        links_.erase(links_.begin() + i64(i));
    }

    shape_ = -1;
    if (shape >= 0 && size_t(shape) < shapes_->shapes.size()) {
        shape_ = shape;
        LyN::World::Objects& world = o->world();
        for (const Shape::Entry& e : shapes_->shapes[size_t(shape)].entries) {
            // The group object by its id (0x6A1130) and the bone (0x635660)
            const int at = e.object != ~0u ? group_->find(e.object) : -1;
            LyN::Objects::GameObject* model = at >= 0 ? world.model(group_->objects[size_t(at)].key) : nullptr;
            const int bone = skeleton_->skeleton().find(e.channel);

            if (!model || bone < 0) continue;
            LyN::Objects::GameObject* copy = objectCopy(*model);  // 0x6A0760
            if (!copy) continue;

            // At the bone: the entry's offset times the bone's world matrix (0x6379F0, 0x4B0EE0),
            // set with 0x62F880 (1, 1)
            const Gear::Mat4 m = LyN::Math::mul(e.offset, boneWorld(bone));
            copy->matrixSetM44(&m);

            // 0x6A06F0(channel, id, object, 2), its offset the entry's (0x476350)
            links_.push_back({nextSerial_++, e.channel, e.id, e.offset, copy, 2});
            // (The copy's initialisation, 0x632250, queued every change flag for the flush,
            // obj::GameObject::kInitChanges: its modifiers get them before the frame renders, the
            // link made, so a skinned visual's volume goes into this bone's space, 0x63EDD0)
        }
    }

    // 0x69EE43: 0x63DB30(0x104) on the owner: 0x100, with which this table's vt+0x40 hands 0x104 on
    // to the shape objects with control bit 2 (their volumes in their bones' space, 0x63EDD0),
    // then flag 4: the table's +0x68 around them (stateChange), and the owner's volume from it
    o->stateChange(0x104);
}

LyN::Objects::GameObject* Modifier::objectCopy(LyN::Objects::GameObject& model) {
    // 0x6A0760: a new object (+0x18 | 0x300, | 0x10) with the model's modifiers (0x631D70), its
    // control bits 0x4 and 0x10 (apply, render from load) from the model, the owner (+0x58: the
    // owner, its skeleton, this table), the owner's dynamic state (+0x4D) and sectors (0x63D960),
    // added to the world (0x610030) and initialised (0x632250); then the skeleton binds it
    // (0x638050). [I] +0x18's 0x300 is taken as "applied by its table, not the object pass".
    LyN::Objects::GameObject* owner = this->owner();
    LyN::Objects::GameObject* copy = model.duplicate();
    if (!copy) return nullptr;
    copy->appliedByOwner = true;
    copy->ownerSectors = true;
    copy->tableLink = LyN::Objects::GameObject::TableLink{owner, skeleton_, this};  // +0x18 | 0x100, +0x58
    copy->flags |= LyN::Objects::GameObject::kFlagTableShape;                     // +0x18 | 0x200
    copy->dynamicState = owner->dynamicState;
    copy->sectors = owner->sectors;
    skeleton_->bind(*copy);

    // The second initialisation (0x632250, the link made) recomputes its effective apply
    // and render bits (0x632BA0, 0x632D10), following the table owner.
    copy->appliedUpdate();
    copy->renderedUpdate();

    return copy;
}

Gear::Mat4 Modifier::boneWorld(int bone) const {
    // 0x6379F0: the bone's owner matrix (0x637F50) through the object's transform block
    return LyN::Math::mul(skeleton_->owners()[size_t(bone)], owner()->matrix);
}

void Modifier::apply(f32 dt) {
    // 0x69E710 (each link's object's 0x63D530)
    for (const Link& l : links_)
        if (!(l.type & 1) && (l.object->control & LyN::Objects::GameObject::kControlApplied)) l.object->apply(dt);
}

void Modifier::prepare() {
    // 0x69E7C0 -> 0x6A11A0: only with a skeleton (and its .skn)
    if (skeleton_ && !skeleton_->skeleton().bones().empty()) {
        for (const Link& l : links_) {
            const int bone = skeleton_->skeleton().find(l.channel);
            if (bone < 0) continue;  // (0x6379F0 with -1 isn't guarded in the exe)
            const Gear::Mat4 m = LyN::Math::mul(l.offset, boneWorld(bone));
            l.object->matrixSetM44(&m);
        }
    }

    // then the shape links' objects with +0x14 & 0x400008 pass their modifiers' vt+0x3C
    for (const Link& l : links_)
        if (!(l.type & 1) && (l.object->control & LyN::Objects::GameObject::kControlApplied))
            for (const auto& m : l.object->modifiers()) m->prepare();
}

void Modifier::skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) {
    // 0x69EBC0 -> 0x63DAC0 on each linked object with bit 2
    for (const Link& l : links_)
        if (l.type & 2)
            for (const auto& m : l.object->modifiers()) m->skinPlace(world, position, skeleton);
}

void Modifier::stateChange(u32 flags) {
    // 0x69EF20, flag 0x100: only the shape links (+0x4C bit 0 clear); the objects TBL_LinkCreate
    // linked are placed in the sectors by themselves (linkCreate)
    if (!owner()) return;

    // (A shape object keeps the sectors its copy took from the owner, 0x6A0760 -> 0x63D960: it
    // isn't placed, 0x63E1E0 skipping +0x18 & 0x200, and nothing else writes an object's +0x3C /
    // +0x4C but its construction, 0x630215, its initialisation, 0x6323DD, and that placement; so a
    // character's outfit and eyes, set up before its first placement, stay in sector 0.)
    if (flags & 0x100)
        for (const Link& l : links_) {
            if ((l.type & 1) || !(l.object->control & 2)) continue;
            l.object->stateChange(flags);
        }
    if (!(flags & 4)) return;

    // Flag 4: +0x68 around the shape objects' volumes in the owner's space
    box_.reset();
    const Gear::Mat4 inverse = LyN::Math::invertAffine(owner()->matrix);  // 0x4B0A90
    Gear::Vec3 lo, hi;
    bool any = false;

    for (const Link& l : links_) {
        if ((l.type & 1) || !l.object->volume) continue;
        const Gear::Mat4 m = LyN::Math::mul(l.object->matrix, inverse);  // 0x4B0EE0
        const LyN::K3D::WorldBox b = LyN::K3D::worldBox(*l.object->volume, m);  // the volume's vt+0x38
        const Gear::Vec3 blo = b.center - b.half, bhi = b.center + b.half;

        if (!any) {
            lo = blo, hi = bhi, any = true;
        } else {
            lo = {std::min(lo.x, blo.x), std::min(lo.y, blo.y), std::min(lo.z, blo.z)};
            hi = {std::max(hi.x, bhi.x), std::max(hi.y, bhi.y), std::max(hi.z, bhi.z)};
        }
    }

    if (!any) return;
    LyN::K3D::ObjectVolume v;  // 0xB6ECF0
    v.kind = LyN::K3D::ObjectVolume::Kind::Box;
    v.center = (lo + hi) * 0.5f;
    v.half = hi - v.center;
    box_ = v;
}

u32 Modifier::linkCreate(u32 channel, LyN::Objects::GameObject& o) {
    // 0x6A0580: +0x18 | 0x100 and +0x58 first
    o.tableLink = LyN::Objects::GameObject::TableLink{owner(), skeleton_, this};
    u32 type = 1;
    if (!o.modifier(LyN::Skeleton::kComponent, 0) && skeleton_) {
        for (const auto& m : o.modifiers())
            if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->skinned()) {
                type = 3;
                break;
            }
    }

    if (type == 3) {
        skeleton_->bind(o);  // 0x638050

        // 0x63DB30(4): the link isn't made yet (0x6A06F0 below), so the volume stays the visual's
        // own (0x63EDD0 finds no bone); the flags its initialisation queued give it its bone's at
        // the flush (an OBJ_Duplicate copy's, obj::GameObject::kInitChanges)
        o.stateChange(4);
    }

    // Its sectors stay its own: 0x6A0580 doesn't hand it its owner's (a shape's copy does, 0x6A0760
    // -> 0x63D960) and doesn't make it a shape object (+0x18 & 0x200), so it's placed by itself
    // like any object in the world (+0x18 & 0x400000, set when it entered it, 0x610030): at the
    // flush after each move (0x610AE0 -> 0x63E1E0, which skips only the objects out of the world
    // and the shape objects), by its own secto mask, where the table's vt+0x3C puts it at its bone
    // every frame (0x6A11A0). The zombies' heads and accessories (secto mask 0xFF) follow their
    // bones' sectors; a weapon's puppet (mask 0) stays in sector 0.
    const u32 serial = nextSerial_++;
    links_.push_back({serial, channel, ~0u, Gear::Mat4::identity(), &o, type});

    return serial;
}

void Modifier::linkDestroy(u32 serial) {
    // 0x6A09F0
    for (size_t i = 0; i < links_.size(); i++)
        if (links_[i].serial == serial) {
            links_[i].object->tableLink.reset();  // +0x58 freed, +0x18 & ~0x100
            links_.erase(links_.begin() + i64(i));
            return;
        }
}

void Modifier::linkOffsetSet(u32 serial, const Gear::Mat4& offset) {
    // TBL_LinkOffsetSet (0x73A740): the link found by its serial (0xB9F5D0), its offset (+0x14)
    // copied (0x476350)
    for (Link& l : links_)
        if (l.serial == serial) {
            l.offset = offset;
            return;
        }
}

bool Modifier::linkExists(u32 serial) const {
    for (const Link& l : links_)
        if (l.serial == serial) return true;
    return false;
}

void Modifier::viewportVisibilitySet(u32 value, u32 mask) {
    // 0x69EE80
    for (const Link& l : links_)
        if (l.object) l.object->viewportVisibilitySet(value, mask);
}

void Modifier::applyChanged(bool, bool) {
    // vt+0x9C (0x69E880): shape links only; free links retain their own apply control.
    for (const Link& l : links_)
        if (!(l.type & 1)) l.object->appliedUpdate();
}

void Modifier::renderChanged(bool) {
    // vt+0xA0 (0x69E920): vt+0x40(1), then each shape link's object's rendered bit again (0x632D10)
    stateChange(1);
    for (const Link& l : links_)
        if (!(l.type & 1)) l.object->renderedUpdate();
}

void Modifier::teardown() {
    // 0x6A0AA0
    for (const Link& l : links_) {
        if (!l.object) continue;
        if (!(l.type & 1)) {
            l.object->world().destroy(*l.object);
        } else if (l.object->tableLink && l.object->tableLink->table == this) {
            l.object->tableLink.reset();
        }
    }

    links_.clear();
    nextSerial_ = 0;  // (+0x60 = 0)
}

void Modifier::linkForget(const LyN::Objects::GameObject& object) {
    // 0x632690's part: the object's link found (0x6A0C70: the first whose object it is, by serial)
    // and undone (0x6A09F0)
    for (const Link& l : links_)
        if (l.object == &object) {
            linkDestroy(l.serial);
            return;
        }
}

u32 Modifier::linkChannel(const LyN::Objects::GameObject& object) const {
    // 0x6A0BA0: in the map's order (by serial)
    for (const Link& l : links_)
        if (l.object == &object) return l.channel;
    return 0xFF;
}

LyN::Objects::GameObject* Modifier::linkObject(u32 channel, u32 id) const {
    // 0x6A0D50: in the map's order (by serial)
    for (const Link& l : links_)
        if (l.channel == channel && l.id == id) return l.object;
    return nullptr;
}

void TBL_SetShape(MDF* table, i64 shape) {
    // 0x69EC70(shape + 1): 0 is none
    if (Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent))
        t->shapeSet(shape + 1 == 0 ? -1 : i32(shape));
}

i64 TBL_NumShapesGet(MDF* table) {
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    return t ? i64(u16(t->shapeCount())) : 0;  // the .shp's u16
}

OBJ* TBL_ObjGetById(MDF* table, i64 channel, i64 id) {
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    return t ? t->linkObject(u32(channel), u32(id)) : nullptr;
}

OBJ* TBL_DuplicateShapeObj(MDF* table, i64 channel, i64 id, Gear::Mat4* bind) {
    // 0x739D00
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    LyN::Objects::GameObject* shape = t ? t->linkObject(u32(channel), u32(id)) : nullptr;  // 0x6A0D50
    if (!shape) return nullptr;
    LyN::Objects::GameObject* copy = shape->duplicate();  // 0x633320(1, 0, 1), 0x632560
    if (!copy) return nullptr;
    if (LyN::Skeleton::Modifier* s = t->tableSkeleton()) {
        const int bone = s->skeleton().find(u32(channel));  // 0x635660
        if (bone >= 0) {
            const Gear::Mat4& b = s->skeleton().bind()[size_t(bone)];
            if (bind) *bind = b;  // 0x476350

            // 0x4B0A90 (the inverse, the .skn's own +0x38 made the same way), 0xB64820, 0x4E41F0
            const Gear::Mat4 m = LyN::Math::mul(s->skeleton().invBind()[size_t(bone)], copy->matrix);
            copy->matrixSetM44(&m);  // 0x62F880(.., 1, 1)
        }
    }

    return copy;
}

i64 TBL_NumShapeObjsGet(MDF* table) {
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    return t ? i64(t->shapeObjects().size()) : 0;
}

i64 TBL_ShapeObjsGet(MDF* table, OBJ** out, i64 count) {
    // the array zeroed, then filled up to `count`; how many were written
    for (i64 i = 0; i < count; i++) out[i] = nullptr;
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    if (!t) return 0;
    i64 n = 0;
    for (LyN::Objects::GameObject* o : t->shapeObjects()) {
        if (n >= count) break;
        out[n++] = o;
    }

    return n;
}

i64 TBL_LinkCreate(MDF* table, i64 channel, OBJ* object) {
    Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    return t && object ? i64(t->linkCreate(u32(channel), *LyN::Objects::GameObject::from(object))) : -1;
}

void TBL_LinkDestroy(MDF* table, i64 link) {
    if (Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent)) t->linkDestroy(u32(link));
}

i64 TBL_LinkExists(MDF* table, i64 link) {
    const Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    return t && t->linkExists(u32(link)) ? 1 : 0;
}

void TBL_LinkOffsetSet(MDF* table, i64 link, const Gear::Mat4* offset) {
    if (Modifier* t = LyN::Objects::modifierOf<Modifier>(table, kComponent); t && offset)
        t->linkOffsetSet(u32(link), *offset);
}

int Group::find(u32 id) const {
    // 0x6A1130: the ids as u16
    for (size_t i = 0; i < objects.size(); i++)
        if (objects[i].id == u16(id)) return int(i);
    return -1;
}

Group parseGroup(const LyN::Resource::Resource& resource) {
    // 0x7A66B0: per reference (the header's count), the object and the reference's u16 at +8
    resource.expectTag("GRP_");
    Group g;
    for (const LyN::Resource::Ref& ref : resource.refs()) g.objects.push_back({ref.key, u16(ref.role)});

    return g;
}

ShapeTable parseShapeTable(const LyN::Resource::Resource& resource) {
    resource.expectTag("SHP_");
    ShapeTable t;
    t.version = resource.version();

    // 0x73BB40: u16 m_numShapes (below version 8 a 0xC0DE there is followed by a u16 version and
    // the count), u16 m_flags (bit 0 cleared), then the shapes (0x7A6A80). Only version 9 is
    // shipped (all 126 files); the older entry forms (a u32 type, a u16 id, a rotation and
    // translation instead of the matrix) aren't read.
    if (t.version < 9) throw Gear::LoadError(Gear::format(".shp version %u isn't read", t.version));
    LyN::Resource::Reader r(resource.data());
    t.shapes.resize(r.readU16());
    t.flags = r.readU16() & 0xFFFE;
    for (Shape& s : t.shapes) {
        // 0x7A6A80: a 0x40-byte name the loader skips, u32 m_numEntry, the entries (0x847030):
        // u32 m_channel, u32 m_id, the group object's id (4 bytes), 16 x f32 m_offset
        s.name = r.readFixedString(0x40);
        s.entries.resize(r.readU32());
        for (Shape::Entry& e : s.entries) {
            e.channel = r.readU32();
            e.id = r.readU32();
            e.object = r.readU32();
            f32 m[16];
            for (f32& v : m) v = r.readF32();
            for (int i = 0; i < 16; i++) e.offset.m[i] = m[i];
        }
    }

    if (r.remaining()) throw Gear::LoadError(Gear::format(".shp: %zu bytes left over", r.remaining()));
    return t;
}

}  // namespace LyN::Tables
