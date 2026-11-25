#include "Particles/ParticleModifier.h"

#include <utility>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "K3D/SectorItems.h"
#include "Objects/ObjectModifier.h"
#include "Script/Registry.h"
#include "Script/Evaluator.h"

// The PAR modifier of a run-time object (Modifier) and the PAR_* script natives that drive its sub-systems (the
// emitters): subFxSeti / subFxGeti are the sub-systems' setter and getter, PAR_SubFX_Seti / Geti, PAR_NumActiveGet and
// PAR_AreAllSubFXDead the natives on top of them, scrRegister puts the stack wrappers into the script registry.
// Was: ParticleModifier.cpp (the modifier), ParticleNatives.cpp (the PAR_* natives).
// Specified in docs/formats/vfx.md, Systems on run-time objects.

namespace LyN::Particles {

namespace {

// The .par header's flags (mu32_Flags) the modifier's init takes (0x759960 -> 0x63EBC0).
constexpr u32 kHeaderFlagApply = 1;   // bit 0 becomes the modifier's apply flag
constexpr u32 kHeaderFlagRender = 4;  // bit 2 becomes its render flag

// The change flags of vt+0x40 (0x7E9C00).
constexpr u32 kChangeMatrix = 2;        // the object's matrix handed to each sub-system (0x849990)
constexpr u32 kChangeRegistration = 1;  // the item registered or taken out (0x4DCC80)

// The key MDF_Seti / MDF_Geti receive: the parameter in the low 16 bits, the index in the high ones.
constexpr u64 kKeyParamMask = 0xFFFF;
constexpr int kKeyIndexShift = 16;
constexpr u32 kKeyIndexByteMask = 0xFF;  // the getter takes the index as a byte (0x7ECAB0)

// The modifier's own parameters (MDF_Seti 0x7ECF40, MDF_Geti 0x7ECAB0); the others go to the sub-systems.
constexpr u32 kParamSlotCount = 0x32;      // how many sub-system slots (+0x198)
constexpr u32 kParamSubSystem = 0x33;      // the slot's sub-system (+0x2C[index]), as the sub-FX handle
constexpr u32 kParamFindById = 0x34;       // the first sub-system with the requested ID (0x75A0A0)
constexpr u32 kParamSelected = 0x35;       // the selected sub-system (+0x30: none)
constexpr u32 kParamSelectedId = 0x36;     // the selected one's +8 (-1 without)
constexpr u32 kParamSelectedSlot = 0x37;   // the selected one's slot (-1 without)
constexpr u32 kParamAllAnswer = 0x3B;  // [I] whether every sub-system answers it (the sub-FX getter has no such case)

// The sub-systems' setter (0x84A950): the parameters that are traced.
constexpr u32 kSetVisible = 0x38;  // element flag 1 (0x7E9A20)
constexpr u32 kSetEmitting = 0x3A;  // element flag 4: on or off (0x7E96E0)
constexpr u32 kSetStop = 0x3D;  // flag 4 cleared and the stop request 8 set
constexpr u32 kSetFlag400 = 0x3E;  // element flag 0x400 (0x7E95E0)

// The sub-systems' getter (0x84A030): the parameters that are traced.
constexpr u32 kGetSpeedType = 1;  // +0x58
constexpr u32 kGetParFlagsA = 3;  // the PARFlags (+0x274)
constexpr u32 kGetParFlagsB = 4;  // the PARFlags again
constexpr u32 kGetPhaseCount = 6;  // +0x278
constexpr u32 kGetOrientation = 7;  // +0x60
constexpr u32 kGetBurstCount = 8;  // +0x1D2
constexpr u32 kGetRenderType = 9;  // +0x5C
constexpr u32 kGetVisible = 0xB;  // element flag 1
constexpr u32 kGetUpdated = 0xC;  // element flag 2
constexpr u32 kGetEmitting = 0xD;  // element flag 4
constexpr u32 kGetEmissionOver = 0xE;  // the emission over without particles, or dead
constexpr u32 kGetFlag400 = 0xF;  // element flag 0x400
constexpr u32 kGetId = 0x3F;  // the ID (+8; jump table 0x84A498 slot 16 -> 0x84A422)

// PAR_SubFX_Setf (0x7EE6B0 -> 0x4E9A30): the one parameter it changes.
constexpr i64 kSetfParamMask = 0xFFFF;
constexpr i64 kSetfFrequencyFactor = 0x1E;  // the generator's live frequency factor (+0x38)

// The matrix's translation (indices 12..14 of the 16 floats), which PAR_ResetOldMatrix copies (0x4DCAF0).
constexpr int kTranslationIndex = 12;

// The AI natives the PAR component's interface 10 registers (0x7EEA90).
constexpr u32 kNativeSubFxSeti = 0x0064000A;  // PAR_SubFX_Seti's stack wrapper (0x7EE6F0 -> 0x7EE810)
constexpr u32 kNativeResetOldMatrix = 0x0010000A;  // PAR_ResetOldMatrix's (0x7EDD30 -> 0x7EDE40)

}  // namespace

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const ParticleSystemDef> def)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), def_(std::move(def)) {
    // 0x759960 -> 0x63EBC0: header bit 0 becomes apply, bit 2 render.
    // The particle item (+0x40) is its own update callback's owner (+0x70/+0x98,
    // 0x4DC540). 0x759960/0x759680 put it in the 0x48D630 update list only
    // while both the modifier and its owner apply.
    appliedSet((def_->modifierFlags & kHeaderFlagApply) != 0);
    renderedSet((def_->modifierFlags & kHeaderFlagRender) != 0);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 parKey, u32 objectKey) {
    auto bytes = library.read(parKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", parKey));
    auto def =
        std::make_shared<const ParticleSystemDef>(parseParticleSystem(LyN::Resource::Resource(std::move(*bytes))));

    return std::make_unique<Modifier>(parKey, objectKey, std::move(def));
}

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto duplicate = std::make_unique<Modifier>(fileKey(), objectKey(), def_);
    duplicate->setId(id());
    return duplicate;
}

void Modifier::enterWorld() {
    LyN::Objects::GameObject* object = owner();
    if (!object || system_) return;
    LyN::World::Objects& world = object->world();
    system_ = std::make_unique<ParticleSystem>(systemMake(*def_, objectKey(), fileKey(), object->matrix, world.assets(),
                                                          world.emitterDefs(), false, world.particleSeed()));
}

void Modifier::stateChange(u32 changes) {
    // 0x7E9C00
    const LyN::Objects::GameObject* object = owner();
    if (!object) return;
    if ((changes & kChangeMatrix) && system_) systemPlace(*system_, object->matrix);  // 0x849990 on each, 0x4C2B90
    if (changes & kChangeRegistration) {
        // 0x4DCC80(registered, the object's sectors +0x3C, their count +0x4C)
        const bool show = (object->flags & LyN::Objects::GameObject::kFlagVisuals) != 0 && rendered();
        registered_ = show && system_ != nullptr;
        sectors_ = registered_ ? object->sectors : LyN::K3D::SectorList{};
        LyN::K3D::SectorItems::show(object->world().sectors(), LyN::K3D::sectorItemKey(objectKey(), fileKey()),
                                    LyN::K3D::kItemViewDistance, object->sectors, registered_);
    }
}

void Modifier::renderUpdate(f32 dt) {
    if (!registered_ || !system_ || !applied()) return;
    const LyN::Objects::GameObject* object = owner();
    if (!object || !(object->control & LyN::Objects::GameObject::kControlApplied)) return;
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
    LyN::Objects::GameObject* object = owner();
    if (!object || !object->world().objectActive(*object)) return;
    const auto data = object->world().assets().particleVolume(fileKey());
    if (!data) return;
    boxed_ = true;
    volume_ = boxVolume(data->box);  // 0x538730, then 0x538C70's vt+4 (0xB6FCC0)

    // the item's volume object, which its sort and cull read, and its mesh items'
    if (system_) system_->volume = volume_;
    object->modifierVolumeChanged(*this);
}

void Modifier::seti(u64 key, i64 value) {
    // 0x7ECF40
    if (!system_ || def_->slotCount == 0) return;
    const u32 param = u32(key & kKeyParamMask);
    const i64 index = i64(key >> kKeyIndexShift);
    if (param >= kParamSlotCount && param <= kParamSelectedSlot)
        return;  // the modifier's own: 0x32..0x34 nothing, [I] 0x35..0x37
    for (Emitter& emitter : system_->emitters) subFxSeti(emitter, param, index, value);
}

i64 Modifier::geti(u64 key) const {
    // 0x7ECAB0
    if (def_->slotCount == 0) return 0;
    const u32 param = u32(key & kKeyParamMask);
    const u32 index = u32(key >> kKeyIndexShift) & kKeyIndexByteMask;  // (a byte)

    switch (param) {
        case kParamSlotCount:
            return def_->slotCount;  // +0x198
        case kParamSubSystem:  // +0x2C[index]
            if (system_) {
                for (const Emitter& emitter : system_->emitters) {
                    if (emitter.element.slot == index) return i64(reinterpret_cast<intptr_t>(&emitter));
                }
            }

            return 0;
        case kParamFindById:  // 0x75A0A0: first sub-system whose +8 ID equals index
            if (system_) {
                for (const Emitter& emitter : system_->emitters) {
                    if (emitter.element.id == index) return i64(reinterpret_cast<intptr_t>(&emitter));
                }
            }

            return 0;
        case kParamSelected:
            return 0;  // +0x30: no sub-system is selected
        case kParamSelectedId:
            return -1;  // the selected one's +8, -1 without
        case kParamSelectedSlot:
            return -1;  // its slot, -1 without
        case kParamAllAnswer:
            return 0;  // [I] every sub-system's 0x3B (0x84A030 has no such case: 0)
        default:
            break;
    }

    if (!system_ || system_->emitters.empty()) return 0;

    // (+0x30 null: the first slot's sub-system, when it has one)
    const Emitter& first = system_->emitters.front();
    return first.element.slot == 0 ? subFxGeti(first, param, i64(key >> kKeyIndexShift)) : 0;
}

void Modifier::globalSizeScale(f32 factor) {
    if (system_) system_->globalSize = system_->globalSize * factor;
}

void Modifier::emittingSet(bool on) {
    if (!system_) return;
    for (Emitter& emitter : system_->emitters) subFxSeti(emitter, kSetEmitting, 0, on ? 1 : 0);  // 0x7E96E0(on)
}

bool Modifier::allDead() const {
    if (!system_) return true;
    for (const Emitter& emitter : system_->emitters) {
        if (!emitterDead(emitter)) return false;
    }

    return true;
}

void Modifier::resetOldMatrix() {
    // 0x4DCB80 queues 0x200C01/0 with the particle item's current position.
    // Its consumer 0x4DCAF0 copies precisely twelve bytes to item +0x178: the
    // old position, leaving the old orientation alone. The host's previous
    // transform is steppedMatrix, whose translation occupies indices 12..14.
    if (!system_) return;
    system_->previousPosition = system_->position;  // the item's +0x178 (0x4DCAF0), the object's position
    for (Emitter& emitter : system_->emitters) {
        for (int axis = 0; axis < 3; ++axis) {
            emitter.steppedMatrix.m[kTranslationIndex + axis] = emitter.matrix.m[kTranslationIndex + axis];
        }
    }
}

namespace {
Emitter* emitterOf(i64 subFx) { return reinterpret_cast<Emitter*>(static_cast<intptr_t>(subFx)); }
}  // namespace

void subFxSeti(Emitter& emitter, u32 param, i64 index, i64 value) {
    (void)index;
    u32& flags = emitter.element.flags;  // the sub-system's run-time flags (+0x54C)
    switch (param) {
        case kSetVisible:  // 0x7E9A20(value != 0, 0): the visible bit
            flags = value != 0 ? (flags | ElementFlags::kVisible) : (flags & ~ElementFlags::kVisible);
            break;
        case kSetEmitting:  // 0x7E96E0(value != 0)
            if (value == 1) {
                if (!(flags & ElementFlags::kEmitting)) {
                    // 0x490420: [I] the generator's restart (command 0x100C01 type 0, not traced)
                    emitter.state = Emitter::kStateIdle;
                    emitter.age = 0;
                    emitter.emitAge = 0;
                    emitter.accumulator = 0;
                    emitter.spawned = 0;
                    flags |= ElementFlags::kEmitting;  // 0x490C60(4, 0)
                }
            } else if (flags & ElementFlags::kEmitting) {
                flags &= ~ElementFlags::kEmitting;  // 0x490C60(0, 4)
            }

            break;
        case kSetStop:  // 0x7E96E0(0), then 0x490C60(8, 0)
            flags &= ~ElementFlags::kEmitting;
            flags |= ElementFlags::kStopRequested;
            break;
        case kSetFlag400:  // 0x7E95E0(value): set when clear; the clear also tests the flag clear (a no-op)
            if (value == 1) {
                if (!(flags & ElementFlags::kFlag400)) flags |= ElementFlags::kFlag400;
            } else if (!(flags & ElementFlags::kFlag400)) {
                flags &= ~ElementFlags::kFlag400;
            }

            break;
        default:  // [I] 3, 0x3C and the generator's own setter (0x48FB50) aren't traced
            break;
    }
}

i64 subFxGeti(const Emitter& emitter, u32 param, i64 index) {
    (void)index;
    const EmitterDef& def = *emitter.def;
    const u32 flags = emitter.element.flags;

    switch (param) {
        case kGetSpeedType:
            return def.speedType;
        case kGetParFlagsA:
        case kGetParFlagsB:
            return def.parFlags;
        case kGetPhaseCount:
            return i64(def.phases.size());
        case kGetOrientation:
            return def.orientation;
        case kGetBurstCount:
            return def.burstCount;
        case kGetRenderType:
            return def.renderType;
        case kGetVisible:
            return (flags & ElementFlags::kVisible) != 0;
        case kGetUpdated:
            return (flags & ElementFlags::kUpdated) != 0;
        case kGetEmitting:
            return (flags & ElementFlags::kEmitting) != 0;
        case kGetEmissionOver:
            return (emitter.particles.empty() && emitter.state == Emitter::kStateEmissionOver) ||
                   emitter.state == Emitter::kStateDead;
        case kGetFlag400:
            return (flags & ElementFlags::kFlag400) != 0;

        // 0x84A030: key 0x3F uses jump-table slot 16 at 0x84A498, which lands at
        // 0x84A422 (the byte at emitter +8). Ghidra's truncated switch labels this
        // as case 0x10, but key 0x10 actually takes the default slot 23.
        case kGetId:
            return emitter.element.id;
        default:
            return 0;  // [I] 0, 2, 5, 10, 0x11..0x16
    }
}

i64 PAR_NumActiveGet(MDF* par) {
    // 0x7EDB00: a missing first slot returns zero even if later slots have particles.
    Modifier* modifier = LyN::Objects::modifierOf<Modifier>(par, kComponent);
    if (!modifier || !modifier->system() || !modifier->geti(kParamSubSystem)) return 0;
    i32 count = 0;
    for (const Emitter& emitter : modifier->system()->emitters) count += i32(emitter.particles.size());

    return count;
}

i64 PAR_AreAllSubFXDead(MDF* par) {
    const Modifier* modifier = LyN::Objects::modifierOf<Modifier>(par, kComponent);
    return !modifier || modifier->allDead() ? 1 : 0;
}

void PAR_SubFX_Setf(i64 subFx, i64 param, i64, f32 value) {
    // 0x7EE6B0 -> 0x84A7E0 queues 0x200C01/3. 0x490B50 dispatches
    // 0x4E9A30, which writes +0x38 for parameter 0x1E. [I, T42] As with
    // the PAR flags, the host applies the write before its particle step.
    if ((param & kSetfParamMask) == kSetfFrequencyFactor) {
        if (Emitter* emitter = emitterOf(subFx)) emitter->element.freqFactor = value;
    }
}

void PAR_SubFX_Seti(i64 subFx, i64 param, i64 index, i64 value) {
    // 0x7EE810 -> 0x84A950. (The DLL passes a 32-bit sub-system pointer sign-extended; here the
    // handle is the 64-bit pointer MDF_Geti gave.)
    if (Emitter* emitter = emitterOf(subFx)) subFxSeti(*emitter, u32(param), index, value);
}

i64 PAR_SubFX_Geti(i64 subFx, i64 param, i64 index) {
    const Emitter* emitter = emitterOf(subFx);
    return emitter ? subFxGeti(*emitter, u32(param), index) : 0;
}

void scrRegister(LyN::Script::Registry& registry) {
    registry.add(
        kNativeSubFxSeti,
        [](LyN::Script::Evaluator& evaluator) {  // 0x7EE6F0 -> 0x7EE810: PAR_SubFX_Seti(subFx, param, index, value)
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return LyN::Script::NativeResult::stop("SCR PAR_SubFX_Seti has no world host");
            const i32 value = i32(evaluator.popWord());
            const i32 index = i32(evaluator.popWord());
            const i32 param = i32(evaluator.popWord());
            const u32 token = evaluator.popWord();

            if (!token) return LyN::Script::NativeResult{};  // 0x7EE810: a null sub-FX does nothing

            // MDF_Geti's token: its emitter, while its PAR modifier still has it
            const auto subFx = environment->subFx(token);
            auto* par = subFx ? dynamic_cast<Modifier*>(environment->modifier(subFx->modifier)) : nullptr;
            if (par && par->system()) {
                for (Emitter& emitter : par->system()->emitters) {
                    if (&emitter == subFx->emitter) {
                        subFxSeti(emitter, u32(param), index, value);  // 0x84A950
                        return LyN::Script::NativeResult{};
                    }
                }
            }

            return LyN::Script::NativeResult::stop("SCR PAR sub-FX handle is unresolved");
        });

    registry.add(kNativeResetOldMatrix,
                 [](LyN::Script::Evaluator& evaluator) {  // 0x7EDD30 -> 0x7EDE40: PAR_ResetOldMatrix
                     LyN::Script::Environment* environment = evaluator.environment();
                     if (!environment)
                         return LyN::Script::NativeResult::stop("SCR PAR_ResetOldMatrix has no world host");
                     auto* par = dynamic_cast<Modifier*>(environment->modifier(evaluator.takeModifier()));
                     if (!par) return LyN::Script::NativeResult::stop("SCR PAR modifier is unresolved");
                     par->resetOldMatrix();

                     return LyN::Script::NativeResult{};
                 });
}

}  // namespace LyN::Particles
