#include "k3d/trail.h"

#include <algorithm>

#include "obj/game_object.h"
#include "obj/object.h"

namespace k3d {

TrailDef parseTrail(const res::Resource& resource) {
    resource.expectTag("TRG");
    res::Reader r(resource.data());
    r.skip(18);  // MDF header (0x6ECBB0)
    if (r.readU32() != 4) throw core::LoadError("TRG: expected XMen type 4");
    r.skip(2);  // material ID
    TrailDef d;
    d.zList = r.readU8();
    d.drawMask = r.readU32();
    d.flags = r.readU32();
    d.interval = r.readF32();
    const u32 exponent = r.readU32();
    if (exponent > 8) throw core::LoadError("TRG: history too large");
    d.history = 1u << exponent;
    const u32 bones = r.readU32();
    d.mode = r.readU32();
    d.color = r.readU32();  // XMen +0x34, the packed vertex colour
    r.skip(8);               // +0x4C, +0x50
    d.uvScale = r.readF32();  // +0x5C
    r.skip(8);               // +0x60, +0x64
    if (bones != 1 || d.mode != 3) throw core::LoadError("TRG: unsupported XMen bone/mode");
    r.skip(4);  // bone index
    d.width = r.readF32();
    r.skip(24);  // bone offset and direction
    r.skip(24);  // local bounds
    r.skip(16);  // tail of the modifier's XMen data; material reference is at 0x91
    d.materialKey = resource.keyAt(r.pos(), r.readU32());
    if (r.remaining()) throw core::LoadError("TRG: trailing bytes");
    return d;
}

TrailModifier::TrailModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const TrailDef> def)
    : obj::Modifier(obj::kComponentTrail, fileKey, objectKey), def_(std::move(def)) {}

std::unique_ptr<TrailModifier> TrailModifier::load(const big::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: not in archives", key));
    return std::make_unique<TrailModifier>(key, objectKey,
        std::make_shared<const TrailDef>(parseTrail(res::Resource(std::move(*bytes)))));
}

std::unique_ptr<obj::Modifier> TrailModifier::copy() const {
    auto m = std::make_unique<TrailModifier>(fileKey(), objectKey(), def_);
    m->setId(id());
    return m;
}

void TrailModifier::enterWorld() {
    const obj::GameObject* o = owner();
    if (!o || !points_.empty()) return;
    const core::Vec3 p{o->matrix.m[12], o->matrix.m[13], o->matrix.m[14]};
    points_.assign(def_->history, p);
    alpha_.assign(def_->history, 0.0f);
    alpha_.back() = 1.0f;
}

void TrailModifier::stateChange(u32 flags) {
    const obj::GameObject* o = owner();
    if (!o || !(flags & 1)) return;
    registered_ = rendered() && (o->flags & obj::GameObject::kFlagVisuals) && !points_.empty();
    sectors_ = registered_ ? o->sectors : SectorList{};
}

void TrailModifier::zd_RenderUpdate(f32 dt) {
    if (!registered_ || points_.empty()) return;
    const obj::GameObject* o = owner();
    const core::Vec3 p{o->matrix.m[12], o->matrix.m[13], o->matrix.m[14]};
    clock_ += std::max(0.0f, dt);
    if (def_->flags & 0x80)
        for (f32& a : alpha_) a = std::max(0.0f, a - std::max(0.0f, dt));  // +0x58 default fade rate [I]
    // 0x543F40: the current ring entry follows the object every render update; the ring advances
    // after the interval. A short-lived bullet still leaves a segment from its spawn point.
    if (clock_ >= std::max(def_->interval, 0.0005f)) {
        clock_ = 0;
        std::rotate(points_.begin(), points_.begin() + 1, points_.end());
        std::rotate(alpha_.begin(), alpha_.begin() + 1, alpha_.end());
    }
    points_.back() = p;
    alpha_.back() = 1.0f;
}

TrailItem TrailModifier::item() const { return {this}; }

}  // namespace k3d
