#pragma once

#include <memory>
#include <vector>

#include "abi/handles.h"
#include "core/math.h"
#include "k3d/visibility.h"
#include "obj/modifier.h"

namespace wor {
class Objects;
}

// A game object at run time (the exe's object, 0x98 bytes, vtable 0xC94070): its world matrix,
// its apply rank and its modifiers. Loaded from an .obj (obj/object.h) by the world
// (wor/objects.h), either as a model, which the object pass doesn't run (a template the gamecode
// copies: PC_Actor.obj, the survivor), or into the world. The gamecode reaches it through the
// table's OBJ_* natives (obj/natives.h) and the methods of zd_OBJ (abi/handles.h).
namespace obj {

class GameObject final : public zd_OBJ {
public:
    GameObject(wor::Objects& world, u32 key, bool inWorld) : world_(world), key_(key), inWorld_(inWorld) {}
    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;

    // --- zd_OBJ ---
    core::Vec3 zd_PosGet() const override { return {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)}; }
    // (zd_OBJ_SetPosition's flags 1, 1: the change noted as a matrix change, as zd_MatrixSetM44)
    void zd_PosSet(const core::Vec3* position) override;
    void zd_SightBankingSet(const core::Vec3* sight, const core::Vec3* banking) override;
    void zd_MatrixGetM44(core::Mat4* out) const override { *out = matrix; }
    // 0x710F00 -> 0x62F880: the matrix, and the change noted for the flush (0x62F3F0: pending
    // flag 2), which hands it to the modifiers before the frame renders (wor::Objects::flush).
    void zd_MatrixSetM44(const core::Mat4* m) override;
    void zd_ControlRenderSet(bool render) override;
    zd_OBJ* zd_Duplicate(bool flag) override;
    void zd_MdfCopy(zd_OBJ* from, i32 type, i32 id, i32 at) override;
    void zd_Reinit() override;

    u32 key() const { return key_; }  // the .obj it was loaded from (its model's, for a copy)
    bool inWorld() const { return inWorld_; }
    wor::Objects& world() const { return world_; }

    core::Mat4 matrix;  // the world matrix (the transform block at +0x74)
    u8 applyRank = 0;   // mu8_ApplyPrio (+0x24): the object pass runs the objects in its order
    u32 customBits = 0; // +0x20: the custom bits (OBJ_CustomBitsGet), mu32_CustomBitsInit at the init (0x632250)
    u8 dynamicState = 0;  // mu8_DynamicState (+0x4D): its visuals take SH from 3 on (0x63F550, flag 8)

    // Where it's placed among the sectors (0x63E1E0, from the file's mu8_SectoMask and exception
    // table): its lights are items of these sectors (k3d/visibility.h).
    u8 sectoMask = 0;
    std::vector<u16> sectoExceptions;
    k3d::SectorList sectors;

    // The render state. Run-time control flags (+0x14): 0x20 asked to render (the file's control
    // flag 0x10 at load, 0x6322AC; vt+0x74), 0x40 renders (0x632D10: asked, and its fathers render;
    // the objects here have none). Run-time flags (+0x18), set by 0x63DB30: 0x1000 its lights
    // show, 0x800 its visuals.
    static constexpr u32 kControlRender = 0x20, kControlRendered = 0x40;
    // 0x8 asked to apply (the file's 0x4 at load; OBJ_ControlApplySet), 0x400 applies (what the
    // object pass and a table's apply test, 0x63D530)
    static constexpr u32 kControlApply = 0x8, kControlApplied = 0x400;
    static constexpr u32 kFlagLights = 0x1000, kFlagVisuals = 0x800;
    u32 control = 0;
    u32 flags = 0;
    // OBJ_ControlApplySet (0x6CD450): control bit 0x8 set or cleared, then 0x632BA0 when it
    // changed. [I] 0x632BA0 isn't traced: 0x400 follows 0x8 (these objects have no fathers).
    void zd_ControlApplySet(bool apply);
    // A table's shape object (tbl/modifier.h, 0x6A0760 sets +0x18 | 0x300): its table applies it
    // (0x69E710), not the object pass. [I] What 0x300 does in the exe isn't traced.
    bool zd_appliedByOwner = false;
    // ... and isn't placed in the sectors (+0x18 & 0x200, 0x63E1E0): it has its owner's.
    bool zd_ownerSectors = false;
    // Destroyed (0x632A60: +0x18 | 2), waiting for the world to drop it (wor::Objects::destroy).
    bool destroyed = false;
    // 0x63DB30: with change flag 1, its lights and visuals bits from the render state; then every
    // modifier gets the flags (vt+0x40).
    void stateChange(u32 changes);
    // Change flags waiting for the flush (+0x6C, 0x62F3F0 / 0x610AE0); the world queues the object.
    u32 pendingChanges = 0;

    const std::vector<std::unique_ptr<Modifier>>& modifiers() const { return modifiers_; }
    // The index-th modifier of that class in the list, null if none (OBJ_MDFGet, 0x633A10).
    Modifier* modifier(u32 type, size_t index) const;
    // The modifier of that class with that ID, null if none (0x633930).
    Modifier* modifierById(u32 type, i32 id) const;
    // How many modifiers of that class it has.
    size_t modifierCount(u32 type) const;
    // Adds a modifier at the end (loading) or at `at` (clamped to the list's end).
    void modifierAdd(std::unique_ptr<Modifier> m) { modifierInsert(modifiers_.size(), std::move(m)); }
    void modifierInsert(size_t at, std::unique_ptr<Modifier> m);

    // The object's apply in the object pass (0x63D530): each modifier in list order, then its
    // after-apply callbacks (0x2FFFF, 0x63E7F0).
    void apply(f32 dt);
    // An object copied from this one into the world (OBJ_Duplicate): the matrix, the rank and a
    // copy of each modifier; its AI instances are created and initialised.
    GameObject* duplicate();

    static GameObject* from(zd_OBJ* o) { return static_cast<GameObject*>(o); }

private:
    wor::Objects& world_;
    u32 key_ = 0;
    bool inWorld_ = false;
    std::vector<std::unique_ptr<Modifier>> modifiers_;
};

}  // namespace obj
