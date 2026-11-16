// The visual modifier's render instance and its material animation instances (vi +0xD4; k3d/
// material_anim/material_anim.h): MATANIM_CreateInstanceAnim's 0x4D0B30, MATANIM_CustomBitsGet's 0x4D2610,
// VIS_MaterialGet, and the instances' update by the render collection (0x529FF0 -> 0x52A470).
// docs/formats/material.md, Material animation instances.
#include <algorithm>

#include "Gear/Core/InlineVec.h"
#include "K3D/MaterialAnimation/material_anim_commands.h"
#include "K3D/Visual/visual_modifier.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

namespace LyN::K3D {

Assets* VisualModifier::assets() const {
    const LyN::Objects::GameObject* o = owner();
    return o ? &o->world().assets() : nullptr;
}

const std::vector<u32>* VisualModifier::materialList() const {
    // 0x7DB960: vi +0x94 (the .vii's own list), else the visual's (+0x98 -> +0x14)
    Assets* a = assets();
    const u32 key = vi_->materialListKey ? vi_->materialListKey : visualMaterialKey_;
    auto list = a && key ? a->materialList(key) : nullptr;

    return list.get();  // (the cache keeps it)
}

MatAnimInstance* VisualModifier::matAnimFind(u32 sub) const {
    // 0x4EB170: the first pair with that entry
    for (const auto& [inst, s] : matAnims_)
        if (s == sub) return inst.get();
    return nullptr;
}

MatAnimInstance* VisualModifier::matAnimCreate(u32 sub) { return matAnimCreateSpec(sub, 0); }

MatAnimInstance* VisualModifier::matAnimCreateSpec(u32 sub, u32 materialKey) {
    // 0x4D0B30 / 0x4D0C90: the specified material substitutes the .mat entry's .mta.
    const std::vector<u32>* mat = materialList();
    if (!mat || mat->empty()) return nullptr;

    // An element of the geometry (vt+0x24 of +0x98) whose entry, clamped to the .mat's last, is `sub`
    const u32 last = u32(mat->size() - 1);
    const bool used = std::any_of(elementMaterials_.begin(), elementMaterials_.end(),
                                  [&](u16 id) { return std::min<u32>(id, last) == sub; });

    if (!used) return nullptr;

    // The one registered already (0x4EB170, once the container +0xD4 exists)
    if (MatAnimInstance* inst = matAnimFind(sub)) return inst;
    commands_ = &owner()->world().matAnimCommands();
    auto inst = MatAnimInstance::create(*mat, sub, *assets(), commands_, materialKey);  // 0x4EB000 / 0x4EB080
    if (!inst) return nullptr;
    inst->renderInstanceSet(this);  // +0x10
    made_.push_back(inst);

    // The render list's command 1 (0x200C01, 0x4D1180): the pair appended to the container (0x4EAFC0)
    // and the render instance's flag 0x80000000 (+0x10), which makes its parts look for one (0x4EAAA0)
    commands_->post(this, [this, inst, sub] { matAnims_.emplace_back(inst, sub); });
    return inst.get();
}

i32 VisualModifier::matAnimCustomBits(u32 sub, i64 level) const {
    // 0x4D2610 on the render instance's .mat
    const std::vector<u32>* mat = materialList();
    return mat ? LyN::K3D::matAnimCustomBits(*mat, sub, level, *assets()) : 0;
}

void VisualModifier::renderUpdate(f32 dt) {
    // 0x52A470, for a registered item: per part, its entry (clamped to the .mat's last) through
    // 0x4EAAA0, the instance's layers' update (0x499E80); each layer runs once a frame (SplashRabbids'
    // +0x5C), so an instance two parts share updates once
    if (matAnims_.empty() || !itemShown()) return;
    const std::vector<u32>* mat = materialList();
    if (!mat || mat->empty()) return;
    const u32 last = u32(mat->size() - 1);
    Gear::InlineVec<const MatAnimInstance*, 16> done;  // on the stack: a visual has a few instances
    for (u16 id : elementMaterials_) {
        MatAnimInstance* inst = matAnimFind(std::min<u32>(id, last));
        if (!inst || std::find(done.begin(), done.end(), inst) != done.end()) continue;
        inst->update(dt);
        done.push_back(inst);
    }
}

}  // namespace LyN::K3D
