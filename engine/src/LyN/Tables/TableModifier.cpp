#include "Tables/TableModifier.h"

#include <algorithm>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Objects/GameObject.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/ObjectModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// TableModifier (source): the table modifier (outfits for a character), its group and shapes files, and the TBL_*
// natives that act on it.
//   Modifier        the table modifier: loads the .tbl, sets a shape (a copy of each entry's group object, linked to
//                   its bone), links other objects to bones (TBL_LinkCreate), and carries the linked objects to their
//                   bones before each frame
//   TBL_*           the natives of the AI function table on table modifiers
//   Group, shapes   the readers of the .grp and the .shp files (Group::find, parseGroup, parseShapeTable); they stay
//                   last, as in the old sources: the object code of the file keeps its function order
// Was: modifier.cpp (Modifier), natives.cpp (the TBL_* natives), group.cpp (Group), shape.cpp (the shapes).
// Docs: docs/formats/visual.md, The first-person body (the .tbl, .grp and .shp).

namespace LyN::Tables {

namespace {

// The files' tags (the resource header checks them)
constexpr const char* kGroupTag = "GRP_";
constexpr const char* kShapeTableTag = "SHP_";

// The .shp's format (0x73BB40, 0x7A6A80): only version 9 is read (all 126 shipped files); the flags word's bit 0 is
// cleared; each shape starts with a name field the loader skips; an entry's offset is 16 floats
constexpr u32 kShapeTableVersion = 9;
constexpr u32 kShapeFlagsKept = 0xFFFE;
constexpr size_t kShapeNameBytes = 0x40;
constexpr int kMatrixFloats = 16;

// The modifier header (0x6ECC80) with its prefab reference, which the .tbl's own fields follow
constexpr size_t kModifierHeaderBytes = 18;

// [I] An object's control bit 2, which the table's state change (0x69EF20) requires of a shape link's object before it
// hands the flags on to it; what the bit means in the exe isn't traced.
constexpr u32 kControlStateChangeTarget = 2;

}  // namespace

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
    LyN::Resource::Reader reader(tbl.data());
    LyN::Objects::readModifierHeader(tbl);
    reader.skip(kModifierHeaderBytes);

    // Save the reference offset before advancing. Function arguments can be evaluated in either order.
    const size_t groupAt = reader.pos();
    const u32 groupKey = tbl.keyAt(groupAt, reader.readU32());
    const size_t shapeAt = reader.pos();
    const u32 shapeKey = tbl.keyAt(shapeAt, reader.readU32());
    const u32 defaultShape = reader.readU32();
    const u32 defaultSkeleton = reader.readU32();
    auto group = groupKey ? std::make_shared<const Group>(parseGroup(read(groupKey))) : nullptr;
    auto shapes = shapeKey ? std::make_shared<ShapeTable>(parseShapeTable(read(shapeKey))) : nullptr;

    // COP_H_M_First_Reg_Test_Fluo ships with Arms00 on Spine2 and Arms01 on
    // Hips. Match the other fluorescent police outfit: Arms01 on Spine2,
    // LoBody00 on Hips. Leave corrected or replaced outfit tables alone.
    if (shapeKey == 0x05D19EC0 && groupKey == 0x05D19EBE && shapes->shapes.size() == 2) {
        auto& fluo = shapes->shapes[1];
        const auto& normal = shapes->shapes[0].entries;
        if (fluo.name == "COP_H_M_First_Reg_Test_Fluo" && fluo.entries.size() == 2 && normal.size() == 2) {
            auto& arms = fluo.entries[0];
            auto& legs = fluo.entries[1];
            if (arms.channel == 0x1630ABF4 && arms.object == 0 && legs.channel == 0xDED10611 && legs.object == 2 &&
                normal[1].channel == legs.channel && normal[1].object == 1) {
                arms.object = legs.object;
                legs.object = normal[1].object;
            }
        }
    }

    return std::make_unique<Modifier>(tblKey, objectKey, std::move(group), std::move(shapes), defaultShape,
                                      defaultSkeleton);
}

u32 Modifier::groupKey(const LyN::Resource::Resource& tbl) {
    // (0x73B780's first reference, as load reads it)
    LyN::Resource::Reader reader(tbl.data());
    LyN::Objects::readModifierHeader(tbl);
    reader.skip(kModifierHeaderBytes);

    const size_t groupAt = reader.pos();
    return tbl.keyAt(groupAt, reader.readU32());
}

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto duplicate =
        std::make_unique<Modifier>(fileKey(), objectKey(), group_, shapes_, defaultShape_, defaultSkeleton_);
    duplicate->setId(id());

    return duplicate;
}

void Modifier::init() {
    // 0x69EAC0
    LyN::Objects::GameObject* ownerObject = owner();
    if (!ownerObject || !ownerObject->inWorld()) return;

    skeleton_ = static_cast<LyN::Skeleton::Modifier*>(
        ownerObject->modifierById(LyN::Skeleton::kComponent, i32(defaultSkeleton_)));  // 0x6339A0
    if (skeleton_) shapeSet(i32(defaultShape_) - 1);
}

void Modifier::shapeSet(i32 shape) {
    // 0x69EC70 (with shape + 1)
    LyN::Objects::GameObject* ownerObject = owner();
    if (!ownerObject || !skeleton_ || skeleton_->skeleton().bones().empty() || !group_ || !shapes_) return;

    // 0x6A0460: each shape link's object loses its apply and render bits and is destroyed
    // (0x632A60), and the link goes; the others stay
    for (size_t i = 0; i < links_.size();) {
        if (links_[i].type & Link::kNotShapeBit) {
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
        LyN::World::Objects& world = ownerObject->world();

        for (const Shape::Entry& entry : shapes_->shapes[size_t(shape)].entries) {
            // The group object by its id (0x6A1130) and the bone (0x635660)
            const int groupIndex = entry.object != Shape::Entry::kNoObject ? group_->find(entry.object) : -1;
            LyN::Objects::GameObject* model =
                groupIndex >= 0 ? world.model(group_->objects[size_t(groupIndex)].key) : nullptr;
            const int bone = skeleton_->skeleton().find(entry.channel);

            if (!model || bone < 0) continue;

            LyN::Objects::GameObject* copy = objectCopy(*model);  // 0x6A0760
            if (!copy) continue;

            // At the bone: the entry's offset times the bone's world matrix (0x6379F0, 0x4B0EE0),
            // set with 0x62F880 (1, 1)
            const Gear::Mat4 placement = LyN::Math::mul(entry.offset, boneWorld(bone));
            copy->matrixSetM44(&placement);

            // 0x6A06F0(channel, id, object, 2), its offset the entry's (0x476350)
            links_.push_back({nextSerial_++, entry.channel, entry.id, entry.offset, copy, Link::kShape});
            // (The copy's initialisation, 0x632250, queued every change flag for the flush,
            // obj::GameObject::kInitChanges: its modifiers get them before the frame renders, the
            // link made, so a skinned visual's volume goes into this bone's space, 0x63EDD0)
        }
    }

    // 0x69EE43: 0x63DB30(0x104) on the owner: 0x100, with which this table's vt+0x40 hands 0x104 on
    // to the shape objects with control bit 2 (their volumes in their bones' space, 0x63EDD0),
    // then flag 4: the table's +0x68 around them (stateChange), and the owner's volume from it
    ownerObject->stateChange(LyN::Objects::GameObject::kChangeStateRefresh | LyN::Objects::GameObject::kChangeVolume);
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
    for (const Link& link : links_)
        if (!(link.type & Link::kNotShapeBit) && (link.object->control & LyN::Objects::GameObject::kControlApplied))
            link.object->apply(dt);
}

void Modifier::prepare() {
    // 0x69E7C0 -> 0x6A11A0: only with a skeleton (and its .skn)
    if (skeleton_ && !skeleton_->skeleton().bones().empty()) {
        for (const Link& link : links_) {
            const int bone = skeleton_->skeleton().find(link.channel);
            if (bone < 0) continue;  // (0x6379F0 with -1 isn't guarded in the exe)

            const Gear::Mat4 placement = LyN::Math::mul(link.offset, boneWorld(bone));
            link.object->matrixSetM44(&placement);
        }
    }

    // then the shape links' objects with +0x14 & 0x400008 pass their modifiers' vt+0x3C
    for (const Link& link : links_)
        if (!(link.type & Link::kNotShapeBit) && (link.object->control & LyN::Objects::GameObject::kControlApplied))
            for (const auto& objectModifier : link.object->modifiers()) objectModifier->prepare();
}

void Modifier::skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) {
    // 0x69EBC0 -> 0x63DAC0 on each linked object with bit 2
    for (const Link& link : links_)
        if (link.type & Link::kSkinPlaceBit)
            for (const auto& objectModifier : link.object->modifiers())
                objectModifier->skinPlace(world, position, skeleton);
}

void Modifier::stateChange(u32 flags) {
    // 0x69EF20, flag 0x100: only the shape links (+0x4C bit 0 clear); the objects TBL_LinkCreate
    // linked are placed in the sectors by themselves (linkCreate)
    if (!owner()) return;

    // (A shape object keeps the sectors its copy took from the owner, 0x6A0760 -> 0x63D960: it
    // isn't placed, 0x63E1E0 skipping +0x18 & 0x200, and nothing else writes an object's +0x3C /
    // +0x4C but its construction, 0x630215, its initialisation, 0x6323DD, and that placement; so a
    // character's outfit and eyes, set up before its first placement, stay in sector 0.)
    if (flags & LyN::Objects::GameObject::kChangeStateRefresh)
        for (const Link& link : links_) {
            if ((link.type & Link::kNotShapeBit) || !(link.object->control & kControlStateChangeTarget)) continue;
            link.object->stateChange(flags);
        }
    if (!(flags & LyN::Objects::GameObject::kChangeVolume)) return;

    // Flag 4: +0x68 around the shape objects' volumes in the owner's space
    box_.reset();
    const Gear::Mat4 inverse = LyN::Math::invertAffine(owner()->matrix);  // 0x4B0A90
    Gear::Vec3 low, high;
    bool any = false;

    for (const Link& link : links_) {
        if ((link.type & Link::kNotShapeBit) || !link.object->volume) continue;

        const Gear::Mat4 inOwnerSpace = LyN::Math::mul(link.object->matrix, inverse);  // 0x4B0EE0

        // the volume's vt+0x38
        const LyN::K3D::WorldBox worldBox = LyN::K3D::worldBox(*link.object->volume, inOwnerSpace);
        const Gear::Vec3 boxLow = worldBox.center - worldBox.half;
        const Gear::Vec3 boxHigh = worldBox.center + worldBox.half;

        if (!any) {
            low = boxLow;
            high = boxHigh;
            any = true;
        } else {
            low = {std::min(low.x, boxLow.x), std::min(low.y, boxLow.y), std::min(low.z, boxLow.z)};
            high = {std::max(high.x, boxHigh.x), std::max(high.y, boxHigh.y), std::max(high.z, boxHigh.z)};
        }
    }

    if (!any) return;

    LyN::K3D::ObjectVolume volume;  // 0xB6ECF0
    volume.kind = LyN::K3D::ObjectVolume::Kind::Box;
    volume.center = (low + high) * 0.5f;
    volume.half = high - volume.center;
    box_ = volume;
}

u32 Modifier::linkCreate(u32 channel, LyN::Objects::GameObject& object) {
    // 0x6A0580: +0x18 | 0x100 and +0x58 first
    object.tableLink = LyN::Objects::GameObject::TableLink{owner(), skeleton_, this};
    u32 type = Link::kRigid;
    if (!object.modifier(LyN::Skeleton::kComponent, 0) && skeleton_) {
        for (const auto& objectModifier : object.modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(objectModifier.get());
                visual && visual->skinned()) {
                type = Link::kSkinned;
                break;
            }
    }

    if (type == Link::kSkinned) {
        skeleton_->bind(object);  // 0x638050

        // 0x63DB30(4): the link isn't made yet (0x6A06F0 below), so the volume stays the visual's
        // own (0x63EDD0 finds no bone); the flags its initialisation queued give it its bone's at
        // the flush (an OBJ_Duplicate copy's, obj::GameObject::kInitChanges)
        object.stateChange(LyN::Objects::GameObject::kChangeVolume);
    }

    // Its sectors stay its own: 0x6A0580 doesn't hand it its owner's (a shape's copy does, 0x6A0760
    // -> 0x63D960) and doesn't make it a shape object (+0x18 & 0x200), so it's placed by itself
    // like any object in the world (+0x18 & 0x400000, set when it entered it, 0x610030): at the
    // flush after each move (0x610AE0 -> 0x63E1E0, which skips only the objects out of the world
    // and the shape objects), by its own secto mask, where the table's vt+0x3C puts it at its bone
    // every frame (0x6A11A0). The zombies' heads and accessories (secto mask 0xFF) follow their
    // bones' sectors; a weapon's puppet (mask 0) stays in sector 0.
    const u32 serial = nextSerial_++;
    links_.push_back({serial, channel, Link::kNoId, Gear::Mat4::identity(), &object, type});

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
    for (Link& link : links_)
        if (link.serial == serial) {
            link.offset = offset;
            return;
        }
}

bool Modifier::linkExists(u32 serial) const {
    for (const Link& link : links_)
        if (link.serial == serial) return true;
    return false;
}

void Modifier::viewportVisibilitySet(u32 value, u32 mask) {
    // 0x69EE80
    for (const Link& link : links_)
        if (link.object) link.object->viewportVisibilitySet(value, mask);
}

void Modifier::applyChanged(bool, bool) {
    // vt+0x9C (0x69E880): shape links only; free links retain their own apply control.
    for (const Link& link : links_)
        if (!(link.type & Link::kNotShapeBit)) link.object->appliedUpdate();
}

void Modifier::renderChanged(bool) {
    // vt+0xA0 (0x69E920): vt+0x40(1), then each shape link's object's rendered bit again (0x632D10)
    stateChange(LyN::Objects::GameObject::kChangeRenderState);
    for (const Link& link : links_)
        if (!(link.type & Link::kNotShapeBit)) link.object->renderedUpdate();
}

void Modifier::teardown() {
    // 0x6A0AA0
    for (const Link& link : links_) {
        if (!link.object) continue;

        if (!(link.type & Link::kNotShapeBit)) {
            link.object->world().unload(*link.object);
        } else if (link.object->tableLink && link.object->tableLink->table == this) {
            link.object->tableLink.reset();
        }
    }

    links_.clear();
    nextSerial_ = 0;  // (+0x60 = 0)
}

void Modifier::linkForget(const LyN::Objects::GameObject& object) {
    // 0x632690's part: the object's link found (0x6A0C70: the first whose object it is, by serial)
    // and undone (0x6A09F0)
    for (const Link& link : links_)
        if (link.object == &object) {
            linkDestroy(link.serial);
            return;
        }
}

u32 Modifier::linkChannel(const LyN::Objects::GameObject& object) const {
    // 0x6A0BA0: in the map's order (by serial)
    for (const Link& link : links_)
        if (link.object == &object) return link.channel;
    return Shape::Entry::kNoChannel;
}

LyN::Objects::GameObject* Modifier::linkObject(u32 channel, u32 id) const {
    // 0x6A0D50: in the map's order (by serial)
    for (const Link& link : links_)
        if (link.channel == channel && link.id == id) return link.object;
    return nullptr;
}

void TBL_SetShape(MDF* table, i64 shape) {
    // 0x69EC70(shape + 1): 0 is none
    if (Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent))
        tableModifier->shapeSet(shape + 1 == 0 ? -1 : i32(shape));
}

i64 TBL_NumShapesGet(MDF* table) {
    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);

    return tableModifier ? i64(u16(tableModifier->shapeCount())) : 0;  // the .shp's u16
}

OBJ* TBL_ObjGetById(MDF* table, i64 channel, i64 id) {
    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);

    return tableModifier ? tableModifier->linkObject(u32(channel), u32(id)) : nullptr;
}

OBJ* TBL_DuplicateShapeObj(MDF* table, i64 channel, i64 id, Gear::Mat4* bind) {
    // 0x739D00
    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    LyN::Objects::GameObject* shape =
        tableModifier ? tableModifier->linkObject(u32(channel), u32(id)) : nullptr;  // 0x6A0D50

    if (!shape) return nullptr;

    LyN::Objects::GameObject* copy = shape->duplicate();  // 0x633320(1, 0, 1), 0x632560
    if (!copy) return nullptr;

    if (LyN::Skeleton::Modifier* skeleton = tableModifier->tableSkeleton()) {
        const int bone = skeleton->skeleton().find(u32(channel));  // 0x635660
        if (bone >= 0) {
            const Gear::Mat4& boneBind = skeleton->skeleton().bind()[size_t(bone)];
            if (bind) *bind = boneBind;  // 0x476350

            // 0x4B0A90 (the inverse, the .skn's own +0x38 made the same way), 0xB64820, 0x4E41F0
            const Gear::Mat4 placement = LyN::Math::mul(skeleton->skeleton().invBind()[size_t(bone)], copy->matrix);
            copy->matrixSetM44(&placement);  // 0x62F880(.., 1, 1)
        }
    }

    return copy;
}

i64 TBL_NumShapeObjsGet(MDF* table) {
    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);

    return tableModifier ? i64(tableModifier->shapeObjects().size()) : 0;
}

i64 TBL_ShapeObjsGet(MDF* table, OBJ** out, i64 count) {
    // the array zeroed, then filled up to `count`; how many were written
    for (i64 i = 0; i < count; i++) out[i] = nullptr;

    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);
    if (!tableModifier) return 0;

    i64 written = 0;
    for (LyN::Objects::GameObject* object : tableModifier->shapeObjects()) {
        if (written >= count) break;
        out[written++] = object;
    }

    return written;
}

i64 TBL_LinkCreate(MDF* table, i64 channel, OBJ* object) {
    Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);

    return tableModifier && object
               ? i64(tableModifier->linkCreate(u32(channel), *LyN::Objects::GameObject::from(object)))
               : -1;
}

void TBL_LinkDestroy(MDF* table, i64 link) {
    if (Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent))
        tableModifier->linkDestroy(u32(link));
}

i64 TBL_LinkExists(MDF* table, i64 link) {
    const Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent);

    return tableModifier && tableModifier->linkExists(u32(link)) ? 1 : 0;
}

void TBL_LinkOffsetSet(MDF* table, i64 link, const Gear::Mat4* offset) {
    if (Modifier* tableModifier = LyN::Objects::modifierOf<Modifier>(table, kComponent); tableModifier && offset)
        tableModifier->linkOffsetSet(u32(link), *offset);
}

int Group::find(u32 id) const {
    // 0x6A1130: the ids as u16
    for (size_t i = 0; i < objects.size(); i++)
        if (objects[i].id == u16(id)) return int(i);
    return -1;
}

Group parseGroup(const LyN::Resource::Resource& resource) {
    // 0x7A66B0: per reference (the header's count), the object and the reference's u16 at +8
    resource.expectTag(kGroupTag);
    Group group;
    for (const LyN::Resource::Ref& ref : resource.refs()) group.objects.push_back({ref.key, u16(ref.role)});

    return group;
}

ShapeTable parseShapeTable(const LyN::Resource::Resource& resource) {
    resource.expectTag(kShapeTableTag);
    ShapeTable table;
    table.version = resource.version();

    // 0x73BB40: u16 m_numShapes (below version 8 a 0xC0DE there is followed by a u16 version and
    // the count), u16 m_flags (bit 0 cleared), then the shapes (0x7A6A80). Only version 9 is
    // shipped (all 126 files); the older entry forms (a u32 type, a u16 id, a rotation and
    // translation instead of the matrix) aren't read.
    if (table.version < kShapeTableVersion)
        throw Gear::LoadError(Gear::format(".shp version %u isn't read", table.version));

    LyN::Resource::Reader reader(resource.data());
    table.shapes.resize(reader.readU16());
    table.flags = reader.readU16() & kShapeFlagsKept;

    for (Shape& shape : table.shapes) {
        // 0x7A6A80: a 0x40-byte name the loader skips, u32 m_numEntry, the entries (0x847030):
        // u32 m_channel, u32 m_id, the group object's id (4 bytes), 16 x f32 m_offset
        shape.name = reader.readFixedString(kShapeNameBytes);
        shape.entries.resize(reader.readU32());

        for (Shape::Entry& entry : shape.entries) {
            entry.channel = reader.readU32();
            entry.id = reader.readU32();
            entry.object = reader.readU32();

            f32 matrix[kMatrixFloats];
            for (f32& value : matrix) value = reader.readF32();
            for (int i = 0; i < kMatrixFloats; i++) entry.offset.m[i] = matrix[i];
        }
    }

    if (reader.remaining()) throw Gear::LoadError(Gear::format(".shp: %zu bytes left over", reader.remaining()));
    return table;
}

}  // namespace LyN::Tables
