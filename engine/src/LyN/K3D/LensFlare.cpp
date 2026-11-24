#include "K3D/LensFlare.h"

#include <algorithm>
#include <utility>

#include "K3D/Lights.h"
#include "K3D/ObjectVolume.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "K3D/SectorItems.h"
#include "World/Objects.h"

// LensFlare (source): parseLensFlare reads a .lns; LensFlareModifier is the component that carries it on an object.
// Was: lensflare.cpp (the parser), lensflare_modifier.cpp (the modifier). Specified in docs/formats/postprocess.md.

namespace LyN::K3D {

namespace {

// The .lns versions at which a field appeared (0x8342A0; every .lns in the game is version 6). The comparison
// (above) stays the one the loader makes.
constexpr u32 kVersionViewports = 5;        // above it the viewport mask is stored
constexpr u32 kVersionFadeDistances = 1;    // above it the fade in / out distances are stored
constexpr u32 kVersionSmoothing = 2;        // above it the smoothing is stored
constexpr u32 kVersionIntensity = 3;        // above it the intensity and the curve are stored
constexpr u32 kVersionBox = 4;              // above it the occlusion box is stored
constexpr u32 kVersionElementDirt = 3;      // above it each element stores its dirt texture
constexpr u32 kVersionElementRotation = 1;  // above it each element stores its rotation

// The modifier's change flag (0x76D550 -> 0x63F550): the registration with the visibility manager.
constexpr u32 kChangeRegistration = 1;

// MDF_Setf (0x76D390): the one key the lens flare answers to.
constexpr u64 kSetfKeyIntensity = 1;

}  // namespace

// 0x8342A0. Every .lns in the game is version 6 and reads to its end.
LensFlare parseLensFlare(const LyN::Resource::Resource& resource) {
    resource.expectTag("LNS");
    const u32 version = resource.version();
    LyN::Resource::Reader reader(resource.data());
    LensFlare flare;

    // zd_FileHeader: its mu32_Flags bit 2 is the modifier's render flag at the object's init
    // (0x76D3E0 -> 0x63EBC0)
    flare.modifierFlags = readModifierHeader(reader).flags;
    if (version > kVersionViewports) flare.viewports = reader.readU32();
    flare.flags = reader.readU32();
    if (version > kVersionFadeDistances) {
        flare.fadeIn[0] = reader.readF32();
        flare.fadeIn[1] = reader.readF32();
        flare.fadeOut[0] = reader.readF32();
        flare.fadeOut[1] = reader.readF32();
    }

    if (version > kVersionSmoothing) flare.smoothing = reader.readF32();
    if (version > kVersionIntensity) {
        flare.intensity = std::clamp(reader.readF32(), 0.0f, 1.0f);
        flare.curve = reader.readU32();
    }

    if (version > kVersionBox) {
        for (f32& corner : flare.boxMin) corner = reader.readF32();
        for (f32& corner : flare.boxMax) corner = reader.readF32();
    }

    u32 count = reader.readU32();
    flare.elements.resize(count);
    for (LensFlare::Element& element : flare.elements) {
        element.texture = reader.readU32();
        if (version > kVersionElementDirt) element.dirt = reader.readU32();
        element.flags = reader.readU32();
        element.blend = reader.readU32();
        element.size[0] = reader.readF32();
        element.size[1] = version != 0 ? reader.readF32() : element.size[0];
        element.position = reader.readF32();
        element.intensity = reader.readF32();
        if (version != 0) element.color = reader.readU32();
        element.alpha[0] = reader.readF32();
        element.alpha[1] = version != 0 ? reader.readF32() : element.alpha[0];
        element.edgeFade = reader.readF32();
        if (version != 0) {
            element.aspect[0] = reader.readF32();
            element.aspect[1] = reader.readF32();
            element.extra[0] = reader.readF32();
            element.extra[1] = reader.readF32();
        }

        if (version > kVersionElementRotation) element.rotation = reader.readF32();
    }

    return flare;
}

LensFlareModifier::LensFlareModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LensFlare> flare)
    : LyN::Objects::Modifier(kComponentLensFlare, fileKey, objectKey), file_(std::move(flare)) {
    intensity_ = file_->intensity;

    // 0x76D3E0 -> 0x63EBC0 (vt+0x1C, the object's init 0x632250): the render flag (+0xC & 8) the
    // header's bit 2. 2 of the 493 .lns lack it (Lensflare01($7D9)_12, Lensflare01($1D9)_1)
    renderedSet((file_->modifierFlags & kModifierFlagRendered) != 0);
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
    auto flareCopy = std::make_unique<LensFlareModifier>(fileKey(), objectKey(), file_);
    flareCopy->setId(id());
    flareCopy->renderedSet(rendered());
    flareCopy->intensity_ = intensity_;  // the render data's copy (0xC14B00) takes +0x44..+0x4C

    return flareCopy;
}

void LensFlareModifier::stateChange(u32 changes) {
    // 0x76D550 -> 0x63F550 for its render instance (+0x71 == 0, the visual kind)
    if (!(changes & kChangeRegistration)) return;
    const LyN::Objects::GameObject* object = owner();

    // (+0xC & 0x1008) == 8 (nothing of the flare's sets 0x1000) and the object's +0x18 & 0x800
    const bool show = object && rendered() && (object->flags & LyN::Objects::GameObject::kFlagVisuals) != 0;
    if (object) {
        SectorItems::show(object->world().sectors(), sectorItemKey(objectKey(), fileKey()), kItemViewDistance,
                          object->sectors, show);
    }

    if (show) {
        registered_ = true;  // K3D_VisibilityManager vt+0x48(instance, the object's sectors +0x3C, +0x4C)
        sectors_ = object->sectors;
    } else if (registered_) {
        registered_ = false;  // vt+0x48(instance, 0, 0)
        sectors_ = {};
    }
}

void LensFlareModifier::setf(u64 key, f32 value) {
    // 0x76D390: key 1 (its second word 0) only, 0xC14EB0 -> 0xC14C90
    if (key != kSetfKeyIntensity) return;
    intensity_ = std::clamp(value, 0.0f, 1.0f);
}

std::optional<ObjectVolume> LensFlareModifier::volume() const {
    // 0x76D370: *(this+0x2C)+0x60
    return lensFlareVolume(*file_);
}

}  // namespace LyN::K3D
