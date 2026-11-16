#include "K3D/EffectModifier.h"

#include <algorithm>

#include "Objects/GameObject.h"

namespace LyN::K3D {

LineEffect parseLineEffect(const LyN::Resource::Resource& resource) {
    resource.expectTag("EFF");
    if (resource.version() != 1) throw Gear::LoadError("EFF: unsupported version");
    LyN::Resource::Reader r(resource.data());
    r.skip(0x12);               // MDF header (0x6ECBB0)
    const size_t materialOffset = r.pos();
    const u32 storedMaterial = r.readU32();
    LineEffect effect;

    effect.materialKey = resource.keyAt(materialOffset, storedMaterial); // 0x80869B
    effect.type = r.readU16(); // 0x8086C3 → 0x4DB330
    if (effect.type != 2) throw Gear::LoadError("EFF: unsupported effect type");
    effect.materialId = r.readU16(); // 0x8086D3
    effect.zList = r.readU8();       // 0x8086F1
    effect.flags = r.readU32();      // 0x80874C, version 1
    effect.drawMask = r.readU16();   // 0x808778

    // 0x8087B4 → 0x52F840: type-2 line data, in the shipped resource's order.
    auto vector = [&]() { return Gear::Vec3{r.readF32(), r.readF32(), r.readF32()}; };
    for (Gear::Vec3& value : effect.vectors) value = vector();
    effect.color = r.readU32();
    effect.width = r.readF32();
    effect.boundMin = vector();
    effect.boundMax = vector();

    // 0x6ECC40 consumes the common modifier's trailing fields.
    if (r.remaining() != 16) throw Gear::LoadError("EFF: unexpected line payload size");
    return effect;
}

std::array<Gear::Vec3, 4> lineEffectCorners(const LineEffect& line, Gear::Vec3 camera) {
    const Gear::Vec3 a = line.vectors[0], b = line.vectors[1];
    const Gear::Vec3 axis = b - a;
    const f32 length2 = Gear::dot(axis, axis);

    // 0x52ECF0 projects the camera onto AB and clamps the fraction to [0, 1].
    const f32 t = length2 > 0 ? std::clamp(Gear::dot(camera - a, axis) / length2, 0.0f, 1.0f) : 0;
    const Gear::Vec3 nearest = a + axis * t;
    Gear::Vec3 side = Gear::cross(axis, nearest - camera);

    // The EXE uses mpt_Line->t_Z when the cross product is zero.
    side = Gear::dot(side, side) > 0 ? Gear::normalize(side) : line.vectors[2];
    const Gear::Vec3 offset = side * line.width;
    return {a + offset, a - offset, b - offset, b + offset};
}

EffectModifier::EffectModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LineEffect> file)
    : LyN::Objects::Modifier(kComponentEffect, fileKey, objectKey), file_(std::move(file)), current_(*file_) {}

std::unique_ptr<EffectModifier> EffectModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return std::make_unique<EffectModifier>(
        key, objectKey,
        std::make_shared<const LineEffect>(parseLineEffect(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> EffectModifier::copy() const {
    auto result = std::make_unique<EffectModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    result->current_ = current_; // 0x75C660 copies the type-specific data.
    return result;
}

void EffectModifier::seti(u64 key, i64 value) {
    // 0x75C490 -> 0x531850, command 0x200C00 -> 0x531730.
    if (u16(key) == 100) current_.color = u32(value);
}

void EffectModifier::setf(u64 key, f32 value) {
    // 0x75C440 -> 0x5316D0, command 0x200C00 -> 0x531640 -> 0x52F790.
    if (u16(key) == 100) current_.width = value;
}

bool EffectModifier::setv(u64 key, const Gear::Vec3& value) {
    // 0x75C4B0 → 0x531930 enqueues command 0x200C00/1. The render command
    // consumer 0x4DB690 → 0x5318A0 → 0x52F7D0 updates the line's A/B/Z.
    const u16 parameter = u16(key);
    if (parameter >= 100 && parameter <= 102) current_.vectors[parameter - 100] = value;
    if (parameter == 150 || parameter == 151) current_.basis[parameter - 150] = value;

    return true;
}

void EffectModifier::stateChange(u32 flags) {
    // 0x808410 delegates its state flags to 0x63F550 after its matrix update.
    // The latter's bit-1 visibility path registers the item's owner's sectors
    // while the modifier's render bit and the object's visual bit are set.
    if (!(flags & 1)) return;
    const LyN::Objects::GameObject* object = owner();
    registered_ = object && rendered() && (object->flags & LyN::Objects::GameObject::kFlagVisuals);
    sectors_ = registered_ ? object->sectors : SectorList{};
}

}  // namespace LyN::K3D
