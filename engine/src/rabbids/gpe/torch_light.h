#pragma once

#include "abi/ai_model.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids {

// 0x10180960: the third-person torch's two attached visual effects.
class GPE_TorchLight final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GPE_TorchLight";
    explicit GPE_TorchLight(const reflx::View& values);
    void zd_Init() override;
    void zd_Update(f32 dt) override;
    static void methodsRegister();

private:
    static void applyOff(ai::Model* model);
    static void beforeDestroy(ai::Model* model);
    u32 haloTemplate_ = 0, flareTemplate_ = 0;
    core::Vec3 offset_{};
    zd_OBJRef* halo_ = nullptr;
    zd_OBJRef* flare_ = nullptr;
    bool lit_ = false;
};

}  // namespace rabbids
