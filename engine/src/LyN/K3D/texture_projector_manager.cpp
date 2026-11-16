#include "K3D/texture_projector_manager.h"

namespace LyN::K3D {

TextureProjector* TextureProjectorManager::find(i32 id) {
    auto it = projectors_.find(id);
    return it == projectors_.end() ? nullptr : &it->second;
}

void TextureProjectorManager::place(TextureProjector& p) const {
    // 0x523970: the visibility manager's vt+0x98 (0x47E350 -> 0x4A2EC0: world 0, mask 0xFF, the box at
    // the projector's transform, at most 8 sectors; none: sector 0), then its vt+0x48 (the item
    // registered in them)
    if (!sectors_ || sectors_->empty()) {
        p.sectors = SectorList{};
        return;
    }

    const WorldBox box = p.worldBox();
    p.sectors = sectors_->objectSectors(0xFF, {}, &box, false, box.center);
}

i32 TextureProjectorManager::create(const TextureProjectorDesc* desc) {
    // 0x5238A0 -> command 0 -> 0x523970: a new projector (0x522330), its creation time (the render's
    // +0x33C), filled (0x523F20), added to the map (0x523450) and registered in its sectors
    const i32 id = next_++;
    if (!desc) return -1;
    TextureProjector p;
    p.id = id;
    p.created = clock_;
    p.fill(*desc);
    place(p);
    projectors_[id] = p;

    return desc->lifetime == 0.0f ? id : -1;
}

void TextureProjectorManager::release(i32 id, i32 now) {
    // 0x523D60 (now) / command 1 -> 0x523E20: out of its sectors (the visibility manager's
    // vt+0x48(item, 0, 0)), erased (0x523650), deleted
    (void)now;
    projectors_.erase(id);
}

void TextureProjectorManager::update(i32 id, const TextureProjectorDesc* desc) {
    // command 2: 0x523F20 on the projector when it exists; its sectors stay
    if (TextureProjector* p = find(id); p && desc) p->fill(*desc);
}

void TextureProjectorManager::sizeSet(i32 id, const f32* size) {
    // command 3 -> 0x523C40: the half sizes, the volume and the texture matrix ([I] the exe writes
    // through a null projector for an unknown id: nothing here)
    TextureProjector* p = find(id);
    if (!p || !size) return;
    p->halfWidth = size[0] * 0.5f;
    p->halfHeight = size[1] * 0.5f;
    p->textureMatrixBuild();
}

void TextureProjectorManager::matrixSet(i32 id, const Gear::Mat4* matrix) {
    // command 4 -> 0x4C2B00: the matrix only; the texture matrix isn't rebuilt
    if (TextureProjector* p = find(id); p && matrix) p->matrix = *matrix;
}

void TextureProjectorManager::farSet(i32 id, f32 farPlane) {
    // command 5 -> 0x523D10: the far plane, the volume and the texture matrix
    if (TextureProjector* p = find(id)) {
        p->farPlane = farPlane;
        p->textureMatrixBuild();
    }
}

void TextureProjectorManager::alphaSet(i32 id, f32 alpha) {
    // command 6 -> 0x523AD0: +0xEC
    if (TextureProjector* p = find(id)) p->alpha = alpha;
}

std::vector<TextureProjector> TextureProjectorManager::projectors() const {
    std::vector<TextureProjector> out;
    out.reserve(projectors_.size());
    for (const auto& [id, p] : projectors_) out.push_back(p);
    return out;
}

}  // namespace LyN::K3D
