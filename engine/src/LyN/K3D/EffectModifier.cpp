#include "K3D/EffectModifier.h"

#include <algorithm>

#include "Objects/GameObject.h"
#include "Objects/Object.h"

// The line effect (EFF, component class 0x12) and the bullet trail (TRG, component class 39): their file parsers, the
// line's corners for a camera, and the two modifiers. See EffectModifier.h.
// Was: effect_modifier.cpp (the line effect), trail.cpp (the trail).

namespace LyN::K3D {

namespace {
// The EFF (.gfx) file
constexpr size_t kMdfHeaderSize = 0x12;         // the MDF header (0x6ECBB0)
constexpr u16 kLineEffectType = 2;              // the only type the resources use: type-2 line data (0x52F840)
constexpr size_t kModifierTrailerSize = 16;     // what 0x6ECC40 consumes: the common modifier's trailing fields

// The line effect's parameter ids (the AI function table's setters, 0x75C490 / 0x75C440 / 0x75C4B0)
constexpr u16 kColorParameter = 100;            // seti: the colour (0x531850)
constexpr u16 kWidthParameter = 100;            // setf: the width (0x5316D0)
constexpr u16 kLineVectorFirst = 100;           // setv: A, B, Z (100..102)
constexpr u16 kLineVectorLast = 102;
constexpr u16 kLineBasisFirst = 150;            // setv: the item's basis (150 / 151, +0x38 / +0x44)
constexpr u16 kLineBasisSecond = 151;

// The TRG file: the modifier header (0x6ECBB0)
constexpr size_t kMdfMagicSize = 4;             // the magic
constexpr u16 kMdfVersionWithExtra = 3;         // the header version that has two more bytes
constexpr size_t kMdfVersionExtraSize = 2;
constexpr size_t kMdfClassIdPrefabSize = 2 + 2 + 4;  // the class, the ID, the prefab reference
constexpr size_t kMaterialIdSize = 2;           // the material ID

// The TRG file: the disabled generator (type 0, 0x818F60 / 0x761F50)
constexpr size_t kDisabledPayloadSize = 40;     // 0x548740: min/max/centre and padding

// The TRG file: the XMen generator (type 4, 0x818F60 / 0x761F50)
constexpr u32 kMaxHistoryExponent = 8;          // [I] the largest ring the loader accepts (2^8 entries)
constexpr size_t kStripFadeSize = 4;            // +0x4C, the separate whole-strip fade
constexpr size_t kUnknownTailSize = 8;          // +0x60, +0x64
constexpr u32 kSupportedBones = 1;              // the one bone of the bullet trail
constexpr size_t kBoneIndexSize = 4;            // bone index
constexpr size_t kBoneOffsetDirectionSize = 24;  // bone offset and direction
constexpr size_t kLocalBoundsSize = 24;         // local bounds
constexpr size_t kXMenTailSize = 16;            // tail of the modifier's XMen data; material reference is at 0x91

// The trail's run-time update
constexpr u32 kTrailFlagFade = 0x80;            // the alpha fades over fadeSeconds (0x543960 / 0x543F40)
constexpr f32 kMinimumRingInterval = 0.0005f;   // [I] the smallest time between two advances of the ring

// The smoothed edges (0x53B300)
constexpr size_t kRefinedPerEntry = 4;          // refined edge pairs per history entry
constexpr size_t kFirstStride = 4;              // 0x53B300 calls 0x543C50 first with stride 4
constexpr size_t kSecondStride = 2;             // then 2
constexpr f32 kNeighbourWeight = 0.25f;         // the relaxed pair keeps 1/2 of itself and 1/4 of each neighbour
constexpr size_t kSeamLastBack = 4;             // the refined slot of the newest entry, counted from the end
constexpr size_t kSeamBeforeLastBack = 5;       // the slot just before it, which holds the entry before the newest
}  // namespace

LineEffect parseLineEffect(const LyN::Resource::Resource& resource) {
    resource.expectTag("EFF");
    if (resource.version() != 1) {
        throw Gear::LoadError("EFF: unsupported version");
    }

    LyN::Resource::Reader reader(resource.data());
    reader.skip(kMdfHeaderSize);  // MDF header (0x6ECBB0)
    const size_t materialOffset = reader.pos();
    const u32 storedMaterial = reader.readU32();
    LineEffect effect;

    effect.materialKey = resource.keyAt(materialOffset, storedMaterial);  // 0x80869B
    effect.type = reader.readU16();                                       // 0x8086C3 → 0x4DB330
    if (effect.type != kLineEffectType) {
        throw Gear::LoadError("EFF: unsupported effect type");
    }

    effect.materialId = reader.readU16();  // 0x8086D3
    effect.zList = reader.readU8();        // 0x8086F1
    effect.flags = reader.readU32();       // 0x80874C, version 1
    effect.drawMask = reader.readU16();    // 0x808778

    // 0x8087B4 → 0x52F840: type-2 line data, in the shipped resource's order.
    auto readVec3 = [&]() { return Gear::Vec3{reader.readF32(), reader.readF32(), reader.readF32()}; };
    for (Gear::Vec3& value : effect.vectors) {
        value = readVec3();
    }

    effect.color = reader.readU32();
    effect.width = reader.readF32();
    effect.boundMin = readVec3();
    effect.boundMax = readVec3();

    // 0x6ECC40 consumes the common modifier's trailing fields.
    if (reader.remaining() != kModifierTrailerSize) {
        throw Gear::LoadError("EFF: unexpected line payload size");
    }

    return effect;
}

std::array<Gear::Vec3, 4> lineEffectCorners(const LineEffect& line, Gear::Vec3 camera) {
    const Gear::Vec3 lineStart = line.vectors[0];
    const Gear::Vec3 lineEnd = line.vectors[1];
    const Gear::Vec3 axis = lineEnd - lineStart;
    const f32 length2 = Gear::dot(axis, axis);

    // 0x52ECF0 projects the camera onto AB and clamps the fraction to [0, 1].
    const f32 t = length2 > 0 ? std::clamp(Gear::dot(camera - lineStart, axis) / length2, 0.0f, 1.0f) : 0;
    const Gear::Vec3 nearest = lineStart + axis * t;
    Gear::Vec3 side = Gear::cross(axis, nearest - camera);

    // The EXE uses mpt_Line->t_Z when the cross product is zero.
    side = Gear::dot(side, side) > 0 ? Gear::normalize(side) : line.vectors[2];
    const Gear::Vec3 offset = side * line.width;

    return {lineStart + offset, lineStart - offset, lineEnd - offset, lineEnd + offset};
}

EffectModifier::EffectModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LineEffect> file)
    : LyN::Objects::Modifier(kComponentEffect, fileKey, objectKey), file_(std::move(file)), current_(*file_) {}

std::unique_ptr<EffectModifier> EffectModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) {
        throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    }

    return std::make_unique<EffectModifier>(
        key, objectKey,
        std::make_shared<const LineEffect>(parseLineEffect(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> EffectModifier::copy() const {
    auto result = std::make_unique<EffectModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    result->current_ = current_;  // 0x75C660 copies the type-specific data.

    return result;
}

void EffectModifier::seti(u64 key, i64 value) {
    // 0x75C490 -> 0x531850, command 0x200C00 -> 0x531730.
    if (u16(key) == kColorParameter) {
        current_.color = u32(value);
    }
}

void EffectModifier::setf(u64 key, f32 value) {
    // 0x75C440 -> 0x5316D0, command 0x200C00 -> 0x531640 -> 0x52F790.
    if (u16(key) == kWidthParameter) {
        current_.width = value;
    }
}

bool EffectModifier::setv(u64 key, const Gear::Vec3& value) {
    // 0x75C4B0 → 0x531930 enqueues command 0x200C00/1. The render command
    // consumer 0x4DB690 → 0x5318A0 → 0x52F7D0 updates the line's A/B/Z.
    const u16 parameter = u16(key);
    if (parameter >= kLineVectorFirst && parameter <= kLineVectorLast) {
        current_.vectors[parameter - kLineVectorFirst] = value;
    }

    if (parameter == kLineBasisFirst || parameter == kLineBasisSecond) {
        current_.basis[parameter - kLineBasisFirst] = value;
    }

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
    LyN::Resource::Reader reader(resource.data());

    // MDF header (0x6ECBB0): the magic, the version (3: two more bytes), the flags, the class, the ID, the
    // prefab reference
    reader.skip(kMdfMagicSize);
    const u16 headerVersion = reader.readU16();
    if (headerVersion == kMdfVersionWithExtra) {
        reader.skip(kMdfVersionExtraSize);
    }

    TrailDef trail;
    trail.headerFlags = reader.readU32();
    reader.skip(kMdfClassIdPrefabSize);
    trail.type = reader.readU32();
    if (trail.type != kTrailTypeDisabled && trail.type != kTrailTypeXMen) {
        throw Gear::LoadError("TRG: unsupported generator type");
    }

    reader.skip(kMaterialIdSize);  // material ID
    trail.zList = reader.readU8();
    trail.drawMask = reader.readU32();

    // 0x818F60 / 0x761F50: type 0 has no generator payload or vertices.
    // Projectile_Molotov.trg (5AD04101, TRG version 14) explicitly selects it.
    if (trail.type == kTrailTypeDisabled) {
        reader.skip(kDisabledPayloadSize);  // 0x548740: min/max/centre and padding
        const size_t materialOffset = reader.pos();
        const u32 materialWord = reader.readU32();
        trail.materialKey = resource.keyAt(materialOffset, materialWord);
        if (reader.remaining()) {
            throw Gear::LoadError("TRG: trailing disabled-generator bytes");
        }

        return trail;
    }

    trail.flags = reader.readU32();
    trail.interval = reader.readF32();
    const u32 exponent = reader.readU32();
    if (exponent > kMaxHistoryExponent) {
        throw Gear::LoadError("TRG: history too large");
    }

    trail.history = 1u << std::max(1u, exponent);  // 0x543960 raises a zero exponent to one
    const u32 bones = reader.readU32();
    trail.mode = reader.readU32();
    trail.color = reader.readU32();  // XMen +0x34, the packed vertex colour
    reader.skip(kStripFadeSize);     // +0x4C, the separate whole-strip fade
    trail.fadeSeconds = reader.readF32();  // +0x50; 0x543960 sets +0x58 to its reciprocal
    trail.uvScale = reader.readF32();      // +0x5C
    reader.skip(kUnknownTailSize);         // +0x60, +0x64
    if (bones != kSupportedBones || trail.mode != kTrailMode) {
        throw Gear::LoadError("TRG: unsupported XMen bone/mode");
    }

    reader.skip(kBoneIndexSize);  // bone index
    trail.width = reader.readF32();
    reader.skip(kBoneOffsetDirectionSize);  // bone offset and direction
    reader.skip(kLocalBoundsSize);          // local bounds
    reader.skip(kXMenTailSize);  // tail of the modifier's XMen data; material reference is at 0x91
    const size_t referenceAt = reader.pos();
    trail.materialKey = resource.keyAt(referenceAt, reader.readU32());
    if (reader.remaining()) {
        throw Gear::LoadError("TRG: trailing bytes");
    }

    return trail;
}

TrailModifier::TrailModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const TrailDef> def)
    : LyN::Objects::Modifier(LyN::Objects::kComponentTrail, fileKey, objectKey), def_(std::move(def)) {
    // 0x761E10 starts with 0x63EBC0: the apply flag from the header's bit 0, the render flag from its bit 2
    // (the pistol's and the shotgun's bullet trails, header 0x20, are neither: docs/formats/census.md 2)
    appliedSet((def_->headerFlags & kTrailHeaderApplied) != 0);
    renderedSet((def_->headerFlags & kTrailHeaderRendered) != 0);
}

std::unique_ptr<TrailModifier> TrailModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) {
        throw Gear::LoadError(Gear::format("%08X: not in archives", key));
    }

    return std::make_unique<TrailModifier>(
        key, objectKey, std::make_shared<const TrailDef>(parseTrail(LyN::Resource::Resource(std::move(*bytes)))));
}

std::unique_ptr<LyN::Objects::Modifier> TrailModifier::copy() const {
    auto result = std::make_unique<TrailModifier>(fileKey(), objectKey(), def_);
    result->setId(id());

    return result;
}

void TrailModifier::enterWorld() {
    const LyN::Objects::GameObject* object = owner();
    if (!object || !points_.empty() || def_->type == kTrailTypeDisabled) return;

    const Gear::Vec3 position{object->matrix.m[12], object->matrix.m[13], object->matrix.m[14]};
    points_.assign(def_->history, position);
    edges_.assign(def_->history, {position, position});
    alpha_.assign(def_->history, 0.0f);
    alpha_.back() = 1.0f;
}

void TrailModifier::stateChange(u32 flags) {
    const LyN::Objects::GameObject* object = owner();
    if (!object || !(flags & 1)) return;

    // 0x761E10: the item joins the update list only while the modifier applies (+0xC & 2) and its object does
    registered_ =
        applied() && rendered() && (object->flags & LyN::Objects::GameObject::kFlagVisuals) && !points_.empty();
    sectors_ = registered_ ? object->sectors : SectorList{};
}

void TrailModifier::renderUpdate(f32 dt) {
    if (!registered_ || points_.empty()) return;

    const LyN::Objects::GameObject* object = owner();
    const Gear::Vec3 position{object->matrix.m[12], object->matrix.m[13], object->matrix.m[14]};
    clock_ += std::max(0.0f, dt);

    // 0x543960: +0x58 = 1 / +0x50; 0x543F40 subtracts dt * +0x58 from every ring entry.
    if (def_->flags & kTrailFlagFade) {
        const f32 fade = std::max(0.0f, dt) / def_->fadeSeconds;
        for (f32& entryAlpha : alpha_) {
            entryAlpha = std::max(0.0f, entryAlpha - fade);
        }
    }

    // 0x543F40: the current ring entry follows the object every render update; the ring advances
    // after the interval. A short-lived bullet still leaves a segment from its spawn point.
    if (clock_ >= std::max(def_->interval, kMinimumRingInterval)) {
        clock_ = 0;
        std::rotate(points_.begin(), points_.begin() + 1, points_.end());
        std::rotate(edges_.begin(), edges_.begin() + 1, edges_.end());
        std::rotate(alpha_.begin(), alpha_.begin() + 1, alpha_.end());
    }

    // 0x5431E0 mode 3: normalize(cross(camera-world Z axis, current position minus the
    // previous edge midpoint)); 0x543F40 flag 0x10 places the two edges at +/- half width.
    // The camera-world Z axis points backward (0x477BA0 -> 0x48D200 -> 0x4B5970).
    const TrailEdge& previous = edges_[edges_.size() - 2];
    const Gear::Vec3 midpoint = (previous.first + previous.second) * 0.5f;
    const Gear::Vec3 side = Gear::normalize(Gear::cross(viewBackward_, position - midpoint));
    const Gear::Vec3 offset = side * (def_->width * 0.5f);

    points_.back() = position;
    edges_.back() = {position - offset, position + offset};
    alpha_.back() = 1.0f;
}

std::vector<TrailEdge> TrailModifier::smoothedEdges() const {
    if (edges_.empty()) return {};

    const size_t count = edges_.size() * kRefinedPerEntry;
    std::vector<TrailEdge> refined(count);
    for (size_t i = 0; i < edges_.size(); ++i) {
        refined[i * kRefinedPerEntry] = edges_[i];
    }

    // 0x53B300 calls 0x543C50 first with stride 4, then 2. Each pass inserts edge-pair
    // midpoints on the closed ring, then relaxes only its existing pairs against those
    // midpoints: 1/2 original + 1/4 each neighbour (0x543BA0 is the wrapped first pair).
    for (size_t stride : {kFirstStride, kSecondStride}) {
        const size_t half = stride / 2;
        for (size_t i = 0; i < count; i += stride) {
            const TrailEdge& edgeA = refined[i];
            const TrailEdge& edgeB = refined[(i + stride) % count];
            refined[i + half] = {(edgeA.first + edgeB.first) * 0.5f, (edgeA.second + edgeB.second) * 0.5f};
        }

        for (size_t i = 0; i < count; i += stride) {
            const TrailEdge& left = refined[(i + count - half) % count];
            const TrailEdge& right = refined[i + half];
            TrailEdge& edge = refined[i];

            edge.first = edge.first * 0.5f + (left.first + right.first) * kNeighbourWeight;
            edge.second = edge.second * 0.5f + (left.second + right.second) * kNeighbourWeight;
        }

        // 0x53B300 restores both sides of the live-ring seam after each pass.
        refined[count - kSeamLastBack] = edges_.back();
        refined[count - kSeamBeforeLastBack] = edges_[edges_.size() - 2];
    }

    return refined;
}

TrailItem TrailModifier::item() const { return {this}; }

}  // namespace LyN::K3D
