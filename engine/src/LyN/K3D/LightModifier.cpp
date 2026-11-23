#include "K3D/LightModifier.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <string>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "K3D/SectorItems.h"
#include "World/Objects.h"

namespace LyN::K3D {

namespace {

// The change flags of Modifier::stateChange (0x759340, 0x63F550).
constexpr u32 kChangeActive = 1;  // the light's enabled / live state, and its registration
constexpr u32 kChangeMatrix = 2;  // the object's transform (0x50A4D0)

// MDF_Seti keys (0x7E9060: keys 1..0x2BC). Key 1 is the colour, 0x1F8 a sun's cascade count and 700 a render
// command.
constexpr u64 kSetiKeyEnable = 2;     // flag bit 0 |= value & 1
constexpr u64 kSetiKeyDisable = 3;    // flag bit 0 &= ~(value & 1)
constexpr u64 kSetiKeyLimit = 0x2BD;  // one past the last key the exe's switch handles

// MDF_Setf / MDF_Getf keys (0x7E8750 / 0x7E7730: keys 1..0x1F6; 1 is the multiplier).
constexpr u64 kSetfKeyLimit = 0x1F7;             // one past the last key the exe's switch handles
constexpr u64 kKeyOmniNear = 100;                // omni: t_Near.f32_Radius
constexpr u64 kKeyOmniFar = 101;                 // omni: t_Far.f32_Radius
constexpr u64 kKeySpotNear = 102;                // spot: near radius
constexpr u64 kKeySpotFar = 103;                 // spot: far radius
constexpr u64 kKeySpotLittleAlpha = 104;         // spot: f_LittleAlpha
constexpr u64 kKeySpotBigAlpha = 105;            // spot: f_BigAlpha
constexpr u64 kKeySpotShaftFirst = 106;          // spot: first of the three shaft modulators
constexpr u64 kKeySpotShaftLast = 108;           // spot: last of the three shaft modulators
constexpr u64 kKeyDirectNear = 150;              // direct: near radius
constexpr u64 kKeyDirectFar = 151;               // direct: far radius
constexpr u64 kKeyBoxDirFirst = 202;             // box direction: t_Far x (first of x, y, z)
constexpr u64 kKeyBoxDirLast = 204;              // box direction: t_Far z
constexpr u64 kKeyBoxEnvTwist = 302;             // box environment: the diffuse normal's twist
constexpr u64 kKeySphericNear = 400;             // spheric environment: near radius
constexpr u64 kKeySphericFar = 401;              // spheric environment: far radius
constexpr u64 kKeySphericTwist = 402;            // spheric environment: the diffuse normal's twist
constexpr u64 kKeySunMaxShadowDist = 500;        // sun: f_MaxShadowDist
constexpr u64 kKeySunCascadeFactor = 501;        // sun: f_CascadeFactor
constexpr u64 kKeySunThresholdFarCulling = 502;  // sun: f_ThresholdFarCulling

}  // namespace

LightModifier::LightModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Light> light)
    : LyN::Objects::Modifier(kComponentLight, fileKey, objectKey), file_(std::move(light)),
      current_(std::make_shared<Light>(*file_)) {
    flags_ = file_->flags;
    multiplier_ = file_->multiplier;

    // 0x7592F0 -> 0x63EBC0 (vt+0x1C, the object's init 0x632250): the render flag (+0xC & 8) the
    // header's bit 2
    renderedSet(fileRendered());
    initialKeep();  // 0x505890 (the .lig's load), 0x506690
}

std::unique_ptr<LightModifier> LightModifier::load(const LyN::BigFile::Library& library, u32 ligKey, u32 objectKey) {
    auto bytes = library.read(ligKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", ligKey));
    return std::make_unique<LightModifier>(
        ligKey, objectKey, std::make_shared<const Light>(parseLight(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> LightModifier::copy() const {
    auto lightCopy = std::make_unique<LightModifier>(fileKey(), objectKey(), file_);
    lightCopy->setId(id());
    lightCopy->flags_ = flags_;
    lightCopy->multiplier_ = multiplier_;
    *lightCopy->current_ = *current_;
    lightCopy->inactive_ = inactive_;
    lightCopy->matrix_ = matrix_;
    lightCopy->initialKeep();  // 0x505690 keeps the copied light's values, whatever the file's were

    return lightCopy;
}

void LightModifier::initialKeep() {
    // 0x506690: with the flag 0x10000 the record takes the flags, the colour (+0xA8), the mask
    // (+0xAC), +0xAD, the multiplier, +0xB4 and the type data
    initial_.reset();
    if (!(flags_ & LightFlags::kKeepsInitial)) return;
    initial_ = std::make_unique<Light>(*current_);
    initial_->flags = flags_;
    initial_->multiplier = multiplier_;
}

void LightModifier::init() {
    // 0x505910 (from 0x7592F0): a light with the flag 0x10000 and a record gets back its flags
    // (+0xA4), colour (+0xA8), mask (+0xAC) and multiplier (+0xB0) and, by its type, the type data's
    // bytes (the record's +0x14, the sizes 0x20 omni and direct, 0x34 spot, 0x24 box direction,
    // 0x50 / 0x58 / 0x38 the environments, 0x68 sun, 0x1C type 10; none for the types 1 and 2, nor
    // past 10). The record's +0xAD and +0xB4 are kept and not given back (0x506690, 0x505910).
    // The environments' +0x30 (their texture) is zeroed in the record: the restored light has none
    if (!initial_ || !(flags_ & LightFlags::kKeepsInitial)) return;
    flags_ = current_->flags = initial_->flags;
    multiplier_ = current_->multiplier = initial_->multiplier;
    current_->color = initial_->color;
    current_->lightMask = initial_->lightMask;

    switch (current_->type) {
        case LightType::Omni:
        case LightType::Direct:
        case LightType::Spot:
        case LightType::BoxDir:
        case LightType::BoxEnv:
        case LightType::SphericEnv:
        case LightType::InfiniteEnv:
        case LightType::Sun: {
            const Light& kept = *initial_;
            Light& restored = *current_;
            restored.nearRadius = kept.nearRadius;
            restored.farRadius = kept.farRadius;
            restored.littleAlpha = kept.littleAlpha;
            restored.bigAlpha = kept.bigAlpha;
            std::copy(std::begin(kept.shaft), std::end(kept.shaft), restored.shaft);
            restored.boxNear = kept.boxNear;
            restored.boxFar = kept.boxFar;
            restored.env = kept.env;
            restored.sunMaxShadowDist = kept.sunMaxShadowDist;
            restored.sunCascadeFactor = kept.sunCascadeFactor;
            restored.sunThresholdFarCulling = kept.sunThresholdFarCulling;
            restored.sunCascades = kept.sunCascades;
            restored.sunEveryFrame = kept.sunEveryFrame;
            restored.sunFarShadow = kept.sunFarShadow;
            restored.sunMode = kept.sunMode;
            restored.sunVolumeMin = kept.sunVolumeMin;
            restored.sunVolumeMax = kept.sunVolumeMax;
            std::copy(std::begin(kept.sunBiasBase), std::end(kept.sunBiasBase), restored.sunBiasBase);
            std::copy(std::begin(kept.sunBiasSlope), std::end(kept.sunBiasSlope), restored.sunBiasSlope);
            std::copy(std::begin(kept.sunBiasDist), std::end(kept.sunBiasDist), restored.sunBiasDist);
            std::copy(std::begin(kept.sunCascadeSplit), std::end(kept.sunCascadeSplit), restored.sunCascadeSplit);

            break;
        }
        default:
            break;
    }
    // (0x505A80: the light's shadow map and textures let go; the renderer takes them again. The change
    // flags the object's init queued reach stateChange at the flush, 0x759340)
}

std::optional<ObjectVolume> LightModifier::volume() const {
    // 0x7671E0: +0x90 (the light's +0x60, made by 0x506800 as the scene's lights' are)
    const ObjectVolume lightVolumeShape = lightVolume(*current_);
    if (lightVolumeShape.kind == ObjectVolume::Kind::None) return std::nullopt;
    return lightVolumeShape;
}

void LightModifier::enterWorld() {
    // The EXE's first placement flush gives the item's 0x50A4D0 matrix setter the
    // owner's transform (0x63F550, change bit 2). The host's initial object entry
    // currently flushes only render bit 1; seed the same item matrix here so a
    // script-shown level light is not left at the constructor's origin.
    if (const LyN::Objects::GameObject* object = owner()) matrix_ = object->matrix;
}

void LightModifier::stateChange(u32 changes) {
    // 0x759340
    if (changes & kChangeActive) {
        const bool live = (flags_ & LightFlags::kBakeOnly) == 0 && file_->b91 != 1;  // 0x507140
        inactive_ = !((flags_ & LightFlags::kEnabled) && (live || file_->type == LightType::PointCloud));
    }

    // 0x63F550 for a light item (+0x71 == 1)
    const LyN::Objects::GameObject* object = owner();
    if (!object) return;
    if (changes & kChangeMatrix) matrix_ = object->matrix;  // 0x50A4D0: the object's transform block
    if (changes & kChangeActive) {
        // (+0xC & 0x1008) == 8: the modifier renders (bit 8, the header's bit 2 since the object's
        // init, 0x63EBC0, or MDF_ControlRenderSet's) and is active
        const bool show = (object->flags & LyN::Objects::GameObject::kFlagLights) != 0 && rendered() && !inactive_;
        SectorItems::show(object->world().sectors(), sectorItemKey(objectKey(), fileKey()), kItemViewDistance,
                          object->sectors, show);
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = object->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

void LightModifier::seti(u64 key, i64 value) {
    // 0x7E9060: keys 1..0x2BC
    if (key == 0 || key >= kSetiKeyLimit) return;
    const u32 before = flags_;
    if (key == kSetiKeyEnable) {
        flags_ |= u32(value) & LightFlags::kEnabled;
    } else if (key == kSetiKeyDisable) {
        flags_ &= ~(u32(value) & LightFlags::kEnabled);
    } else {
        // 1: the colour (0x50A090); 0x1F8: a sun's cascade count; 700: a render command
        // (0x505160). Not needed yet (OT-0462).
        return;
    }

    if ((flags_ & LightFlags::kEnabled) != (before & LightFlags::kEnabled))
        if (LyN::Objects::GameObject* object = owner()) object->stateChange(kChangeActive);
}

void LightModifier::setf(u64 key, f32 value) {
    // 0x7E8750: keys 1..0x1F6
    if (key == 0 || key >= kSetfKeyLimit) return;
    if (key == 1) {
        multiplier_ = value;  // 0x505220(&value, 0, 0x8B): the render side's +0xB0
        current_->multiplier = value;
        return;
    }

    // The exe's per-type switch checks the light type before changing the type data. The four
    // radii are the values animated by GFX_LightAnim (0x1013CB50/0x1013C840).
    const LightType type = current_->type;
    if ((type == LightType::Omni && (key == kKeyOmniNear || key == kKeyOmniFar)) ||
        (type == LightType::Spot && (key == kKeySpotNear || key == kKeySpotFar)) ||
        (type == LightType::Direct && (key == kKeyDirectNear || key == kKeyDirectFar))) {
        if (key == kKeyOmniNear || key == kKeySpotNear || key == kKeyDirectNear)
            current_->nearRadius = value;
        else
            current_->farRadius = value;

        return;
    }

    if (type == LightType::Spot) {
        if (key == kKeySpotLittleAlpha) {
            current_->littleAlpha = value;
            return;
        }

        if (key == kKeySpotBigAlpha) {
            current_->bigAlpha = value;
            return;
        }

        if (key >= kKeySpotShaftFirst && key <= kKeySpotShaftLast) {
            current_->shaft[key - kKeySpotShaftFirst] = value;
            return;
        }
    }

    // [I] The key/type/offset pairs are verified at 0x7E7730 and 0x7E8750; the names of the
    // type-struct fields are inferred from the .lig loader's order (deviations.md T67).
    if (type == LightType::BoxDir && key >= kKeyBoxDirFirst && key <= kKeyBoxDirLast) {
        (&current_->boxFar.x)[key - kKeyBoxDirFirst] = value;
        return;
    }

    if ((type == LightType::BoxEnv && key == kKeyBoxEnvTwist) ||
        (type == LightType::SphericEnv && key == kKeySphericTwist)) {
        current_->env.twist = value;
        return;
    }

    if (type == LightType::SphericEnv && (key == kKeySphericNear || key == kKeySphericFar)) {
        (key == kKeySphericNear ? current_->nearRadius : current_->farRadius) = value;
        return;
    }

    if (type == LightType::Sun && key >= kKeySunMaxShadowDist && key <= kKeySunThresholdFarCulling) {
        if (key == kKeySunMaxShadowDist) current_->sunMaxShadowDist = value;
        if (key == kKeySunCascadeFactor) current_->sunCascadeFactor = value;
        if (key == kKeySunThresholdFarCulling) current_->sunThresholdFarCulling = value;
        return;
    }

    // The other keys aren't implemented (OT-0462)
}

f32 LightModifier::getf(u64 key) const {
    // 0x7E7730: keys 1..0x1F6
    if (key == 1) return multiplier_;
    const LightType type = current_->type;
    if ((type == LightType::Omni && (key == kKeyOmniNear || key == kKeyOmniFar)) ||
        (type == LightType::Spot && (key == kKeySpotNear || key == kKeySpotFar)) ||
        (type == LightType::Direct && (key == kKeyDirectNear || key == kKeyDirectFar)))
        return (key == kKeyOmniNear || key == kKeySpotNear || key == kKeyDirectNear) ? current_->nearRadius
                                                                                     : current_->farRadius;
    if (type == LightType::Spot) {
        if (key == kKeySpotLittleAlpha) return current_->littleAlpha;
        if (key == kKeySpotBigAlpha) return current_->bigAlpha;
        if (key >= kKeySpotShaftFirst && key <= kKeySpotShaftLast) return current_->shaft[key - kKeySpotShaftFirst];
    }

    if (type == LightType::BoxDir && key >= kKeyBoxDirFirst && key <= kKeyBoxDirLast) {
        return (&current_->boxFar.x)[key - kKeyBoxDirFirst];
    }

    if ((type == LightType::BoxEnv && key == kKeyBoxEnvTwist) ||
        (type == LightType::SphericEnv && key == kKeySphericTwist))
        return current_->env.twist;
    if (type == LightType::SphericEnv) {
        if (key == kKeySphericNear) return current_->nearRadius;
        if (key == kKeySphericFar) return current_->farRadius;
    }

    if (type == LightType::Sun) {
        if (key == kKeySunMaxShadowDist) return current_->sunMaxShadowDist;
        if (key == kKeySunCascadeFactor) return current_->sunCascadeFactor;
        if (key == kKeySunThresholdFarCulling) return current_->sunThresholdFarCulling;
    }

    // The keys below 0x1F7 that aren't read above aren't implemented (OT-0462)
    return 0.0f;
}

LightItem LightModifier::item() const {
    LightItem lightItem;
    lightItem.placed.objectKey = objectKey();
    lightItem.placed.ligKey = fileKey();
    lightItem.placed.light = current_;
    lightItem.placed.transform = matrix_;
    lightItem.placed.position = {matrix_.m[12], matrix_.m[13], matrix_.m[14]};  // the matrix's translation row

    // spots shine along Y (the matrix's second row)
    lightItem.placed.direction = Gear::normalize({matrix_.m[4], matrix_.m[5], matrix_.m[6]});
    lightItem.placed.sectors = sectors_;
    lightItem.multiplier = multiplier_;
    lightItem.flags = flags_;

    return lightItem;
}

i64 LIG_TypeGet(MDF* light) {
    if (!light) return -1;
    auto* modifier = reinterpret_cast<LyN::Objects::Modifier*>(light);
    if (modifier->type() != kComponentLight) return -1;
    return i64(static_cast<LightModifier*>(modifier)->type());
}

}  // namespace LyN::K3D
