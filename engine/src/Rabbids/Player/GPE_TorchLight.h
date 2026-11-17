#pragma once

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// GPE_TorchLight (header): GPE_TorchLight.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   GPE_TorchLight.h                      GPE_TorchLight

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
    u32 haloTemplate_ = 0, flareTemplate_ = 0;
    Gear::Vec3 offset_{};
    OBJRef* halo_ = nullptr;
    OBJRef* flare_ = nullptr;
    bool lit_ = false;
};

}  // namespace Rabbids
