#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::K3D {
class MatAnimInstance;
}
namespace LyN::Objects {
class GameObject;
class Modifier;
}  // namespace LyN::Objects
namespace LyN::World {
class Objects;
}
namespace LyN::Particles {
struct Emitter;
}

// The world an SCR evaluation's natives act on: the running SCR modifier the frame's "me" slot
// holds (+0x24014, 0x639550; none for an event's script, 0x839450), and the 32-bit words that
// stand in the bytecode for the PC's pointers [I, T108]: objects (shipped keys or the world's
// tokens, wor::Objects::scrObject), modifiers (even handles, checked against their owner's
// serial and its modifier list before use), material animation instances (weak), particle
// sub-effects and the visual materials STR_MaterialSet takes.
namespace LyN::Script {

class Environment {
public:
    explicit Environment(LyN::World::Objects& world, LyN::Objects::Modifier* script = nullptr);

    LyN::World::Objects& world() { return world_; }

    // +0x24014's handle while that SCR modifier lives (SCR_MdfMe), none without one
    std::optional<u32> script();
    LyN::Objects::Modifier* scriptModifier() const { return script_; }

    // The running or another SCR modifier's live variables (+0x104)
    std::vector<u8>* scriptGlobals(u32 handle);

    // 0x639690's section gate: the sector's active count is zero
    bool sectionInactive(u16 sector) const;

    // An object word, shipped key or token, taking a placed object in on demand (T22)
    LyN::Objects::GameObject* object(u32 keyOrToken);

    // 0x66E120 -> 0x606D50: a live object serial (the DLL's OBJ_ObjRefGet result) to its SCR word;
    // 0 for none or a destroyed one
    std::optional<u32> objectRef(u32 serial);
    LyN::Objects::Modifier* modifier(u32 handle) const;
    u32 handle(LyN::Objects::Modifier* modifier);

    // 0x66E140: an ultramdf word, a handle or a packed reference (bit 0; bits 17..31 the component
    // type, 1..15 its ordinal, bit 16 the main world rather than the selected object)
    std::optional<u32> modifierRef(u32 reference, u32 selectedObject);

    // MATANIM_CreateInstanceAnim's instances
    u32 animHandle(LyN::K3D::MatAnimInstance* instance);
    std::shared_ptr<LyN::K3D::MatAnimInstance> anim(u32 handle) const;

    // MDF_Geti's PAR sub-effects (0x7ECAB0's pointers), for PAR_SubFX_Seti
    u32 subFxToken(u32 modifierHandle, LyN::Particles::Emitter* emitter);
    struct SubFx {
        u32 modifier = 0;
        LyN::Particles::Emitter* emitter = nullptr;
    };

    std::optional<SubFx> subFx(u32 token) const;

    // VIS_MaterialGet's .mat pointers, for STR_MaterialSet: the visual modifier's handle
    u32 materialToken(u32 visualHandle);
    std::optional<u32> materialVisual(u32 token) const;

private:
    struct Handle {
        u32 ownerSerial = 0;
        LyN::Objects::Modifier* pointer = nullptr;
    };

    u32 nextToken();

    LyN::World::Objects& world_;
    LyN::Objects::Modifier* script_ = nullptr;
    u32 nextHandle_ = 2;
    std::unordered_map<u32, Handle> handles_;
    std::unordered_map<LyN::Objects::Modifier*, u32> reverseHandles_;
    std::unordered_map<u32, std::weak_ptr<LyN::K3D::MatAnimInstance>> animHandles_;
    std::unordered_map<LyN::K3D::MatAnimInstance*, u32> reverseAnimHandles_;
    std::unordered_map<u32, u32> materialTokens_;
    std::unordered_map<u32, SubFx> subFxTokens_;
    std::unordered_map<LyN::Particles::Emitter*, u32> reverseSubFxTokens_;
};

}  // namespace LyN::Script
