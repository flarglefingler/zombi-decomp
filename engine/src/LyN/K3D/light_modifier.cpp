#include "K3D/light_modifier.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <string>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"

namespace LyN::K3D {

namespace {
// A parameter the engine doesn't implement yet: logged once per call and key.
void notImplemented(const char* call, u64 key) {
    static std::set<std::pair<std::string, u64>> logged;
    if (logged.insert({call, key}).second)
        LOG_WARN("light modifier: %s parameter %llu isn't implemented", call, (unsigned long long)key);
}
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
    return std::make_unique<LightModifier>(ligKey, objectKey,
                                           std::make_shared<const Light>(parseLight(res::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> LightModifier::copy() const {
    auto m = std::make_unique<LightModifier>(fileKey(), objectKey(), file_);
    m->setId(id());
    m->flags_ = flags_;
    m->multiplier_ = multiplier_;
    *m->current_ = *current_;
    m->inactive_ = inactive_;
    m->matrix_ = matrix_;
    m->initialKeep();  // 0x505690 keeps the copied light's values, whatever the file's were

    return m;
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
            const Light& r = *initial_;
            Light& l = *current_;
            l.nearRadius = r.nearRadius;
            l.farRadius = r.farRadius;
            l.littleAlpha = r.littleAlpha;
            l.bigAlpha = r.bigAlpha;
            std::copy(std::begin(r.shaft), std::end(r.shaft), l.shaft);
            l.boxNear = r.boxNear;
            l.boxFar = r.boxFar;
            l.env = r.env;
            l.sunMaxShadowDist = r.sunMaxShadowDist;
            l.sunCascadeFactor = r.sunCascadeFactor;
            l.sunThresholdFarCulling = r.sunThresholdFarCulling;
            l.sunCascades = r.sunCascades;
            l.sunEveryFrame = r.sunEveryFrame;
            l.sunFarShadow = r.sunFarShadow;
            l.sunMode = r.sunMode;
            l.sunVolumeMin = r.sunVolumeMin;
            l.sunVolumeMax = r.sunVolumeMax;
            std::copy(std::begin(r.sunBiasBase), std::end(r.sunBiasBase), l.sunBiasBase);
            std::copy(std::begin(r.sunBiasSlope), std::end(r.sunBiasSlope), l.sunBiasSlope);
            std::copy(std::begin(r.sunBiasDist), std::end(r.sunBiasDist), l.sunBiasDist);
            std::copy(std::begin(r.sunCascadeSplit), std::end(r.sunCascadeSplit), l.sunCascadeSplit);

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
    const ObjectVolume v = lightVolume(*current_);
    if (v.kind == ObjectVolume::Kind::None) return std::nullopt;
    return v;
}

void LightModifier::enterWorld() {
    // The EXE's first placement flush gives the item's 0x50A4D0 matrix setter the
    // owner's transform (0x63F550, change bit 2). The host's initial object entry
    // currently flushes only render bit 1; seed the same item matrix here so a
    // script-shown level light is not left at the constructor's origin.
    if (const LyN::Objects::GameObject* o = owner()) matrix_ = o->matrix;
}

void LightModifier::stateChange(u32 changes) {
    // 0x759340
    if (changes & 1) {
        const bool live = (flags_ & LightFlags::kBakeOnly) == 0 && file_->b91 != 1;  // 0x507140
        inactive_ = !((flags_ & LightFlags::kEnabled) && (live || file_->type == LightType::PointCloud));
    }

    // 0x63F550 for a light item (+0x71 == 1)
    const LyN::Objects::GameObject* o = owner();
    if (!o) return;
    if (changes & 2) matrix_ = o->matrix;  // 0x50A4D0: the object's transform block
    if (changes & 1) {
        // (+0xC & 0x1008) == 8: the modifier renders (bit 8, the header's bit 2 since the object's
        // init, 0x63EBC0, or MDF_ControlRenderSet's) and is active
        const bool show = (o->flags & LyN::Objects::GameObject::kFlagLights) != 0 && rendered() && !inactive_;
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = o->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

void LightModifier::seti(u64 key, i64 value) {
    // 0x7E9060: keys 1..0x2BC
    if (key == 0 || key >= 0x2BD) return;
    const u32 before = flags_;
    if (key == 2) {
        flags_ |= u32(value) & LightFlags::kEnabled;
    } else if (key == 3) {
        flags_ &= ~(u32(value) & LightFlags::kEnabled);
    } else {
        // 1: the colour (0x50A090); 0x1F8: a sun's cascade count; 700: a render command
        // (0x505160). Not needed yet.
        notImplemented("MDF_Seti", key);
        return;
    }

    if ((flags_ & LightFlags::kEnabled) != (before & LightFlags::kEnabled))
        if (LyN::Objects::GameObject* o = owner()) o->stateChange(1);
}

void LightModifier::setf(u64 key, f32 value) {
    // 0x7E8750: keys 1..0x1F6
    if (key == 0 || key >= 0x1F7) return;
    if (key == 1) {
        multiplier_ = value;  // 0x505220(&value, 0, 0x8B): the render side's +0xB0
        current_->multiplier = value;
        return;
    }

    // The exe's per-type switch checks the light type before changing the type data. The four
    // radii are the values animated by GFX_LightAnim (0x1013CB50/0x1013C840).
    const LightType type = current_->type;
    if ((type == LightType::Omni && (key == 100 || key == 101)) ||
        (type == LightType::Spot && (key == 102 || key == 103)) ||
        (type == LightType::Direct && (key == 150 || key == 151))) {
        if (key == 100 || key == 102 || key == 150)
            current_->nearRadius = value;
        else
            current_->farRadius = value;

        return;
    }

    if (type == LightType::Spot) {
        if (key == 104) {
            current_->littleAlpha = value;
            return;
        }

        if (key == 105) {
            current_->bigAlpha = value;
            return;
        }

        if (key >= 106 && key <= 108) {
            current_->shaft[key - 106] = value;
            return;
        }
    }

    // [I] The key/type/offset pairs are verified at 0x7E7730 and 0x7E8750; the names of the
    // type-struct fields are inferred from the .lig loader's order (deviations.md T67).
    if (type == LightType::BoxDir && key >= 202 && key <= 204) {
        (&current_->boxFar.x)[key - 202] = value;
        return;
    }

    if ((type == LightType::BoxEnv && key == 302) || (type == LightType::SphericEnv && key == 402)) {
        current_->env.twist = value;
        return;
    }

    if (type == LightType::SphericEnv && (key == 400 || key == 401)) {
        (key == 400 ? current_->nearRadius : current_->farRadius) = value;
        return;
    }

    if (type == LightType::Sun && key >= 500 && key <= 502) {
        if (key == 500) current_->sunMaxShadowDist = value;
        if (key == 501) current_->sunCascadeFactor = value;
        if (key == 502) current_->sunThresholdFarCulling = value;
        return;
    }

    notImplemented("MDF_Setf", key);
}

f32 LightModifier::getf(u64 key) const {
    // 0x7E7730: keys 1..0x1F6
    if (key == 1) return multiplier_;
    const LightType type = current_->type;
    if ((type == LightType::Omni && (key == 100 || key == 101)) ||
        (type == LightType::Spot && (key == 102 || key == 103)) ||
        (type == LightType::Direct && (key == 150 || key == 151)))
        return (key == 100 || key == 102 || key == 150) ? current_->nearRadius : current_->farRadius;
    if (type == LightType::Spot) {
        if (key == 104) return current_->littleAlpha;
        if (key == 105) return current_->bigAlpha;
        if (key >= 106 && key <= 108) return current_->shaft[key - 106];
    }

    if (type == LightType::BoxDir && key >= 202 && key <= 204) return (&current_->boxFar.x)[key - 202];
    if ((type == LightType::BoxEnv && key == 302) || (type == LightType::SphericEnv && key == 402))
        return current_->env.twist;
    if (type == LightType::SphericEnv) {
        if (key == 400) return current_->nearRadius;
        if (key == 401) return current_->farRadius;
    }

    if (type == LightType::Sun) {
        if (key == 500) return current_->sunMaxShadowDist;
        if (key == 501) return current_->sunCascadeFactor;
        if (key == 502) return current_->sunThresholdFarCulling;
    }

    if (key != 0 && key < 0x1F7) notImplemented("MDF_Getf", key);
    return 0.0f;
}

LightItem LightModifier::item() const {
    LightItem it;
    it.placed.objectKey = objectKey();
    it.placed.ligKey = fileKey();
    it.placed.light = current_;
    it.placed.transform = matrix_;
    it.placed.position = {matrix_.m[12], matrix_.m[13], matrix_.m[14]};
    it.placed.direction = Gear::normalize({matrix_.m[4], matrix_.m[5], matrix_.m[6]});  // spots shine along Y
    it.placed.sectors = sectors_;
    it.multiplier = multiplier_;
    it.flags = flags_;

    return it;
}

i64 LIG_TypeGet(MDF* light) {
    if (!light) return -1;
    auto* modifier = reinterpret_cast<LyN::Objects::Modifier*>(light);
    if (modifier->type() != kComponentLight) return -1;
    return i64(static_cast<LightModifier*>(modifier)->type());
}

}  // namespace LyN::K3D
