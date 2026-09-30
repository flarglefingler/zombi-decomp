#pragma once

#include <memory>
#include <vector>

#include "abi/handles.h"
#include "core/math.h"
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
    void zd_MatrixGetM44(core::Mat4* out) const override { *out = matrix; }
    void zd_MatrixSetM44(const core::Mat4* m) override { matrix = *m; }
    zd_OBJ* zd_Duplicate(bool flag) override;
    void zd_MdfCopy(zd_OBJ* from, i32 type, i32 id, i32 at) override;
    void zd_Reinit() override;

    u32 key() const { return key_; }  // the .obj it was loaded from (its model's, for a copy)
    bool inWorld() const { return inWorld_; }
    wor::Objects& world() const { return world_; }

    core::Mat4 matrix;  // the world matrix (the transform block at +0x74)
    u8 applyRank = 0;   // mu8_ApplyPrio (+0x24): the object pass runs the objects in its order

    const std::vector<std::unique_ptr<Modifier>>& modifiers() const { return modifiers_; }
    // The index-th modifier of that class in the list, null if none (OBJ_MDFGet, 0x633A10).
    Modifier* modifier(u32 type, size_t index) const;
    // The modifier of that class with that ID, null if none (0x633930).
    Modifier* modifierById(u32 type, i32 id) const;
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
