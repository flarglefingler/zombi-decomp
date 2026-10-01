#include "k3d/visual_modifier.h"

#include <utility>

#include "core/log.h"
#include "obj/game_object.h"
#include "skl/modifier.h"

namespace k3d {

VisualModifier::VisualModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const VisualInstance> vi, std::shared_ptr<const Skin> skin)
    : obj::Modifier(kComponentVisual, fileKey, objectKey), vi_(std::move(vi)), skin_(std::move(skin)) {
    drawMask_ = vi_ ? vi_->drawMask : 0;
}

std::unique_ptr<VisualModifier> VisualModifier::load(const big::Library& library, u32 viiKey, u32 objectKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
        return res::Resource(std::move(*bytes));
    };
    auto vi = std::make_shared<const VisualInstance>(parseVisualInstance(read(viiKey)));
    // The visual's skin (0x4D3200 looks it up on the instance's mesh, 0x4872A0(-1) -> 0x5255E0(2)):
    // a .lod's first level
    std::shared_ptr<const Skin> skin;
    if (vi->visualKey) {
        Visual v = parseVisual(read(vi->visualKey));
        if (v.type == VisualType::Lod) v = parseVisual(read(v.lod.levels[0]));
        if (v.type == VisualType::Mesh) skin = v.mesh.skin;
    }
    return std::make_unique<VisualModifier>(viiKey, objectKey, std::move(vi), std::move(skin));
}

std::unique_ptr<obj::Modifier> VisualModifier::copy() const {
    auto m = std::make_unique<VisualModifier>(fileKey(), objectKey(), vi_, skin_);
    m->setId(id());
    m->matrix_ = matrix_;
    m->dynamicState_ = dynamicState_;
    return m;
}

void VisualModifier::stateChange(u32 changes) {
    // 0x7DDEE0 then 0x63F550 for a visual item (+0x71 == 0)
    const obj::GameObject* o = owner();
    if (!o) return;
    if (changes & 8) dynamicState_ = o->dynamicState >= 1 && o->dynamicState <= 4 ? o->dynamicState : 0;
    if (changes & 2) matrix_ = o->matrix;  // 0x4C2B90: the object's transform block
    if (changes & 1) {
        // (+0xC & 0x1008) == 8, with 0x1000 set when the instance has no visual or bounding
        // volume (0x7DDEE0) and bit 8 the render flag (0x63E740 starts the flags at 0x200F;
        // MDF_ControlRenderSet)
        const bool active = vi_->visualKey != 0 && rendered();
        const bool show = (o->flags & obj::GameObject::kFlagVisuals) != 0 && active;
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = o->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

void VisualModifier::zd_SceneDrawnSet() {
    sceneDrawn_ = true;
    renderedSet((vi_->modifierFlags & 4) != 0);  // 0x63EBC0: the header's bit 2 (scene.cpp's rule)
}

void VisualModifier::zd_SkinBind(skl::Modifier& skeleton) {
    // 0x7DDE40: only a skin the exe reads at version 9 or more binds
    if (!skin_ || (skin_->flags & 0x10000000) || binding_) return;  // 0x4D3200: once (+0xB0 == 0)
    std::vector<u32> hashes;  // 0x638050: the bones' hashes in bone order (skn+0x28, +4 each)
    for (const skl::Bone& b : skeleton.skeleton().bones()) hashes.push_back(b.hash);
    binding_ = std::make_unique<Binding>();
    binding_->map = boneMap(*skin_, hashes);  // 0x52C8A0
    binding_->skeleton = &skeleton;
    binding_->position = {};
}

void VisualModifier::zd_SkinPlace(const core::Mat4& world, core::Vec3 position, skl::Modifier& skeleton) {
    // 0x4D31B0: only with a binding; the buffer when the call has one
    if (!binding_) return;
    binding_->matrix = world;
    binding_->position = position;
    binding_->skeleton = &skeleton;
}

VisualItem VisualModifier::item() const {
    VisualItem it;
    it.objectKey = objectKey();
    it.viiKey = fileKey();
    it.vi = vi_;
    it.drawMask = drawMask_;
    it.transform = matrix_;
    it.dynamicState = dynamicState_;
    it.sectors = sectors_;
    if (binding_ && binding_->skeleton) {
        it.skinned = true;
        it.skinTransform = binding_->matrix;
        it.skinPosition = binding_->position;
        // 0x519D60 / 0x5199A0, when the frame's render instances are made (the Skin modifier's
        // vt+0x34, 0x51A490): from the skeleton's matrices as they are
        paletteBuild(binding_->map, binding_->skeleton->skeleton().invBind(), binding_->skeleton->owners(), it.palette);
    }
    return it;
}

}  // namespace k3d
