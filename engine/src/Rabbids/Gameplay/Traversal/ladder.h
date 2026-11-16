#pragma once

#include <memory>

#include "Abi/ai_model.h"
#include "Rabbids/Gameplay/Interactive/interactive_callback.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Triggers/trigger.h"

// rabbids::Ladder (hash 0x56D75758, size 0x688, registration 0x101757B0, constructor 0x10174AB0,
// vtable 0x10333940; base rabbids::AIBasic; GPE_Ladder_*.obj, 37 in the game): a ladder with two
// embedded interactive callbacks, the bottom one (m_LadderDownCallback, +0x30: climbing up, its
// point 1 m above the ladder's origin, facing out along −Y) and the top one (m_LadderUpCallback,
// +0x2A0: climbing down, its point h m up by type, facing +Y). Their use starts the actor's
// behaviour 0x44. The rungs are m_LadderBarDistance apart from m_LadderBarOffset above the
// origin, along the ladder's Z. docs/player.md, Vault and ladders.
namespace rabbids {

class Ladder final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Ladder";

    explicit Ladder(const reflx::View& values);

    // vt+0x10 (0x10175410): the frames, the callbacks' points, directions, heights and states
    void reset() override;
    void init() override;  // 0x10175250: saved unfold state

    // vt+0x1C -> vt+0x48 (0x10174E60): callbacks, then type 3's two sliding parts.
    void update(f32 dt) override;

    InteractiveCallback& down() { return *down_; }  // +0x30: the bottom's
    InteractiveCallback& up() { return *up_; }      // +0x2A0: the top's
    f32 barDistance() const { return m_LadderBarDistance; }  // +0x5AC
    f32 barOffset() const { return m_LadderBarOffset; }      // +0x5B0
    i32 barCount() const { return m_LadderBarCount; }        // +0x5B4
    i32 type() const { return m_LadderType; }                // +0x5B8

    // +0x681: read by the behaviour's start, never set (dead code there)
    bool startOnRung() const { return false; }

private:
    // 0x101751A0, the top callback's activation (0x10175160): unfold and sound.
    void unfold();

    std::unique_ptr<InteractiveCallback> down_, up_;
    ai::Trigger m_TrigLadderUnfold;  // +0x528 m_TrigLadderUnfold
    bool m_UnfoldLadderOnShoot = false;  // +0x520 m_UnfoldLadderOnShoot
    f32 m_LadderBarDistance = 0;         // +0x5AC m_LadderBarDistance
    f32 m_LadderBarOffset = 0;           // +0x5B0 m_LadderBarOffset
    i32 m_LadderBarCount = 0;            // +0x5B4 m_LadderBarCount
    i32 m_LadderType = -1;               // +0x5B8 m_LadderType
    u32 m_LadderParts[2] = {};        // +0x510 m_LadderParts: the two sliding objects
    SoundKitPlayer sounds_;    // 0x10175410 initialises on the ladder's object
    core::Mat4 bottom_, top_;     // +0x5BC, +0x5FC: the bottom and top frames
    bool unfolding_ = false;      // +0x680
};

}  // namespace rabbids
