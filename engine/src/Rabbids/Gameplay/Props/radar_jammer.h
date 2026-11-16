#pragma once

#include "Rabbids/Gameplay/Hazards/ai_paffable.h"

namespace rabbids {

// 0x1017D300. Placed jammers and invisible jamming waypoints use the same class.
class RadarJammer final : public AI_Paffable {
public:
    static constexpr const char* kClassName = "rabbids::RadarJammer";
    explicit RadarJammer(const reflx::View& values);
    void reset() override;

private:
    void update1(f32 dt) override;
    void onHit(const DamageInfo& paf) override;

    SoundKitPlayer jammerSounds_;
    f32 health_ = 0;
    f32 radius_ = 0;
};

}  // namespace rabbids
