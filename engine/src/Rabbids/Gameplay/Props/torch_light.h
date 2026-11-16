#pragma once

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

namespace rabbids {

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
    u32 haloTemplate_ = 0, flareTemplate_ = 0;
    Gear::Vec3 offset_{};
    OBJRef* halo_ = nullptr;
    OBJRef* flare_ = nullptr;
    bool lit_ = false;
};

}  // namespace rabbids
