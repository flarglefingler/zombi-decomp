#include "K3D/EffectModifier.h"

#include <algorithm>

#include "Objects/GameObject.h"
#include "Objects/Object.h"

// EffectModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EffectModifier.cpp                 (no class of its own)
//   Trail.cpp                          (no class of its own)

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

TrailDef parseTrail(const LyN::Resource::Resource& resource) {
    resource.expectTag("TRG");
    LyN::Resource::Reader r(resource.data());

    // MDF header (0x6ECBB0): the magic, the version (3: two more bytes), the flags, the class, the ID, the
    // prefab reference
    r.skip(4);
    const u16 headerVersion = r.readU16();
    if (headerVersion == 3) r.skip(2);
    TrailDef d;
    d.headerFlags = r.readU32();
    r.skip(2 + 2 + 4);
    d.type = r.readU32();
    if (d.type != 0 && d.type != 4) throw Gear::LoadError("TRG: unsupported generator type");
    r.skip(2);  // material ID
    d.zList = r.readU8();
    d.drawMask = r.readU32();

    // 0x818F60 / 0x761F50: type 0 has no generator payload or vertices.
    // Projectile_Molotov.trg (5AD04101, TRG version 14) explicitly selects it.
    if (d.type == 0) {
        r.skip(40); // 0x548740: min/max/centre and padding
        const size_t materialOffset = r.pos();
        const u32 materialWord = r.readU32();
        d.materialKey = resource.keyAt(materialOffset, materialWord);
        if (r.remaining()) throw Gear::LoadError("TRG: trailing disabled-generator bytes");

        return d;
    }

    d.flags = r.readU32();
    d.interval = r.readF32();
    const u32 exponent = r.readU32();
    if (exponent > 8) throw Gear::LoadError("TRG: history too large");
    d.history = 1u << std::max(1u, exponent);  // 0x543960 raises a zero exponent to one
    const u32 bones = r.readU32();
    d.mode = r.readU32();
    d.color = r.readU32();  // XMen +0x34, the packed vertex colour
    r.skip(4);               // +0x4C, the separate whole-strip fade
    d.fadeSeconds = r.readF32();  // +0x50; 0x543960 sets +0x58 to its reciprocal
    d.uvScale = r.readF32();  // +0x5C
    r.skip(8);               // +0x60, +0x64
    if (bones != 1 || d.mode != 3) throw Gear::LoadError("TRG: unsupported XMen bone/mode");
    r.skip(4);  // bone index
    d.width = r.readF32();
    r.skip(24);  // bone offset and direction
    r.skip(24);  // local bounds
    r.skip(16);  // tail of the modifier's XMen data; material reference is at 0x91
    d.materialKey = resource.keyAt(r.pos(), r.readU32());
    if (r.remaining()) throw Gear::LoadError("TRG: trailing bytes");

    return d;
}

TrailModifier::TrailModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const TrailDef> def)
    : LyN::Objects::Modifier(LyN::Objects::kComponentTrail, fileKey, objectKey), def_(std::move(def)) {
    // 0x761E10 starts with 0x63EBC0: the apply flag from the header's bit 0, the render flag from its bit 2
    // (the pistol's and the shotgun's bullet trails, header 0x20, are neither: docs/formats/census.md 2)
    appliedSet((def_->headerFlags & 1) != 0);
    renderedSet((def_->headerFlags & 4) != 0);
}

std::unique_ptr<TrailModifier> TrailModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in archives", key));
    return std::make_unique<TrailModifier>(
        key, objectKey, std::make_shared<const TrailDef>(parseTrail(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> TrailModifier::copy() const {
    auto m = std::make_unique<TrailModifier>(fileKey(), objectKey(), def_);
    m->setId(id());
    return m;
}

void TrailModifier::enterWorld() {
    const LyN::Objects::GameObject* o = owner();
    if (!o || !points_.empty() || def_->type == 0) return;
    const Gear::Vec3 p{o->matrix.m[12], o->matrix.m[13], o->matrix.m[14]};
    points_.assign(def_->history, p);
    edges_.assign(def_->history, {p, p});
    alpha_.assign(def_->history, 0.0f);
    alpha_.back() = 1.0f;
}

void TrailModifier::stateChange(u32 flags) {
    const LyN::Objects::GameObject* o = owner();
    if (!o || !(flags & 1)) return;

    // 0x761E10: the item joins the update list only while the modifier applies (+0xC & 2) and its object does
    registered_ = applied() && rendered() && (o->flags & LyN::Objects::GameObject::kFlagVisuals) && !points_.empty();
    sectors_ = registered_ ? o->sectors : SectorList{};
}

void TrailModifier::renderUpdate(f32 dt) {
    if (!registered_ || points_.empty()) return;
    const LyN::Objects::GameObject* o = owner();
    const Gear::Vec3 p{o->matrix.m[12], o->matrix.m[13], o->matrix.m[14]};
    clock_ += std::max(0.0f, dt);

    // 0x543960: +0x58 = 1 / +0x50; 0x543F40 subtracts dt * +0x58 from every ring entry.
    if (def_->flags & 0x80) {
        const f32 fade = std::max(0.0f, dt) / def_->fadeSeconds;
        for (f32& a : alpha_) a = std::max(0.0f, a - fade);
    }

    // 0x543F40: the current ring entry follows the object every render update; the ring advances
    // after the interval. A short-lived bullet still leaves a segment from its spawn point.
    if (clock_ >= std::max(def_->interval, 0.0005f)) {
        clock_ = 0;
        std::rotate(points_.begin(), points_.begin() + 1, points_.end());
        std::rotate(edges_.begin(), edges_.begin() + 1, edges_.end());
        std::rotate(alpha_.begin(), alpha_.begin() + 1, alpha_.end());
    }

    // 0x5431E0 mode 3: normalize(cross(camera-world Z axis, current position minus the
    // previous edge midpoint)); 0x543F40 flag 0x10 places the two edges at +/- half width.
    // The camera-world Z axis points backward (0x477BA0 -> 0x48D200 -> 0x4B5970).
    const TrailEdge& prev = edges_[edges_.size() - 2];
    const Gear::Vec3 midpoint = (prev.first + prev.second) * 0.5f;
    const Gear::Vec3 side = Gear::normalize(Gear::cross(viewBackward_, p - midpoint));
    const Gear::Vec3 offset = side * (def_->width * 0.5f);

    points_.back() = p;
    edges_.back() = {p - offset, p + offset};
    alpha_.back() = 1.0f;
}

std::vector<TrailEdge> TrailModifier::smoothedEdges() const {
    if (edges_.empty()) return {};
    const size_t count = edges_.size() * 4;
    std::vector<TrailEdge> refined(count);
    for (size_t i = 0; i < edges_.size(); ++i) refined[i * 4] = edges_[i];

    // 0x53B300 calls 0x543C50 first with stride 4, then 2. Each pass inserts edge-pair
    // midpoints on the closed ring, then relaxes only its existing pairs against those
    // midpoints: 1/2 original + 1/4 each neighbour (0x543BA0 is the wrapped first pair).
    for (size_t stride : {size_t(4), size_t(2)}) {
        const size_t half = stride / 2;
        for (size_t i = 0; i < count; i += stride) {
            const TrailEdge& a = refined[i];
            const TrailEdge& b = refined[(i + stride) % count];
            refined[i + half] = {(a.first + b.first) * 0.5f, (a.second + b.second) * 0.5f};
        }

        for (size_t i = 0; i < count; i += stride) {
            const TrailEdge& left = refined[(i + count - half) % count];
            const TrailEdge& right = refined[i + half];
            TrailEdge& edge = refined[i];

            edge.first = edge.first * 0.5f + (left.first + right.first) * 0.25f;
            edge.second = edge.second * 0.5f + (left.second + right.second) * 0.25f;
        }

        // 0x53B300 restores both sides of the live-ring seam after each pass.
        refined[count - 4] = edges_.back();
        refined[count - 5] = edges_[edges_.size() - 2];
    }

    return refined;
}

TrailItem TrailModifier::item() const { return {this}; }

}  // namespace LyN::K3D
