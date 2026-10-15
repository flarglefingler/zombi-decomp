#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

namespace rabbids {

// rabbids::GFX_LightAnim (0x1013D520, vtable 0x1032EFE0). Drives the same light
// modifier on a muzzle flash or on a duplicated explosion light. Multiplier and radius curves
// run here; the optional colour curve is parsed but is not used by either shipped template.
class GFX_LightAnim final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GFX_LightAnim";
    explicit GFX_LightAnim(const reflx::View& values);
    void zd_Init() override;             // BeforeDestroy_CB, 0x1013B920
    void zd_Start() override;            // 0x1013CCE0
    void zd_Update(f32 dt) override;      // 0x1013BDA0
    void copiesDestroy();                 // 0x1013C300

private:
    zd_MTH_tt_Curve* curves_[4] = {};    // multiplier, colour, near, far
    f32 time_[4] = {};                   // +0x19C..+0x1A8
    bool loop_ = false;                 // +0xF0
    bool lightIsOnObject_ = false;      // +0x30
    core::Vec3 lightOffset_;            // +0x44
    std::vector<u32> lightTemplates_;   // +0x38
    std::vector<zd_OBJRef*> copies_;    // +0x110
    std::vector<zd_MDF*> lights_;       // +0x188
};

}  // namespace rabbids
