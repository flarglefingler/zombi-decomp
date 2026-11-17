#pragma once

#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Objects/ObjectModifier.h"
#include "Tables/group.h"
#include "Tables/shape.h"

// The table modifier (component class 7, .tbl; constructor 0x69E3F0, vtable 0xC9A660, load
// 0x73B780): an object group (Tables/group.h), its shapes (Tables/shape.h) and the object's skeleton.
// Setting a shape (TBL_SetShape, 0x69EC70) copies each of its entries' group objects into the
// world, binds them to the skeleton (their skinned visuals, K3D/Visual/VisualModifier.h) and links each to
// its entry's bone; before every frame renders the linked objects follow their bones (0x6A11A0).
// This is how a character wears an outfit: the first-person survivor's table links the arms to
// Spine2 and the lower body to Hips. docs/formats/visual.md, The first-person body.
namespace LyN::Tables {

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
    template <class F>
    void linksVisit(F&& f) const {
        for (const auto& l : links_) f(l.channel, l.id, *l.object);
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

    // TBL_LinkCreate (0x73A010 -> 0x6A0580): `o` linked to the bone of `channel` (its index in the
    // skeleton, 0x635660) with the identity offset and no id (-1), its +0x18 | 0x100 and its +0x58
    // {the owner, the skeleton, this table}; a skinned link (3: the object has no skeleton,
    // 0x633A10(6, 0), and a visual, class 3, with a skin, 0x5255E0(2, 0)) binds it to the skeleton
    // (0x638050) and hands it 0x63DB30(4), else a rigid one (1); the link's serial (0x6A06F0).
    // Its sectors stay its own: it isn't a shape object (no +0x18 & 0x200, no owner's sectors,
    // 0x63D960), so the flush places it by itself after each move (0x63E1E0), at its bone.
    u32 linkCreate(u32 channel, LyN::Objects::GameObject& o);

    // TBL_LinkDestroy (0x6A09F0): the link of that serial undone (+0x58 freed, +0x18 & ~0x100); the
    // object isn't destroyed
    void linkDestroy(u32 serial);
    bool linkExists(u32 serial) const;

    // TBL_LinkOffsetSet (0x73A740): the link's offset from its bone (+0x14)
    void linkOffsetSet(u32 serial, const Gear::Mat4& offset);

    // 0x6A0E10 / 0x6A0EB0: the objects of the links that are a shape's (+0x58 bit 0 clear), in the
    // map's order
    std::vector<LyN::Objects::GameObject*> shapeObjects() const {
        std::vector<LyN::Objects::GameObject*> v;
        for (const Link& l : links_)
            if (!(l.type & 1)) v.push_back(l.object);
        return v;
    }

private:
    // 0x6A0760: a world copy of a group object, with its owner's dynamic state and sectors,
    // bound to the skeleton (0x638050).
    LyN::Objects::GameObject* objectCopy(LyN::Objects::GameObject& model);

    // A bone's world matrix: its owner matrix through the object's (0x6379F0).
    Gear::Mat4 boneWorld(int bone) const;

    std::shared_ptr<const Group> group_;        // +0x2C
    std::shared_ptr<const ShapeTable> shapes_;  // +0x30
    u32 defaultShape_ = 0;                      // +0x34 po_New->mu32_Default (0: none, else the shape + 1)
    u32 defaultSkeleton_ = 0;                   // +0x38 po_New->mu32_DefaultSkl (the skeleton modifier's ID)
    LyN::Skeleton::Modifier* skeleton_ = nullptr;         // +0x3C
    i32 shape_ = -1;                            // +0x64
    struct Link {                               // +0x40, a map by serial (0x6A06F0)
        u32 serial = 0;                         // +0x60 when it was made
        u32 channel = 0;                        // +0xC: the bone's hash
        u32 id = 0;                             // +0x10
        Gear::Mat4 offset;                      // +0x14
        LyN::Objects::GameObject* object = nullptr;      // +0x54
        u32 type = 0;                           // +0x58: 1 rigid, 2 a shape's, 3 skinned (bit 0: not a shape's)
    };

    std::vector<Link> links_;
    u32 nextSerial_ = 0;                        // +0x60
    std::optional<LyN::K3D::ObjectVolume> box_;      // +0x68 (flag 4)
};

}  // namespace LyN::Tables
