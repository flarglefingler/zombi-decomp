#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "K3D/Visibility.h"
#include "Objects/ObjectModifier.h"
#include "Particles/ParticleDefinitions.h"
#include "Particles/ParticleVolume.h"
#include "Particles/ParticleSystem.h"
#include "Abi/Handles.h"

// The PAR modifier of a run-time object and the PAR_* script natives that drive its sub-systems.
//   Modifier        the PAR modifier (component class 10, .par): the sub-systems of an effect object the gamecode
//                   duplicated, registered while its object renders and stepped by the render's update
//   PAR_* natives   the AI registry's PAR functions (PAR_SubFX_Seti / Geti, PAR_AreAllSubFXDead...), with the
//                   sub-systems' setter and getter (subFxSeti, subFxGeti) they and the modifier reach
// Was: ParticleModifier.h / ParticleModifier.cpp (the modifier), ParticleNatives.h / ParticleNatives.cpp (the PAR_*
// natives).
// Specified in docs/formats/vfx.md, Systems on run-time objects.
// (The modifier is not merged with ParticleVolume: ParticleSystem.h includes ParticleVolume.h, and this header
// includes ParticleSystem.h.)

namespace LyN::Particles {

class Modifier;

}  // namespace LyN::Particles

namespace LyN::Script {
class Registry;
}

namespace LyN::Particles {

// The PAR modifier (component class 10, .par; vtable 0xCA44C0) of a run-time object (World/Objects.h):
// its sub-systems (+0x2C, +0x198 of them, one per slot of the .par: the elements, each a
// generator). Its update-list membership follows the object's and modifier's apply flags
// (0x759960 / 0x759680); its render registration follows the visual flags (0x7E9C00). A copy the gamecode duplicates from a kit's template (an
// effect object, rabbids::SFX_ParticuleAutoDestroy) thus starts emitting once the gamecode applies
// and renders it, its elements flagged 0x4 at once, as the scene's self-starting systems do; the
// gamecode stops and restarts its sub-systems (MDF_Seti, PAR_SubFX_Seti: Particles/ParticleModifier.h) and waits
// for them to die (PAR_AreAllSubFXDead). The level's own particle systems are still the scene's
// (vfx::ParticleWorld). docs/formats/vfx.md, Systems on run-time objects.
constexpr u32 kComponent = 10;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const ParticleSystemDef> def);

    // Reads the .par (0x7EA4D0). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 parKey, u32 objectKey);

    // A copy has the .par, not the sub-systems' state.
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // In the world (a copy OBJ_Duplicate made): its sub-systems made from the .par at its object's
    // matrix, every element with a .pam (those without flag 0x4 wait for the gamecode), not stepped
    // until applied and registered.
    void enterWorld() override;

    // vt+0x40 (0x7E9C00): flag 2 the object's matrix handed to each sub-system (0x849990: the
    // emitters' matrices, object × element); flag 1 the item registered while the object shows its
    // visuals (+0x18 & 0x800) and the modifier has its render flag (+0xC & 8), or taken out
    // (0x4DCC80). [I] The modifier's own +0xC bit 0x40, the other way to register, isn't modelled.
    // (Flag 0x20, the sub-systems' vt+0x10 and the item's, isn't mirrored.)
    void stateChange(u32 flags) override;
    void renderChanged(bool) override { stateChange(1); }

    // The K3D render's update of its item (0x538420 -> 0x538480): every sub-system steps by the
    // frame's dt, after a prewarm the first time. [I] The item's update runs for the registered
    // items the render reaches; here every registered one steps once a frame (the headless mode has no
    // render), and the first step's frame (the K3D item's creation) isn't traced.
    void renderUpdate(f32 dt) override;

    // vt+0x3C (0x7E9B60: 0x7596F0 -> 0x538730, then 0x538C70), from the object pass's preparation (0x63D8B0,
    // for a modifier whose flags have 0x2002: its apply flag and the always-set 0x2000, 0x75A120 -> 0x63EBC0;
    // its object applied, 0x602FE0): the item's box is made from the emitters' (Particles/ParticleVolume.h) and
    // handed to the volume object, once (the item's two dirty flags, +0x154 and +0x164, which start set; no
    // other writer is traced, and the box depends only on the file). The gate is the exe's (0x602FE0,
    // wor::Objects::objectActive); the item's own volume object (vfx::ParticleSystem::volume) gets the box too
    // (docs/formats/world.md, Placing objects; deviations.md T350).
    void prepare() override;

    // vt+0x4C (0x7E9BE0: +0xD0): the volume object, a point at the origin until prepared (0xB6EF90), then the
    // item's box; the object places itself by it (obj::GameObject::volumeUpdate)
    std::optional<LyN::K3D::ObjectVolume> volume() const override { return volume_; }

    // vt+0x7C (0x7ECF40, MDF_Seti): the key's low 16 bits the parameter, the high the index.
    // Parameters 0x32..0x37 are the modifier's own (0x32..0x34 do nothing; [I] 0x35..0x37, the
    // selected sub-system's, aren't mirrored); the others go to every sub-system (none is ever
    // selected, +0x30), the sub-FX setter (Particles/ParticleModifier.h, 0x84A950) with the index and value.
    void seti(u64 key, i64 value) override;

    // vt+0x88 (0x7ECAB0, MDF_Geti): 0x32 how many sub-system slots (+0x198), 0x33 the slot's
    // sub-system (+0x2C[index]) as the sub-FX handle PAR_SubFX_Seti / Geti take (0 for an empty
    // slot), 0x35 the selected one (+0x30: none, 0), 0x36 its +8 (-1 without), 0x37 its slot (-1);
    // 0x3B whether every sub-system answers it (the sub-FX getter's 0x3B, 0 here); the others the
    // first sub-system's sub-FX getter. 0x34 finds the first sub-system with the requested
    // emitter ID (0x75A0A0); the on-lens weather path uses IDs 1..6.
    i64 geti(u64 key) const override;

    // PAR_AreAllSubFXDead (0x7ED360): every sub-system's state is 5 (a modifier without any: true)
    bool allDead() const;

    // +0x1AC, the system's global size (the .par's; its particle item's +0x16C, the item being the
    // modifier's +0x40, which each step hands the generators, 0x538480 -> 0x4E6D60), multiplied:
    // MOTION's floating zones size their splash and ripples by the body (0x79C5A0)
    void globalSizeScale(f32 factor);

    // Each sub-system's emission on or off (0x7E96E0 on each of the +0x198 slots' +0x2C entries:
    // 0x79C5A0)
    void emittingSet(bool on);
    bool registered() const { return registered_; }
    ParticleSystem* system() { return system_.get(); }
    const ParticleSystem* system() const { return system_.get(); }

    // PAR_ResetOldMatrix (0x7EDD30 -> 0x7EDE40 -> 0x4DCB80): the particle item's
    // 0x200C01/0 command after moving an effect.
    void resetOldMatrix();

    // The registered item, for the renderer
    ParticleItem item() const { return {system_.get(), sectors_}; }

private:
    std::shared_ptr<const ParticleSystemDef> def_;
    std::unique_ptr<ParticleSystem> system_;
    bool registered_ = false;
    LyN::K3D::SectorList sectors_;                     // the sectors its item is registered in
    LyN::K3D::ObjectVolume volume_ = initialVolume();  // +0xD0's content
    bool boxed_ = false;                               // the item's box handed to it (prepare)
};

// The PAR_* natives (the AI registry's, registered per PAR modifier class by 0x7EEA90) and the
// sub-systems' setter and getter they and the PAR modifier reach. A sub-FX handle is a
// sub-system, as MDF_Geti(0x33) gives it (Particles/ParticleModifier.h): here its emitter. docs/formats/vfx.md,
// Systems on run-time objects.

// 0x84A950 (thiscall on the sub-system): a parameter set, `index` its index. 0x38 visible (element
// flag 1, 0x7E9A20), 0x3A emitting (flag 4: on, with the render command 0x100C01 type 0, which only makes a mesh
// emitter's render items again, 0x490420; off: cleared, 0x7E96E0: no clock or counter is reset, so an emission
// that is over stays over), 0x3D stop (flag 4 cleared and the stop request 8 set: the emitter's
// emission ends and it dies with its last particle), 0x3E flag 0x400 (0x7E95E0, whose clear tests
// the flag clear: a no-op). The flags go through the render command queue (0x490C60 ->
// 0x477AF0), which runs at the next render's start, before the steps: here at once. Not built: 3
// (0x4D36F0), 0x3C (command type 6, the generator's reset 0x48FC60) and the generator's own parameters
// (0x48FB50, parameters 0x66 to 0x69 and 0xC9): no shipped call of the gamecode passes them.
void subFxSeti(Emitter& emitter, u32 param, i64 index, i64 value);

// 0x84A030: a parameter read. 1 the speed type (+0x58), 3 and 4 the PARFlags (+0x274), 6 the phase
// count (+0x278), 7 the orientation (+0x60), 8 the burst count (+0x1D2), 9 the render type (+0x5C),
// 0xB / 0xC / 0xD element flags 1 / 2 / 4, 0xE the emission over without particles or dead, 0xF
// element flag 0x400, 0x3F its ID (+8; jump table 0x84A498 slot 16 -> 0x84A422).
// [I] 0 (the shape byte +0x45), 2, 5, 10, 0x11..0x16 aren't
// mirrored: 0.
i64 subFxGeti(const Emitter& emitter, u32 param, i64 index);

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
