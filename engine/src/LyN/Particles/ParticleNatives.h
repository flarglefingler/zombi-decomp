#pragma once

#include "Abi/Handles.h"
#include "Particles/ParticleSystem.h"

// The PAR_* natives (the AI registry's, registered per PAR modifier class by 0x7EEA90) and the
// sub-systems' setter and getter they and the PAR modifier reach. A sub-FX handle is a
// sub-system, as MDF_Geti(0x33) gives it (Particles/ParticleModifier.h): here its emitter. docs/formats/vfx.md,
// Systems on run-time objects.
namespace LyN::Script {
class Registry;
}

namespace LyN::Particles {

// 0x84A950 (thiscall on the sub-system): a parameter set, `index` its index. 0x38 visible (element
// flag 1, 0x7E9A20), 0x3A emitting (flag 4: on, with the generator's restart 0x490420 when it was
// off; off: cleared, 0x7E96E0), 0x3D stop (flag 4 cleared and the stop request 8 set: the emitter's
// emission ends and it dies with its last particle), 0x3E flag 0x400 (0x7E95E0, whose clear tests
// the flag clear: a no-op). The flags go through the render command queue (0x490C60 ->
// 0x477AF0), which runs at the next render's start, before the steps: here at once. [I] 3
// (0x4D36F0), 0x3C (command 0x100C01 type 6) and the generator's own parameters (0x48FB50, every
// other) aren't traced; the restart (command 0x100C01 type 0) is taken as the emission's state
// back to its start.
void subFxSeti(Emitter& e, u32 param, i64 index, i64 value);

// 0x84A030: a parameter read. 1 the speed type (+0x58), 3 and 4 the PARFlags (+0x274), 6 the phase
// count (+0x278), 7 the orientation (+0x60), 8 the burst count (+0x1D2), 9 the render type (+0x5C),
// 0xB / 0xC / 0xD element flags 1 / 2 / 4, 0xE the emission over without particles or dead, 0xF
// element flag 0x400, 0x3F its ID (+8; jump table 0x84A498 slot 16 -> 0x84A422).
// [I] 0 (the shape byte +0x45), 2, 5, 10, 0x11..0x16 aren't
// mirrored: 0.
i64 subFxGeti(const Emitter& e, u32 param, i64 index);

// 2645, 0x7ED360: every sub-system of the PAR modifier is dead (state 5); true without any
i64 PAR_AreAllSubFXDead(MDF* par);
i64 PAR_NumActiveGet(MDF* par);

// 1213, 0x7EE810: the sub-FX setter on a handle (nothing for 0)
// 0x7EE6B0 -> 0x4E9A30: parameter 0x1E changes the generator's live frequency factor.
void PAR_SubFX_Setf(i64 subFx, i64 param, i64 index, f32 value);
void PAR_SubFX_Seti(i64 subFx, i64 param, i64 index, i64 value);

// 1210, 0x7EE3F0: the sub-FX getter on a handle (0 for 0)
i64 PAR_SubFX_Geti(i64 subFx, i64 param, i64 index);

// PAR_SubFX_Seti and PAR_ResetOldMatrix's stack wrappers, which the PAR component's interface 10
// registers for the scripts (0x7EEA90: 0x0064000A, 0x0010000A); a sub-FX is MDF_Geti's token
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Particles
