#include "K3D/Trail.h"

#include <algorithm>

#include "Objects/GameObject.h"
#include "Objects/Object.h"

namespace LyN::K3D {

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
