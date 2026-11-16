#include "Particles/ParticleNatives.h"

#include "Objects/modifier.h"
#include "Particles/ParticleModifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

namespace LyN::Particles {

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
