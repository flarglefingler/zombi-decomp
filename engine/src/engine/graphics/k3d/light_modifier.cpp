#include "k3d/light_modifier.h"

#include <set>
#include <string>
#include <utility>

#include "core/log.h"
#include "obj/game_object.h"

namespace k3d {

namespace {
// A parameter the engine doesn't implement yet: logged once per call and key.
void notImplemented(const char* call, u64 key) {
    static std::set<std::pair<std::string, u64>> logged;
    if (logged.insert({call, key}).second)
        LOG_WARN("light modifier: %s parameter %llu isn't implemented", call, (unsigned long long)key);
}
}  // namespace

LightModifier::LightModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Light> light)
    : obj::Modifier(kComponentLight, fileKey, objectKey), file_(std::move(light)) {
    flags_ = file_->flags;
    multiplier_ = file_->multiplier;
}

std::unique_ptr<LightModifier> LightModifier::load(const big::Library& library, u32 ligKey, u32 objectKey) {
    auto bytes = library.read(ligKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", ligKey));
    return std::make_unique<LightModifier>(ligKey, objectKey, std::make_shared<const Light>(parseLight(res::Resource(std::move(*bytes)))));
}

std::unique_ptr<obj::Modifier> LightModifier::copy() const {
    auto m = std::make_unique<LightModifier>(fileKey(), objectKey(), file_);
    m->setId(id());
    m->flags_ = flags_;
    m->multiplier_ = multiplier_;
    m->inactive_ = inactive_;
    m->matrix_ = matrix_;
    return m;
}

std::optional<ObjectVolume> LightModifier::zd_Volume() const {
    // 0x7671E0: +0x90 (the light's +0x60, made by 0x506800 as the scene's lights' are)
    const ObjectVolume v = lightVolume(*file_);
    if (v.kind == ObjectVolume::Kind::None) return std::nullopt;
    return v;
}

void LightModifier::stateChange(u32 changes) {
    // 0x759340
    if (changes & 1) {
        const bool live = (flags_ & LightFlags::kBakeOnly) == 0 && file_->b91 != 1;  // 0x507140
        inactive_ = !((flags_ & LightFlags::kEnabled) && (live || file_->type == LightType::PointCloud));
    }
    // 0x63F550 for a light item (+0x71 == 1)
    const obj::GameObject* o = owner();
    if (!o) return;
    if (changes & 2) matrix_ = o->matrix;  // 0x50A4D0: the object's transform block
    if (changes & 1) {
        // (+0xC & 0x1008) == 8: the modifier's bit 8 is always set (0x63E740 starts it at 0x200F;
        // the file's flags keep it, 0x6ECC80), so it's the inactive bit that decides
        const bool show = (o->flags & obj::GameObject::kFlagLights) != 0 && !inactive_;
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = o->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

void LightModifier::zd_Seti(u64 key, i64 value) {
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
        if (obj::GameObject* o = owner()) o->stateChange(1);
}

void LightModifier::zd_Setf(u64 key, f32 value) {
    // 0x7E8750: keys 1..0x1F6
    if (key == 0 || key >= 0x1F7) return;
    if (key == 1) {
        multiplier_ = value;  // 0x505220(&value, 0, 0x8B): the render side's +0xB0
        return;
    }
    notImplemented("MDF_Setf", key);
}

f32 LightModifier::zd_Getf(u64 key) const {
    // 0x7E7730: keys 1..0x1F6
    if (key == 1) return multiplier_;
    if (key != 0 && key < 0x1F7) notImplemented("MDF_Getf", key);
    return 0.0f;
}

LightItem LightModifier::item() const {
    LightItem it;
    it.placed.objectKey = objectKey();
    it.placed.ligKey = fileKey();
    it.placed.light = file_;
    it.placed.transform = matrix_;
    it.placed.position = {matrix_.m[12], matrix_.m[13], matrix_.m[14]};
    it.placed.direction = core::normalize({matrix_.m[4], matrix_.m[5], matrix_.m[6]});  // spots shine along Y
    it.placed.sectors = sectors_;
    it.multiplier = multiplier_;
    it.flags = flags_;
    return it;
}

}  // namespace k3d
