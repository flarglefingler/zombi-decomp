#include "Particles/ParticleModifier.h"

#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "Objects/modifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

// ParticleModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ParticleModifier.cpp               (no class of its own)
//   ParticleNatives.cpp                (no class of its own)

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

namespace {
Emitter* emitterOf(i64 subFx) { return reinterpret_cast<Emitter*>(static_cast<intptr_t>(subFx)); }
}  // namespace

void subFxSeti(Emitter& e, u32 param, i64 index, i64 value) {
    (void)index;
    u32& flags = e.element.flags;  // the sub-system's run-time flags (+0x54C)
    switch (param) {
        case 0x38:  // 0x7E9A20(value != 0, 0): the visible bit
            flags = value != 0 ? (flags | ElementFlags::kVisible) : (flags & ~ElementFlags::kVisible);
            break;
        case 0x3A:  // 0x7E96E0(value != 0)
            if (value == 1) {
                if (!(flags & ElementFlags::kEmitting)) {
                    // 0x490420: [I] the generator's restart (command 0x100C01 type 0, not traced)
                    e.state = 0;
                    e.age = 0;
                    e.emitAge = 0;
                    e.accumulator = 0;
                    e.spawned = 0;
                    flags |= ElementFlags::kEmitting;  // 0x490C60(4, 0)
                }
            } else if (flags & ElementFlags::kEmitting) {
                flags &= ~ElementFlags::kEmitting;  // 0x490C60(0, 4)
            }

            break;
        case 0x3D:  // 0x7E96E0(0), then 0x490C60(8, 0)
            flags &= ~ElementFlags::kEmitting;
            flags |= ElementFlags::kStopRequested;
            break;
        case 0x3E:  // 0x7E95E0(value): set when clear; the clear also tests the flag clear (a no-op)
            if (value == 1) {
                if (!(flags & 0x400)) flags |= 0x400;
            } else if (!(flags & 0x400)) {
                flags &= ~0x400u;
            }

            break;
        default:  // [I] 3, 0x3C and the generator's own setter (0x48FB50) aren't traced
            break;
    }
}

i64 subFxGeti(const Emitter& e, u32 param, i64 index) {
    (void)index;
    const EmitterDef& d = *e.def;
    const u32 flags = e.element.flags;

    switch (param) {
        case 1:
            return d.speedType;
        case 3:
        case 4:
            return d.parFlags;
        case 6:
            return i64(d.phases.size());
        case 7:
            return d.orientation;
        case 8:
            return d.burstCount;
        case 9:
            return d.renderType;
        case 0xB:
            return (flags & 1) != 0;
        case 0xC:
            return (flags & 2) != 0;
        case 0xD:
            return (flags & 4) != 0;
        case 0xE:
            return (e.particles.empty() && e.state == 4) || e.state == 5;
        case 0xF:
            return (flags & 0x400) != 0;

        // 0x84A030: key 0x3F uses jump-table slot 16 at 0x84A498, which lands at
        // 0x84A422 (the byte at emitter +8). Ghidra's truncated switch labels this
        // as case 0x10, but key 0x10 actually takes the default slot 23.
        case 0x3F:
            return e.element.id;
        default:
            return 0;  // [I] 0, 2, 5, 10, 0x11..0x16
    }
}

i64 PAR_NumActiveGet(MDF* par) {
    // 0x7EDB00: a missing first slot returns zero even if later slots have particles.
    Modifier* m = LyN::Objects::modifierOf<Modifier>(par, kComponent);
    if (!m || !m->system() || !m->geti(0x33)) return 0;
    i32 count = 0;
    for (const Emitter& e : m->system()->emitters) count += i32(e.particles.size());

    return count;
}

i64 PAR_AreAllSubFXDead(MDF* par) {
    const Modifier* m = LyN::Objects::modifierOf<Modifier>(par, kComponent);
    return !m || m->allDead() ? 1 : 0;
}

void PAR_SubFX_Setf(i64 subFx, i64 param, i64, f32 value) {
    // 0x7EE6B0 -> 0x84A7E0 queues 0x200C01/3. 0x490B50 dispatches
    // 0x4E9A30, which writes +0x38 for parameter 0x1E. [I, T42] As with
    // the PAR flags, the host applies the write before its particle step.
    if ((param & 0xFFFF) == 0x1E)
        if (Emitter* e = emitterOf(subFx)) e->element.freqFactor = value;
}

void PAR_SubFX_Seti(i64 subFx, i64 param, i64 index, i64 value) {
    // 0x7EE810 -> 0x84A950. (The DLL passes a 32-bit sub-system pointer sign-extended; here the
    // handle is the 64-bit pointer MDF_Geti gave.)
    if (Emitter* e = emitterOf(subFx)) subFxSeti(*e, u32(param), index, value);
}

i64 PAR_SubFX_Geti(i64 subFx, i64 param, i64 index) {
    const Emitter* e = emitterOf(subFx);
    return e ? subFxGeti(*e, u32(param), index) : 0;
}

void scrRegister(LyN::Script::Registry& r) {
    r.add(0x0064000A,
          [](LyN::Script::Evaluator& e) {  // 0x7EE6F0 -> 0x7EE810: PAR_SubFX_Seti(subFx, param, index, value)
              LyN::Script::Environment* env = e.environment();
              if (!env) return LyN::Script::NativeResult::stop("SCR PAR_SubFX_Seti has no world host");
              const i32 value = i32(e.popWord());
              const i32 index = i32(e.popWord());
              const i32 param = i32(e.popWord());
              const u32 token = e.popWord();

              if (!token) return LyN::Script::NativeResult{};  // 0x7EE810: a null sub-FX does nothing

        // MDF_Geti's token: its emitter, while its PAR modifier still has it
              const auto subFx = env->subFx(token);
              auto* par = subFx ? dynamic_cast<Modifier*>(env->modifier(subFx->modifier)) : nullptr;
              if (par && par->system())
                  for (Emitter& emitter : par->system()->emitters)
                      if (&emitter == subFx->emitter) {
                          subFxSeti(emitter, u32(param), index, value);  // 0x84A950
                          return LyN::Script::NativeResult{};
                      }

              return LyN::Script::NativeResult::stop("SCR PAR sub-FX handle is unresolved");
          });

    r.add(0x0010000A, [](LyN::Script::Evaluator& e) {  // 0x7EDD30 -> 0x7EDE40: PAR_ResetOldMatrix
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR PAR_ResetOldMatrix has no world host");
        auto* par = dynamic_cast<Modifier*>(env->modifier(e.takeModifier()));
        if (!par) return LyN::Script::NativeResult::stop("SCR PAR modifier is unresolved");
        par->resetOldMatrix();

        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Particles
