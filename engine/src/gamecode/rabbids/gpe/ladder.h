#pragma once

#include <memory>

#include "abi/ai_model.h"
#include "rabbids/gpe/interactive_callback.h"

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
    void zd_Reset() override;
    // vt+0x1C -> vt+0x48 (0x10174E60): the top callback's update, then the bottom's. (The type 3
    // ladders' parts sliding down when unfolded, +0x680, aren't mirrored: docs/deviations.md T24.)
    void zd_Update(f32 dt) override;

    InteractiveCallback& down() { return *down_; }  // +0x30: the bottom's
    InteractiveCallback& up() { return *up_; }      // +0x2A0: the top's
    f32 barDistance() const { return barDistance_; }  // +0x5AC
    f32 barOffset() const { return barOffset_; }      // +0x5B0
    i32 barCount() const { return barCount_; }        // +0x5B4
    i32 type() const { return type_; }                // +0x5B8
    // +0x681: read by the behaviour's start, never set (dead code there)
    bool startOnRung() const { return false; }

private:
    // 0x101751A0, the top callback's activation (0x10175160): unfolded (a type 3's parts start
    // moving, +0x680; its sound and save: not mirrored)
    void unfold();

    std::unique_ptr<InteractiveCallback> down_, up_;
    bool unfoldOnShoot_ = false;  // +0x520 m_UnfoldLadderOnShoot
    f32 barDistance_ = 0;         // +0x5AC m_LadderBarDistance
    f32 barOffset_ = 0;           // +0x5B0 m_LadderBarOffset
    i32 barCount_ = 0;            // +0x5B4 m_LadderBarCount
    i32 type_ = -1;               // +0x5B8 m_LadderType
    core::Mat4 bottom_, top_;     // +0x5BC, +0x5FC: the bottom and top frames
    bool unfolding_ = false;      // +0x680
};

}  // namespace rabbids
