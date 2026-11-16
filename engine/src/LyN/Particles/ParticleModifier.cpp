#include "Particles/ParticleModifier.h"

#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Particles/ParticleNatives.h"
#include "World/Objects.h"

namespace LyN::Particles {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const ParticleSystemDef> def)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), def_(std::move(def)) {
    // 0x759960 -> 0x63EBC0: header bit 0 becomes apply, bit 2 render.
    // The particle item (+0x40) is its own update callback's owner (+0x70/+0x98,
    // 0x4DC540). 0x759960/0x759680 put it in the 0x48D630 update list only
    // while both the modifier and its owner apply.
    appliedSet((def_->modifierFlags & 1) != 0);
    renderedSet((def_->modifierFlags & 4) != 0);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 parKey, u32 objectKey) {
    auto bytes = library.read(parKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", parKey));
    auto def =
        std::make_shared<const ParticleSystemDef>(parseParticleSystem(LyN::Resource::Resource(std::move(*bytes))));
    return std::make_unique<Modifier>(parKey, objectKey, std::move(def));
}

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto m = std::make_unique<Modifier>(fileKey(), objectKey(), def_);
    m->setId(id());
    return m;
}

void Modifier::enterWorld() {
    LyN::Objects::GameObject* o = owner();
    if (!o || system_) return;
    LyN::World::Objects& world = o->world();
    system_ = std::make_unique<ParticleSystem>(systemMake(*def_, objectKey(), fileKey(), o->matrix, world.assets(),
                                                          world.emitterDefs(), false, world.particleSeed()));
}

void Modifier::stateChange(u32 changes) {
    // 0x7E9C00
    const LyN::Objects::GameObject* o = owner();
    if (!o) return;
    if ((changes & 2) && system_) systemPlace(*system_, o->matrix);  // 0x849990 on each, 0x4C2B90
    if (changes & 1) {
        // 0x4DCC80(registered, the object's sectors +0x3C, their count +0x4C)
        const bool show = (o->flags & LyN::Objects::GameObject::kFlagVisuals) != 0 && rendered();
        registered_ = show && system_ != nullptr;
        sectors_ = registered_ ? o->sectors : LyN::K3D::SectorList{};
    }
}

void Modifier::renderUpdate(f32 dt) {
    if (!registered_ || !system_ || !applied()) return;
    const LyN::Objects::GameObject* o = owner();
    if (!o || !(o->control & LyN::Objects::GameObject::kControlApplied)) return;
    if (!started_) {
        // [I] The first update: its prewarm (mf32_SimTimeInit, in steps of at most 1/30 s), as the
        // scene's systems have theirs at the load
        started_ = true;
        systemPrewarm(*system_, ParticleWorld::kStep);
    }

    if (dt > 0.0f) systemStep(*system_, dt);
}

void Modifier::prepare() {
    // 0x63D8B0 -> vt+0x3C (0x7E9B60), for an object the gate (0x602FE0) passes (0x63B9C0: the object's sectors
    // active, its applied bit 0x400 without 0x20000000)
    if (boxed_ || !applied()) return;
    LyN::Objects::GameObject* o = owner();
    if (!o || !o->world().objectActive(*o)) return;
    const auto data = o->world().assets().particleVolume(fileKey());
    if (!data) return;
    boxed_ = true;
    volume_ = boxVolume(data->box);  // 0x538730, then 0x538C70's vt+4 (0xB6FCC0)

    // the item's volume object, which its sort and cull read, and its mesh items'
    if (system_) system_->volume = volume_;
    o->modifierVolumeChanged(*this);
}

void Modifier::seti(u64 key, i64 value) {
    // 0x7ECF40
    if (!system_ || def_->slotCount == 0) return;
    const u32 param = u32(key & 0xFFFF);
    const i64 index = i64(key >> 16);
    if (param >= 0x32 && param <= 0x37) return;  // the modifier's own: 0x32..0x34 nothing, [I] 0x35..0x37
    for (Emitter& e : system_->emitters) subFxSeti(e, param, index, value);
}

i64 Modifier::geti(u64 key) const {
    // 0x7ECAB0
    if (def_->slotCount == 0) return 0;
    const u32 param = u32(key & 0xFFFF);
    const u32 index = u32(key >> 16) & 0xFF;  // (a byte)

    switch (param) {
        case 0x32:
            return def_->slotCount;  // +0x198
        case 0x33:                          // +0x2C[index]
            if (system_)
                for (const Emitter& e : system_->emitters)
                    if (e.element.slot == index) return i64(reinterpret_cast<intptr_t>(&e));
            return 0;
        case 0x34:                          // 0x75A0A0: first sub-system whose +8 ID equals index
            if (system_)
                for (const Emitter& e : system_->emitters)
                    if (e.element.id == index) return i64(reinterpret_cast<intptr_t>(&e));
            return 0;
        case 0x35:
            return 0;   // +0x30: no sub-system is selected
        case 0x36:
            return -1;  // the selected one's +8, -1 without
        case 0x37:
            return -1;  // its slot, -1 without
        case 0x3B:
            return 0;   // [I] every sub-system's 0x3B (0x84A030 has no such case: 0)
        default:
            break;
    }

    if (!system_ || system_->emitters.empty()) return 0;

    // (+0x30 null: the first slot's sub-system, when it has one)
    const Emitter& first = system_->emitters.front();
    return first.element.slot == 0 ? subFxGeti(first, param, i64(key >> 16)) : 0;
}

void Modifier::globalSizeScale(f32 k) {
    if (system_) system_->globalSize = system_->globalSize * k;
}

void Modifier::emittingSet(bool on) {
    if (!system_) return;
    for (Emitter& e : system_->emitters) subFxSeti(e, 0x3A, 0, on ? 1 : 0);  // 0x7E96E0(on)
}

bool Modifier::allDead() const {
    if (!system_) return true;
    for (const Emitter& e : system_->emitters)
        if (!emitterDead(e)) return false;
    return true;
}

void Modifier::resetOldMatrix() {
    // 0x4DCB80 queues 0x200C01/0 with the particle item's current position.
    // Its consumer 0x4DCAF0 copies precisely twelve bytes to item +0x178: the
    // old position, leaving the old orientation alone. The host's previous
    // transform is steppedMatrix, whose translation occupies indices 12..14.
    if (!system_) return;
    for (Emitter& e : system_->emitters)
        for (int axis = 0; axis < 3; ++axis) e.steppedMatrix.m[12 + axis] = e.matrix.m[12 + axis];
}

}  // namespace LyN::Particles
