#pragma once

#include "rabbids/gpe/ai_paffable.h"

namespace rabbids {

// 0x1017D300. Placed jammers and invisible jamming waypoints use the same class.
class RadarJammer final : public AI_Paffable {
public:
    static constexpr const char* kClassName = "rabbids::RadarJammer";
    explicit RadarJammer(const reflx::View& values);
    void zd_Reset() override;

private:
    void zd_Update1(f32 dt) override;
    void onHit(const zd_Paf& paf) override;

    zd_SoundKitPlayer jammerSounds_;
    f32 health_ = 0;
    f32 radius_ = 0;
};

}  // namespace rabbids
