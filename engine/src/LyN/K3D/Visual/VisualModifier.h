#pragma once

#include <array>
#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/Scene.h"
#include "Objects/ObjectModifier.h"
#include "Abi/Handles.h"

// The visual modifier of a run-time object, and the VIS_* natives of the AI function table that act on it:
//   VisualModifier   component class 3 (.vii): the object's visual instance, its registration with the visibility
//                    manager, its skin binding to a skeleton, its draw mask, instance colour and extra parameters,
//                    and the material animation instances of its render instance (vi +0xD4)
//   VIS_*, MAT_SubCountGet, visScrRegister   the natives that read and set those (1692, 1693, 1758, 649, ...)
// Was: visual_modifier.h / visual_modifier.cpp, visual_modifier_mat_anim.cpp (no header), natives.h / natives.cpp
// (the VIS_* natives). Specified in docs/formats/visual.md (Skinned meshes), docs/formats/material.md (Material
// animation instances) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

class VisualModifier;

}  // namespace LyN::K3D

// The registry the visual component's stack wrappers are added to (Script/Registry.h)
namespace LyN::Script {
class Registry;
}  // namespace LyN::Script

namespace LyN::K3D {

// The visual modifier (component class 3, .vii; constructor 0x756120, vtable 0xCA4150) of a
// run-time object (World/Objects.h): its visual instance (+0x2C, 0x4D0790), which it registers with
// the visibility manager while its object shows its visuals (0x63F550), and, for a skinned mesh, the
// instance's skin binding (vi +0xB0, a 0x60-byte object, 0x4D3200), which a skeleton fills
// (Skeleton/SkeletonModifier.h): which of the skeleton's bones each of the skin's bones is (0x52C8A0), the
// skeleton's object's matrix and Hips position, and the skeleton's matrices. The renderer draws the
// registered items (k3d::VisualItem). The level's own visuals are still the scene's (K3D/Scene.h).
// docs/formats/visual.md, Skinned meshes.
constexpr u32 kComponentVisual = 3;

class VisualModifier final : public LyN::Objects::Modifier {
public:
    // The bits of the changes stateChange (vt+0x40) is called with
    static constexpr u32 kChangeRegistration = 1;  // registered in the object's sectors, or taken out
    static constexpr u32 kChangeMatrix = 2;        // the object's matrix (0x4C2B90)
    static constexpr u32 kChangeVolume = 4;        // the instance's volume (+0x60)
    static constexpr u32 kChangeDynamicState = 8;  // the object's dynamic state (+0x4D)

    // skin: the skin of its visual's mesh (the first level of a .lod), null when it isn't skinned;
    // volume: its visual's bounding volume (+0x10; a .lod's is its first level's, 0x4DBA70).
    VisualModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const VisualInstance> vi,
                   std::shared_ptr<const Skin> skin, const RenderMesh::Volume& volume);
    ~VisualModifier() override;

    // Reads the .vii (zd_VIS_LoadCallback 0x7DCEB0) and its visual's skin, elements' materials and
    // .mat. Throws core::LoadError.
    static std::unique_ptr<VisualModifier> load(const LyN::BigFile::Library& library, u32 viiKey, u32 objectKey);

    // A copy has the visual instance, not the registration or the binding.
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // vt+0x40 (0x7DDEE0 -> 0x63F550 for a visual item, +0x71 == 0): flag 8 the dynamic state
    // (the object's +0x4D: 1 to 4 kept, else 0), flag 4 the instance's volume (+0x60: its
    // visual's own, vt+0x20 0x4D1D50; then, when a table links the object, +0x18 & 0x100, that
    // box in the bone's space, 0x63EDD0), flag 2 the object's matrix (0x4C2B90), flag 1
    // registered in the object's sectors while the object shows its visuals (+0x18 & 0x800) and
    // the modifier is active ((+0xC & 0x1008) == 8: 0x7DDEE0 sets 0x1000 when the instance has no
    // visual or no bounding volume), or taken out.
    void stateChange(u32 changes) override;

    // vt+0x4C (0x7DDE10): the instance's volume (+0x60), as its last flag 4 left it; none without
    // a visual or a stored volume (0x7DDEE0's flag 0x1000)
    std::optional<ObjectVolume> volume() const override;

    // vt+0x44 (0x7DDE40): with a skin of version 9 or more (flag 0x10000000 clear), the instance's
    // binding (0x4D3200, once: a second skeleton doesn't replace it): the skeleton's bone count, the
    // map of the skin's bones to its bones (0x52C8A0), the matrix +0x00 identity (0x4791A0), the
    // position +0x40 zero, the matrix buffers +0x58 / +0x5C (here the skeleton).
    void skinBind(LyN::Skeleton::Modifier& skeleton) override;

    // vt+0x48 (0x7DDEB0 -> 0x4D31B0): with a binding, its matrix (+0x00, the skeleton's object's,
    // which the skinned draw takes instead of the instance's, 0x51A490), its position (+0x40) and
    // the skeleton's buffer (+0x58).
    void skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) override;

    // vt+0xA0 (0x6375C0, MDF_ControlRenderSet's change while the object renders): vt+0x40(1), the
    // item registered again or taken out by the render flag.
    void renderChanged(bool) override { stateChange(kChangeRegistration); }

    // [I] A level object's visual (wor::Objects::loadLevel): its instance is the scene's static draw
    // (K3D/Scene.h), which follows the object (k3d::ObjectPlacement, Renderer::setObjectPlacements),
    // so its item isn't handed to the renderer; its render flag starts as its header's bit 2
    // (0x63EBC0, as every object's visual, the constructor), which the scene's draws follow
    // (scene.cpp: not rendered at start, not drawn).
    void sceneDrawnSet();
    bool sceneDrawn() const { return sceneDrawn_; }

    // [I] A level visual with a material animation instance registered (MATANIM_CreateInstanceAnim:
    // a pickup's highlight) draws the instance's layers as the run-time items do, in place of its
    // scene draw (wor::Objects::visualItems, placements): the scene's static draws have no instance
    // or a skinned one whose object's skeleton is posed (skinPosedSet, wor::Objects::
    // renderUpdate: by the gamecode, the hung zombie's rope, or by its MOTION bodies), drawn with
    // that pose
    bool drawnAsItem() const { return !sceneDrawn_ || !matAnims_.empty() || skinPosed_; }
    bool skinPosed() const { return skinPosed_; }
    void skinPosedSet() { skinPosed_ = true; }

    // Shown as an item: registered, or a level visual drawn as one (its object's changes aren't
    // flushed, so it never registers) while the scene's rule shows it (its render flag and its
    // object's control 0x20, as wor::Objects::placements)
    bool itemShown() const;

    const VisualInstance& visualInstance() const { return *vi_; }

    // The instance's draw mask at run time (vi +0x18; the depth range reads +0xA0's copy):
    // VIS_DrawMaskSet (0x7DA740 -> 0x4C2E50) sets and clears bits; it starts as the file's.
    u32 drawMask() const { return drawMask_; }
    void drawMaskSet(u32 set, u32 clear) { drawMask_ = (drawMask_ | set) & ~clear; }

    // vt+0x5C (0x756450): render command 0x45 (0x4C2F50 -> 0x4C2C00): the instance's +0x1C bits
    // under the mask replaced by the value's (~mask & old | value)
    void viewportVisibilitySet(u32 value, u32 mask) override {
        viewportVisibility_ = (viewportVisibility_ & ~mask) | value;
    }

    u32 viewportVisibility() const { return viewportVisibility_; }
    bool registered() const { return registered_; }

    // A skinned visual (its mesh has a skin: [I] what 0x5255E0(2, 0) tests, which TBL_LinkCreate asks)
    bool skinned() const { return skin_ != nullptr; }

    // The registered item as the renderer takes it, with this frame's palette (0x5199A0) from the
    // skeleton's matrices as they are now, and its material animation instances.
    VisualItem item() const;

    // [I] T360: the render instance's SH block as 0x5AE200 leaves a rebuilt one (zeros, no hit): the
    // arms' at the start of a locked cinematic (docs/deviations.md)
    void shBlockReset() { *shData_ = VisualShData{}; }

    // item() into `out`, whatever it held: the same fields, its palette and material animation vectors reused
    // instead of allocated again (the world's per-frame list keeps its items, World/Objects.h)
    void itemInto(VisualItem& out) const;

    // What a Projector layer's projections follow (K3D/MaterialAnimation/MaterialAnimationProjector.h: 0x4FD980, 0x4FE8D0):
    // the render instance's matrix (vi +0x20), and, with a skin binding (vi +0xB0), its buffer's
    // (+0x58: the skeleton's owner matrices) bone `rank` and its matrix (+0x00, the skeleton's
    // object's). False without a binding; [I] a rank past the skeleton's bones (the exe reads past
    // the buffer) answers the identity.
    const Gear::Mat4& matrix() const { return matrix_; }
    bool bindingBone(i32 rank, Gear::Mat4& bone, Gear::Mat4& matrix) const;

    // Tools: the skeleton its skin binding draws with (+0xB0's +0x58), null without a binding
    const LyN::Skeleton::Modifier* skinSkeleton() const { return binding_ ? binding_->skeleton : nullptr; }

    // Material animations (K3D/MaterialAnimation/MaterialAnimation.h; K3D/Visual/VisualModifier.cpp). The instances live
    // with the render instance (vi +0xD4, 0x4EAD20: (instance, .mat entry) pairs in the order they were
    // registered); the run-time materials and the render list are its object's world's (wor::Objects).
    // The .mat its parts' materials come from: the .vii's (vi +0x94), else its visual's (+0x98's +0x14);
    // VIS_MaterialGet (0x7DB960). Null without one.
    const std::vector<u32>* materialList() const;

    // MATANIM_CreateInstanceAnim (0x4D0B30): when an element of the visual takes entry `sub`, the
    // instance registered for it, else a new one (0x4EB000) whose registration goes through the render
    // list (command 1, 0x4D1180), so until the next render a second call makes another. Null without.
    MatAnimInstance* matAnimCreate(u32 sub);
    MatAnimInstance* matAnimCreateSpec(u32 sub, u32 materialKey);
    void instanceColorSet(u32 rgba) { instanceColor_ = rgba; }
    void instanceExtraSet(f32 x, f32 y, f32 z) { extra_ = {x, y, z}; }

    // MATANIM_CustomBitsGet (0x4D2610): the group of level `level` of entry `sub`'s instance-to-be
    i32 matAnimCustomBits(u32 sub, i64 level) const;

    // The render collection's part (0x529FF0 -> 0x52A470): the update of each element's instance (the
    // first registered for its entry, 0x4EAAA0), once a frame. [I] Every registered item's, where the
    // render updates those its views collect (docs/deviations.md).
    void renderUpdate(f32 dt) override;

private:
    // 0x63EDD0: for a skinned visual (its visual's first level has a Skin, 0x5255E0 type 2) of an
    // object without a skeleton of its own (no applied SKL modifier, 0x6338D0(6)) that a table
    // links (+0x58: the table's owner, whose first applied TBL modifier, 0x6338D0(7), links it on a
    // bone, 0x6A0BA0, of its skeleton, +0x3C, 0x635660), the volume's box (vt+0x30: a sphere's is
    // its centre and radius) moved into the bone's space by the bone's inverse bind pose (skn
    // +0x38): its eight corners through it (0x48D030), their bounds the new box (0xB6FBC0). The
    // skinned mesh's box is in its skeleton's object's space; the object sits at the bone (the
    // table's link, 0x6A11A0), so through the object's matrix the box lands on the mesh in its
    // bind pose, following the bone.
    void boneVolume();

    // The instance's defaults before a file or a script sets them
    static constexpr u32 kAllViewports = 0xFFFF;          // vi +0x1C: every viewport draws it
    static constexpr u32 kWhiteInstanceColor = 0xFFFFFFFF;  // the instance colour (RGBA bytes): white, opaque
    static constexpr size_t kExtraCount = 3;              // the instance's extra parameters (vi +0xD8: x, y, z)

    std::shared_ptr<const VisualInstance> vi_;
    std::shared_ptr<const Skin> skin_;
    RenderMesh::Volume storedVolume_;  // the visual's +0x10
    RenderMesh::Volume volume_;        // vi +0x60
    u32 volumeBone_ = 0;               // the bone it was moved into (0: none)
    Gear::Mat4 matrix_;                // vi +0x20 (flag 2)
    u8 dynamicState_ = 0;              // vi +0x70 (flag 8)
    std::shared_ptr<VisualShData> shData_ = std::make_shared<VisualShData>();  // 0x5ADC90 -> 0x5AE200
    u32 drawMask_ = 0;                 // vi +0x18
    u32 viewportVisibility_ = kAllViewports;  // vi +0x1C (the file's +0x88)
    bool registered_ = false;          // registered with the visibility manager
    bool sceneDrawn_ = false;          // a level object's: the scene draws it (sceneDrawnSet)
    bool skinPosed_ = false;           // a level visual drawn as an item with its skeleton's pose
    SectorList sectors_;               // the sectors it's registered in
    struct Binding {                   // vi +0xB0
        std::vector<u8> map;           // +0x54: per skin bone, the skeleton bone's index - 1
        Gear::Mat4 matrix;             // +0x00
        Gear::Vec3 position;           // +0x40
        LyN::Skeleton::Modifier* skeleton = nullptr;  // +0x58 (its matrix buffer), +0x5C (its inverse bind poses)
    };

    std::unique_ptr<Binding> binding_;

    // The visual's elements' .mat entries (element +4) and its .mat (the first level of a .lod)
    std::vector<u16> elementMaterials_;
    u32 visualMaterialKey_ = 0;
    u32 instanceColor_ = kWhiteInstanceColor;
    std::array<f32, kExtraCount> extra_{};

    // vi +0xD4
    std::vector<std::pair<std::shared_ptr<MatAnimInstance>, u32>> matAnims_;

    // Every instance it made, registered or not: their +0x10 is cleared when it goes, so a message
    // still in the render list doesn't reach a render instance that's gone
    std::vector<std::weak_ptr<MatAnimInstance>> made_;
    MatAnimCommands* commands_ = nullptr;  // the world's render list, once an instance was made
    Assets* assets() const;                   // the world's run-time assets (null without an owner)
    MatAnimInstance* matAnimFind(u32 sub) const;  // 0x4EB170: the first registered for the entry
};

// The VIS_* natives of the AI function table (Abi/AiFunctionTable.h), on a visual modifier
// (K3D/Visual/VisualModifier.h). A handle that isn't a visual modifier does nothing.

// 1692 (0x7DA590): the instance's draw mask (vi +0x18); 0 for a handle that isn't a visual modifier
u32 VIS_DrawMaskGet(MDF* visual);

// 1693 (0x7DA740 -> 0x4C2E50): the instance's draw mask (vi +0x18) |= set, &= ~clear
void VIS_DrawMaskSet(MDF* visual, i64 set, i64 clear);
void VIS_InstanceColorSet(MDF* visual, u32 rgba);
void VIS_InstanceExtraSet(MDF* visual, f32 x, f32 y, f32 z);

// 1758 (0x7DB960): the .mat its parts' materials come from: the .vii's own (vi +0x94), else its
// visual's (+0x98's +0x14); null without one
MAT* VIS_MaterialGet(MDF* visual);

// 649 (0x7D7620): how many entries the .mat has (its +0xA)
i64 MAT_SubCountGet(MAT* mat);

// VIS_MaterialGet and VIS_InstanceColorSet's stack wrappers, which the visual component's
// interface 3 registers for the scripts (0x7D7630: 0x000D0003, 0x00290003)
void visScrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::K3D
