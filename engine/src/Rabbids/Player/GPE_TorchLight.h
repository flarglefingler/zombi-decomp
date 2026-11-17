#pragma once

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// GPE_TorchLight: the glow around the third-person flashlight. rabbids::GPE_TorchLight is a gameplay
// element (its AI model sits on the torch object) that makes two visual effects, a halo and a lens flare,
// attaches them to the torch and shows them while the owner's flashlight is on high. The effects are
// hidden when the torch is switched off (ApplyOff_CB) and destroyed with it (BeforeDestroy_CB).
// Registration and methods: 0x10180960. docs/player.md, Flashlight.
// Was: GPE_TorchLight.h, torch_light.h
namespace Rabbids {

// 0x10180960: the third-person torch's two attached visual effects.
class GPE_TorchLight final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GPE_TorchLight";
    explicit GPE_TorchLight(const reflx::View& values);
    void init() override;
    void update(f32 dt) override;
    static void methodsRegister();

private:
    static void applyOff(ai::Model* model);
    static void beforeDestroy(ai::Model* model);
    u32 haloTemplate_ = 0;
    u32 flareTemplate_ = 0;
    Gear::Vec3 offset_{};
    OBJRef* halo_ = nullptr;
    OBJRef* flare_ = nullptr;
    bool lit_ = false;
};

}  // namespace Rabbids
