#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "gear/math.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/reflx/reflection.h"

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
    void directionSet(core::Vec3 direction) { direction_ = direction; }  // +0x104, 0x1003F3A0
    void durationSet(f32 duration) { duration_ = duration; }  // +0x1AC, 0x1003F3A0
    void stop();                         // 0x1013C600: capture the first light's multiplier

private:
    struct EmitterParams {
        i32 id = 0;
        zd_MTH_tt_Curve* frequency = nullptr;
        f32 time = 0;
    };

    struct FxEmitters {
        u32 objectKey = 0;
        zd_OBJRef* object = nullptr;
        std::vector<EmitterParams> emitters;
    };

    bool fxUpdate(f32 dt, bool start);
    bool emitterUpdate(zd_MDF* par, EmitterParams& emitter, f32 dt) const;
    void decayUpdate(f32 dt);             // 0x1013BDA0 / 0x1013C390
    zd_MTH_tt_Curve* curves_[4] = {};    // multiplier, colour, near, far
    f32 time_[4] = {};                   // +0x19C..+0x1A8
    bool loop_ = false;                 // +0xF0
    bool lightIsOnObject_ = false;      // +0x30
    core::Vec3 lightOffset_;            // +0x44
    core::Vec3 direction_{};            // +0x104
    bool stopping_ = false;             // +0x120
    f32 stopMultiplier_ = 0;            // +0x124
    f32 lastMultiplier_ = 0;            // +0x128
    bool soundStarted_ = false;        // +0x12C
    bool curvesFinished_ = false;      // +0x198
    zd_SoundInstanceList sound_;        // +0x130
    zd_SoundKitPlayer sounds_;          // +0x144
    f32 duration_ = -1;                 // +0x1AC (0x1013B950)
    std::vector<FxEmitters> fx_;        // +0xF4 m_FXs
    std::vector<u32> lightTemplates_;   // +0x38
    std::vector<zd_OBJRef*> copies_;    // +0x110
    std::vector<zd_MDF*> lights_;       // +0x188
};

}  // namespace rabbids
