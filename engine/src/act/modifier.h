#pragma once

#include <memory>

#include "obj/modifier.h"

// The action kit modifier (component class 15, .aci over the kit's .ack): it plays the object's
// animations into its skeleton every frame, and its after-apply callbacks (0x2FFFF) are where the
// gamecode works on the fresh pose (the first-person puppet's Callback_Action_AfterApply, which
// runs its steering and IK). Animations aren't decoded: the pose it sets is the bind pose
// (docs/deviations.md T1).
namespace act {

constexpr u32 kComponent = 15;

class Modifier final : public obj::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey) : obj::Modifier(kComponent, fileKey, objectKey) {}

    // The animation's pose into the object's skeleton (its first skeleton modifier).
    void apply(f32 dt) override;
    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }
};

}  // namespace act
