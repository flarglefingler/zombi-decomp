#include "K3D/lensflare_modifier.h"

#include "K3D/ObjectVolume.h"

#include <algorithm>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"

namespace LyN::K3D {

LensFlareModifier::LensFlareModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LensFlare> flare)
    : LyN::Objects::Modifier(kComponentLensFlare, fileKey, objectKey), file_(std::move(flare)) {
    intensity_ = file_->intensity;

    // 0x76D3E0 -> 0x63EBC0 (vt+0x1C, the object's init 0x632250): the render flag (+0xC & 8) the
    // header's bit 2. 2 of the 493 .lns lack it (Lensflare01($7D9)_12, Lensflare01($1D9)_1)
    renderedSet((file_->modifierFlags & 4) != 0);
}

std::unique_ptr<LensFlareModifier> LensFlareModifier::load(const LyN::BigFile::Library& library, u32 lnsKey,
                                                           u32 objectKey) {
    auto bytes = library.read(lnsKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", lnsKey));
    return std::make_unique<LensFlareModifier>(
        lnsKey, objectKey,
        std::make_shared<const LensFlare>(parseLensFlare(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> LensFlareModifier::copy() const {
    auto m = std::make_unique<LensFlareModifier>(fileKey(), objectKey(), file_);
    m->setId(id());
    m->renderedSet(rendered());
    m->intensity_ = intensity_;  // the render data's copy (0xC14B00) takes +0x44..+0x4C

    return m;
}

void LensFlareModifier::stateChange(u32 flags) {
    // 0x76D550 -> 0x63F550 for its render instance (+0x71 == 0, the visual kind)
    if (!(flags & 1)) return;
    const LyN::Objects::GameObject* o = owner();

    // (+0xC & 0x1008) == 8 (nothing of the flare's sets 0x1000) and the object's +0x18 & 0x800
    const bool show = o && rendered() && (o->flags & LyN::Objects::GameObject::kFlagVisuals) != 0;
    if (show) {
        registered_ = true;  // K3D_VisibilityManager vt+0x48(instance, the object's sectors +0x3C, +0x4C)
        sectors_ = o->sectors;
    } else if (registered_) {
        registered_ = false;  // vt+0x48(instance, 0, 0)
        sectors_ = {};
    }
}

void LensFlareModifier::setf(u64 key, f32 value) {
    // 0x76D390: key 1 (its second word 0) only, 0xC14EB0 -> 0xC14C90
    if (key != 1) return;
    intensity_ = std::clamp(value, 0.0f, 1.0f);
}

std::optional<ObjectVolume> LensFlareModifier::volume() const {
    // 0x76D370: *(this+0x2C)+0x60
    return lensFlareVolume(*file_);
}

}  // namespace LyN::K3D
