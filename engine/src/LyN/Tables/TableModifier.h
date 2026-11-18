#pragma once

#include <memory>
#include <vector>
#include <string>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Objects/ObjectModifier.h"
#include "Abi/Handles.h"
#include "Resource/ResourceContainer.h"

// TableModifier (header): the table modifier (outfits for a character), its group and shapes files, and the TBL_*
// natives that act on it.
//   Group          a table's object group (.grp): the objects the shapes pick from, each with its id
//   Shape          a table's shapes (.shp): the outfits, each a list of group objects linked to bones
//   Modifier       the table modifier (component class 7, .tbl): sets a shape, links objects to bones, and keeps
//                  them at their bones each frame
//   TBL_*          the natives of the AI function table on table modifiers
// Was: modifier.h (Modifier), natives.h (the TBL_* natives), group.h (Group), shape.h (Shape, ShapeTable).
// Docs: docs/formats/visual.md, The first-person body (the .tbl, .grp and .shp).
// Group and the shapes come first in the header: the modifier holds them.

namespace LyN::Tables {

// A table's object group (.grp, tag GRP_, version 0; loader 0x7A66B0, through the .tbl's "group"
// reference): the objects a table's shapes pick from, each with the id the shapes name it by.
// Not the prefab groups (.igr, tag GRP: Objects/Object.h). The file has no data section: every
// reference is an object (loaded with zd_OBJ_LoadCallback 0x6E9740 into the group's array, +0x0 /
// +0x4), and the reference's role is its id (the u16 at +8, kept in the ids +0x14, count +0x18).
// Casual_First_H_M_Reg.grp: ids 0 to 5 the arms (ChGen_Cas_H_M_Reg_Arms00..05.obj), 10 to 13 the
// lower bodies (LoBody00..03). docs/formats/visual.md, The first-person body.
struct Group {
    struct Object {
        u32 key = 0;  // .obj
        u16 id = 0;   // the reference's role
    };

    std::vector<Object> objects;

    // The position of the object with this id, or -1 (0x6A1130).
    int find(u32 id) const;
};

Group parseGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

// A table's shapes (.shp, tag SHP_; loader 0x73BCA0 -> 0x73BB40, through the .tbl's "shape"
// reference): the outfits a character can wear. Each shape is a list of entries, each an object of
// the table's group (Tables/TableModifier.h) linked to a bone of its skeleton with an offset; setting a shape
// (TBL_SetShape) makes a copy of each entry's object, linked to its bone (Tables/TableModifier.h). The
// first-person survivor's Casual_First_H_M_Reg_Test.shp has 24 shapes of two entries each (the
// arms on Spine2, the lower body on Hips). docs/formats/visual.md, The first-person body.
struct Shape {
    struct Entry {
        // The channel of an entry that has no bone (0xFF), and the group object id of one that has no object (-1)
        static constexpr u32 kNoChannel = 0xFF;
        static constexpr u32 kNoObject = ~0u;

        u32 channel = kNoChannel;  // m_channel: the bone's name hash
        u32 id = 0;                // m_id: the link's id, which TBL_ObjGetById finds it by
        u32 object = kNoObject;    // the group object's id (-1: none)
        Gear::Mat4 offset;         // m_offset: the object's matrix in the bone's (rows X, Y, Z, T)
    };

    std::string name;  // char[0x40], skipped by the loader
    std::vector<Entry> entries;
};

struct ShapeTable {
    u32 version = 0;  // the file's (9 in every shipped one)
    u16 flags = 0;    // m_flags, bit 0 cleared
    std::vector<Shape> shapes;
};

ShapeTable parseShapeTable(const LyN::Resource::Resource& resource);  // throws core::LoadError

// The table modifier (component class 7, .tbl; constructor 0x69E3F0, vtable 0xC9A660, load
// 0x73B780): an object group (Tables/TableModifier.h), its shapes (Tables/TableModifier.h) and the object's skeleton.
// Setting a shape (TBL_SetShape, 0x69EC70) copies each of its entries' group objects into the
// world, binds them to the skeleton (their skinned visuals, K3D/Visual/VisualModifier.h) and links each to
// its entry's bone; before every frame renders the linked objects follow their bones (0x6A11A0).
// This is how a character wears an outfit: the first-person survivor's table links the arms to
// Spine2 and the lower body to Hips. docs/formats/visual.md, The first-person body.
constexpr u32 kComponent = 7;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Group> group, std::shared_ptr<const ShapeTable> shapes,
             u32 defaultShape, u32 defaultSkeleton);

    // Reads the .tbl (0x73B780: the modifier header, the "group" and "shape" references,
    // po_New->mu32_Default, po_New->mu32_DefaultSkl) with its group and shapes. Throws
    // core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 tblKey, u32 objectKey);

    // The .tbl's "group" reference (0x73B780, after the modifier header), 0 for none. Throws
    // core::LoadError.
    static u32 groupKey(const LyN::Resource::Resource& tbl);

    // vt+0x68 (0x6A0F60): the group, the shapes and the defaults; not the links.
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // vt+0x1C (0x69EAC0): the skeleton (its object's skeleton modifier with the ID
    // mu32_DefaultSkl, 0x6339A0), then the default shape (0x69EC70(mu32_Default): 1 is the first)
    // when there's a skeleton. [I] Which of the object's events calls vt+0x1C isn't traced; the
    // engine's init (the object's creation, OBJ::reinit).
    void init() override;

    // vt+0x38 (0x69E710): the shape links' objects that are active (+0x14 & 0x400) apply their
    // modifiers (0x63D530).
    void apply(f32 dt) override;

    // vt+0x3C (0x69E7C0): each link's object goes to its bone's world matrix times the link's
    // offset (0x6A11A0, set with 0x62F880: a matrix change for the flush); then the shape links'
    // objects' own vt+0x3C pass (0x63D8B0(1)) when they have +0x14 & 0x400008.
    void prepare() override;

    // vt+0x48 (0x69EBC0): handed on to the objects of the links with bit 2 (the shape links, and
    // the skinned ones TBL_LinkCreate makes) (0x63DAC0).
    void skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) override;

    // vt+0x40 (0x69EF20): with flag 0x100 (the owner placed in other sectors, 0x63E1E0's
    // 0x63DB30(0x101), or the end of a shape's set, 0x104) the shape links' objects (+0x4C bit 0
    // clear) with control bit 2 get the flags (0x63DB30); the objects TBL_LinkCreate linked don't
    // (they're placed by themselves, linkCreate). The shape objects keep the sectors their copy
    // took from the owner (0x63D960): nothing places them again. Then with flag 4 the box +0x68
    // (volume): in the owner's
    // space, around the shape objects' volumes (+0x64), each one's box through its matrix taken
    // into the owner's (its matrix times the owner's inverse, 0x4B0A90, 0x4B0EE0; the volume's
    // vt+0x38), none without one (a new box, 0xB6ECF0).
    void stateChange(u32 flags) override;

    // vt+0x4C (0x69EAA0): +0x68, which becomes the owner's volume (0x63DB30 flag 4), so it's
    // placed by its outfit's box (0x63E1E0)
    std::optional<LyN::K3D::ObjectVolume> volume() const override { return box_; }

    // vt+0x9C (0x69E880): recompute each shape link's effective apply bit (0x632BA0).
    void applyChanged(bool apply, bool force) override;

    // vt+0xA0 (0x69E920, its object's render bit changed: 0x630B40): vt+0x40(1), then each shape
    // link's object's rendered bit recomputed (0x632D10), which follows this table's owner's
    void renderChanged(bool render) override;

    // vt+0x5C (0x69EE80): each link's object (the map +0x40, every kind of link) gets the bits
    // (0x632B40), so a puppet's outfit and what's linked to it follow the puppet's viewports
    void viewportVisibilitySet(u32 value, u32 mask) override;

    // 0x6A0BA0: the bone hash of the first link whose object is `object` (+0x54), 0xFF for none
    u32 linkChannel(const LyN::Objects::GameObject& object) const override;

    // The deletion of a linked object (0x632690: its +0x58's table, 0x6A0C70 its serial, 0x6A09F0)
    void linkForget(const LyN::Objects::GameObject& object) override;

    // 0x6A0AA0 (vt+0x14, its object's deletion): each link undone: a shape's copy destroyed (the
    // DLL deletes it at once, 0x6311A0; here it goes in the same flush, wor::Objects::flush), any
    // other linked object let go (+0x58 freed, +0x18 & ~0x100: its tableLink)
    void teardown();
    LyN::Skeleton::Modifier* tableSkeleton() const override { return skeleton_; }  // +0x3C

    // Tools: each link's bone hash, id and object, in the map's order (the headless mode's survivor look)
    template <class Visitor>
    void linksVisit(Visitor&& visitor) const {
        for (const auto& link : links_) visitor(link.channel, link.id, *link.object);
    }

    // TBL_SetShape (0x73AD90 -> 0x69EC70(shape + 1)): the shape links undone (0x6A0460: their
    // objects destroyed) and the shape's made (-1: none). Only with a skeleton and a group.
    void shapeSet(i32 shape);

    // TBL_NumShapesGet (0x6A0DF0): the shapes' count.
    u32 shapeCount() const { return shapes_ ? u32(shapes_->shapes.size()) : 0; }
    i32 shape() const { return shape_; }  // +0x64, -1 none

    // TBL_ObjGetById (0x73AC20 -> 0x6A0D50): the object of the first link with that channel and
    // id, null for none.
    LyN::Objects::GameObject* linkObject(u32 channel, u32 id) const;

    // TBL_LinkCreate (0x73A010 -> 0x6A0580): `object` linked to the bone of `channel` (its index in the
    // skeleton, 0x635660) with the identity offset and no id (-1), its +0x18 | 0x100 and its +0x58
    // {the owner, the skeleton, this table}; a skinned link (3: the object has no skeleton,
    // 0x633A10(6, 0), and a visual, class 3, with a skin, 0x5255E0(2, 0)) binds it to the skeleton
    // (0x638050) and hands it 0x63DB30(4), else a rigid one (1); the link's serial (0x6A06F0).
    // Its sectors stay its own: it isn't a shape object (no +0x18 & 0x200, no owner's sectors,
    // 0x63D960), so the flush places it by itself after each move (0x63E1E0), at its bone.
    u32 linkCreate(u32 channel, LyN::Objects::GameObject& object);

    // TBL_LinkDestroy (0x6A09F0): the link of that serial undone (+0x58 freed, +0x18 & ~0x100); the
    // object isn't destroyed
    void linkDestroy(u32 serial);
    bool linkExists(u32 serial) const;

    // TBL_LinkOffsetSet (0x73A740): the link's offset from its bone (+0x14)
    void linkOffsetSet(u32 serial, const Gear::Mat4& offset);

    // 0x6A0E10 / 0x6A0EB0: the objects of the links that are a shape's (+0x58 bit 0 clear), in the
    // map's order
    std::vector<LyN::Objects::GameObject*> shapeObjects() const {
        std::vector<LyN::Objects::GameObject*> objects;
        for (const Link& link : links_)
            if (!(link.type & Link::kNotShapeBit)) objects.push_back(link.object);
        return objects;
    }

private:
    // 0x6A0760: a world copy of a group object, with its owner's dynamic state and sectors,
    // bound to the skeleton (0x638050).
    LyN::Objects::GameObject* objectCopy(LyN::Objects::GameObject& model);

    // A bone's world matrix: its owner matrix through the object's (0x6379F0).
    Gear::Mat4 boneWorld(int bone) const;

    std::shared_ptr<const Group> group_;           // +0x2C
    std::shared_ptr<const ShapeTable> shapes_;     // +0x30
    u32 defaultShape_ = 0;                         // +0x34 po_New->mu32_Default (0: none, else the shape + 1)
    u32 defaultSkeleton_ = 0;                      // +0x38 po_New->mu32_DefaultSkl (the skeleton modifier's ID)
    LyN::Skeleton::Modifier* skeleton_ = nullptr;  // +0x3C
    i32 shape_ = -1;                               // +0x64

    struct Link {  // +0x40, a map by serial (0x6A06F0)
        // The link types (+0x58): bit 0 is "not a shape's", bit 1 "handed the skinned placement" (skinPlace)
        static constexpr u32 kRigid = 1;
        static constexpr u32 kShape = 2;
        static constexpr u32 kSkinned = 3;
        static constexpr u32 kNotShapeBit = 1;
        static constexpr u32 kSkinPlaceBit = 2;

        // The id of a link TBL_LinkCreate makes (-1: none)
        static constexpr u32 kNoId = ~0u;

        u32 serial = 0;                              // +0x60 when it was made
        u32 channel = 0;                             // +0xC: the bone's hash
        u32 id = 0;                                  // +0x10
        Gear::Mat4 offset;                           // +0x14
        LyN::Objects::GameObject* object = nullptr;  // +0x54
        u32 type = 0;                                // +0x58: 1 rigid, 2 a shape's, 3 skinned (bit 0: not a shape's)
    };

    std::vector<Link> links_;
    u32 nextSerial_ = 0;                           // +0x60
    std::optional<LyN::K3D::ObjectVolume> box_;    // +0x68 (flag 4)
};

// The TBL_* natives of the AI function table (Abi/AiFunctionTable.h), on a table modifier
// (Tables/TableModifier.h). A handle that isn't a table does nothing (reads give 0 or null).
void TBL_SetShape(MDF* table, i64 shape);                // 0x73AD90 -> 0x69EC70(shape + 1)
i64 TBL_NumShapesGet(MDF* table);                        // 0x73AA40 -> 0x6A0DF0
OBJ* TBL_ObjGetById(MDF* table, i64 channel, i64 id);    // 0x73AC20 -> 0x6A0D50

// 2724 (0x739D00): a copy of the table's shape object of that bone and id (0x6A0D50; copied
// 0x633320(1, 0, 1) and initialised 0x632560); with the table's skeleton (+0x3C) knowing the bone
// (0x635660): `bind` = the bone's bind matrix in the object's space (the .skn's +0x18, 0x476350),
// and the copy's transform = its inverse (0x4B0A90) composed with the copy's own (0xB64820,
// 0x4E41F0: a × b, row vectors), set (0x62F880(.., 1, 1)); then the copy's +0x18 bits 0x30C000
// from the shape object's (0x63E710, [I] not mirrored: no reader here). Null without the object.
OBJ* TBL_DuplicateShapeObj(MDF* table, i64 channel, i64 id, Gear::Mat4* bind);
i64 TBL_NumShapeObjsGet(MDF* table);                                     // 2693, 0x73A8E0 -> 0x6A0E10
i64 TBL_ShapeObjsGet(MDF* table, OBJ** out, i64 count);                  // 2694, 0x73B0B0 -> 0x6A0EB0
i64 TBL_LinkCreate(MDF* table, i64 channel, OBJ* object);                // 2344, 0x73A010 -> 0x6A0580
void TBL_LinkDestroy(MDF* table, i64 link);                              // 2345, 0x73A1D0 -> 0x6A09F0
i64 TBL_LinkExists(MDF* table, i64 link);                                // 2703, 0x73A380
void TBL_LinkOffsetSet(MDF* table, i64 link, const Gear::Mat4* offset);  // 2346, 0x73A740

}  // namespace LyN::Tables
