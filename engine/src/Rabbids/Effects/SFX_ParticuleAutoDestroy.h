#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::SFX_ParticuleAutoDestroy (hash 0x2EB5C458, size 0x108, registration 0x10120670,
// constructor 0x1011F7A0, vtable 0x1032BEE8; base rabbids::AIRoot): the AI of an effect object, a
// kit's template (_kit_VFX_characters, _kit_VFX_weapons) the gamecode duplicates (the Puppet's
// 0x102728D0, the SFX manager's 0x1028E430). It lists its object's particle systems at its start
// and destroys the copy once they're all dead and its timers are out. docs/gameplay/gore.md 2.3.
namespace Rabbids {

class SFX_ParticuleAutoDestroy final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SFX_ParticuleAutoDestroy";

    // The states (+0x100): the constructor's 5 (stopped), the start's 4 (waiting m_TimeToStart) or
    // 1, then 3 (alive), 2 (decaying), 1 (ending: the copy destroyed), 0 (done)
    enum State : i32 { kDone = 0, kEnding = 1, kDecaying = 2, kAlive = 3, kWaiting = 4, kStopped = 5 };

    explicit SFX_ParticuleAutoDestroy(const reflx::View& values);

    // vt+0x14 (0x10120470): the retirement flag (+0x65) cleared and BeforeDestroy_CB hooked on its own
    // AI modifier (0x1000B280, id 0xDFFFF): the projector released at once when the object goes
    // (0x1011F6E0 -> 0x1011FDC0)
    void init() override;

    // vt+0x18 (0x1011FF80): its object's particle systems listed (OBJ_MdfCountGetByType 10,
    // OBJ_MDFGet), the start's sound played (m_SfxType 100: item 0x1E, 101: 0x1F, any other but -1:
    // 0) on its object, its projector when it has a texture (projectorMake), then state 4
    // with the timer m_TimeToStart (at least 0), or 1 with neither systems nor a projector; the
    // sound helper initialised on the object's kits (0x10039B30) after the play (known-bugs.md #62:
    // the play finds no kit)
    void start() override;

    // vt+0x1C (AIRoot's 0x10251910): vt+0x48 (0x1011FB40, update()); vt+0x4C and vt+0x50 do nothing
    void update(f32 dt) override { autoDestroyUpdate(dt); }

    // 0x1011FDF0: m_CanBeDestroyed set; with `stop`, every listed system's sub-systems stopped
    // (MDF_Geti 0x32, MDF_Seti 0x3D)
    void canBeDestroyedSet(bool canBeDestroyed, bool stop);

    // 0x1011FE80: the sub-systems of every particle system emitting or not (PAR_SubFX_Seti 0x3A),
    // when it changes (+0xEC, 1 at the start)
    void subFxActiveSet(bool on);

    // 0x1011FDC0: the projector released at once (Interface vt+0x10(handle, 1))
    void projectorRelease();

    // +0x65: retired by the SFX manager's cap (0x1028ECC0): its decay runs
    void retiredSet() { retired_ = true; }

    // +0xD4: the projector's direction, which a zone effect sets on its persistent effects before
    // their start (rabbids::Effect_Explosion, 0x1003F3A0)
    void directionSet(Gear::Vec3 direction) { direction_ = direction; }

    State state() const { return state_; }

private:
    // 0x1011FB40
    void autoDestroyUpdate(f32 dt);

    // 0x1011FF80's projector: its description from m_ProjectedTexture and the object (two draws of
    // the generator: the size, then the roll), made through the projectors' manager (g_Interface
    // vt+0xC), its handle kept (+0xE8)
    void projectorMake();
    void projectorLog(i32 now) const;  // (tools: the release recorded)

    // (tools: every state change recorded for ZOMBI --headless --gore, Rabbids/Effects/CharacterVFX.h)
    void stateSet(State newState);

    // The class's fields (0x10120670; class defaults 46D02661)
    f32 m_TimeToStart = 0.5f;    // +0x30 m_TimeToStart
    f32 m_LifeTime = 0;          // +0x34 m_LifeTime
    f32 m_DecayTime = 0;         // +0x38 m_DecayTime
    i32 m_SfxType = -1;          // +0x3C m_SfxType

    // +0x40 m_ProjectedTexture (rabbids::ProjectedTexture, 0x10120500)
    struct ProjectedTexture {
        bool debug = false;                  // +0 m_Debug
        u32 texture = 0;                     // +4 m_texture (its m_key)
        f32 scaleMin = 0.8f;                 // +8 m_scaleMin
        f32 scaleMax = 2.0f;                 // +0xC m_scaleMax
        f32 zDepth = 10.0f;                  // +0x10 m_zDepth
        Gear::Vec3 offsetLocal{0, 0, 0.1f};  // +0x14 m_offsetLocal
    } projected_;
    bool m_CanBeDestroyed = true;    // +0x60 m_CanBeDestroyed
    bool m_DestroyAfterLife = true;  // +0x64 m_DestroyAfterLife

    bool retired_ = false;                  // +0x65
    SoundKitPlayer sounds_;                 // +0x68
    SoundInstanceList startSound_{{0}, 0};  // +0xC0 (one slot, 0, as the constructor's)
    Gear::Vec3 direction_;                  // +0xD4: the projector's direction (the start's)
    std::vector<MDF*> systems_;             // +0xE0 (their count), +0xF4: the object's PAR modifiers
    f32 timer_ = 0;                         // +0xE4
    i32 projector_ = -1;                    // +0xE8: the projector's handle, -1 none
    bool subFxActive_ = true;               // +0xEC
    State state_ = kStopped;                // +0x100
};

}  // namespace Rabbids
