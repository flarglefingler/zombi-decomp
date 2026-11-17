#pragma once

#include <array>
#include <memory>

#include "Actions/ActionSignals.h"
#include "Actions/Action.h"
#include "Actions/Tree/Tree.h"
#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"

// The component class number of the action kit modifier.
namespace LyN::Actions {

constexpr u32 kComponent = 15;

}  // namespace LyN::Actions

// Modifier keeps the object's skeleton modifier, which is only named here.
namespace LyN::Skeleton {
class Modifier;
}

namespace LyN::Actions {

// The action kit modifier (component class 15, .aci over the kit's .ack; loader 0x806590, object
// 0x1170 bytes, vtable 0xCA4758; docs/formats/animation.md 1.1 and 3.1): it plays the object's
// actions (+0x38, from its kit) through its action tree (+0xFF0) into its skeleton (+0xFEC) every
// frame, and its after-apply callbacks (0x2FFFF) are where the gamecode works on the fresh pose
// (the first-person puppet's Callback_Action_AfterApply, which runs its steering and IK). The
// gamecode drives the tree through the ACT_* natives (Actions/ActionNatives.h).
class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Kit> kit, u32 defaultSkeleton, u32 flags = 0);

    // A copy has the kit, not the tree.
    Modifier(const Modifier& other);

    // Reads the .aci and loads its kit (the actions and their track lists). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 aciKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    // The component's (re)init (vt+0x1C, 0x75B7C0): the kit's actions into its table (0x75B9C0),
    // its skeleton (the object's skeleton modifier of index mu32_DefaultSkl, when it has an Edge
    // skeleton, 0x75BC00), the tree cleared, its signal lists (+0x84) the component's (+0x10A4),
    // emptied. [I] Run when it enters the world, before the object's AI instances are initialised
    // (whose init builds the tree): the order of the two isn't traced.
    void enterWorld() override;

    // 0x805DE0, with TIME's dt: the tree's variables, its weights (the signals carry them),
    // goForward (which gathers the signals crossed), blend lists, and the animation job into the
    // skeleton.
    void apply(f32 dt) override;

    // vt+0x3C (0x806040): the render pass over the visible objects' modifiers drops the signals
    // that ended and zeroes the others' weights (0x7878D0). [I] The component's +0xFE8 part
    // (0x75B660 when it wasn't applied since) isn't mirrored.
    void prepare() override { signals_.prepare(); }

    // +0x10A4: the signals its anims crossed, which the ACT_CurSignal* natives read
    const CurSignals& signals() const { return signals_; }
    Tree& tree() { return tree_; }                       // +0xFF0
    const Kit* kit() const { return kit_.get(); }        // +0x2C
    const ActionTable& table() const { return table_; }  // +0x38, +0xFE0

    // ACT_KitMerge (0x8062D0): the source component's actions `from`..`to` (at most 999) into this
    // table: each slot (null ones included) unless flags 1 and the slot is set, or flags 2 and the
    // source's is empty. The source's kit is kept (the exe addrefs each action, DAT_00DB9258
    // vt+0x1C). [I] The bookkeeping of the replaced slots (+0xFD8, 0x857EC0, 0xB7DBF0) and the
    // listeners told of the change (+0xFF8's vt+4 with the visitor 0xCADE24) aren't mirrored: a
    // node keeps playing the action it has
    void merge(const Modifier& source, u32 flags, u32 from, u32 to);
    const LyN::Skeleton::Modifier* skeletonModifier() const { return skeleton_; }  // +0xFEC
    Node* currentNode = nullptr;  // +0x10B4: ACT_CurActionNodeSet's node

private:
    void tableFromKit();  // 0x75B9C0: the kit's actions into the table, the default transition none

    std::shared_ptr<const Kit> kit_;  // +0x2C
    u32 defaultSkeleton_ = 0;         // +0x34, mu32_DefaultSkl
    u32 flags_ = 0;                   // +0xC: the header's mu32_Flags (0x20000 the tree's own action node)
    ActionTable table_;
    bool tableBuilt_ = false;                         // enterWorld ran (0x75B9C0 filled the table from the kit)
    std::vector<std::shared_ptr<const Kit>> merged_;  // the kits whose actions merge() put in
    LyN::Skeleton::Modifier* skeleton_ = nullptr;     // +0xFEC
    CurSignals signals_;  // +0x10A4 (before the tree, whose anims cut theirs as they go)
    Tree tree_;

    // apply()'s job result (edge::Matrix is 16 floats), kept between frames: no allocation a frame
    std::vector<std::array<f32, 16>> jobLocals_, jobOwners_;
    std::vector<Gear::Mat4> poseLocals_, poseOwners_;
};

}  // namespace LyN::Actions
