#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids {

// Registration 0x101857A0, class 0x1C69805D: authored continuous damage volumes.
class GPE_ZonePaf final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GPE_ZonePaf";
    explicit GPE_ZonePaf(const reflx::View& values);
    void zd_Init() override;  // 0x101856A0
    void zd_Update(f32 dt) override;  // 0x10185090
    static void methodsRegister();
    bool activate(bool on, bool setLifetime, f32 lifetime);  // 0x10185190
    bool active() const { return active_; }  // 0x10185210

private:
    void pafPass();  // 0x10185220
    struct Cooling {
        zd_OBJRef* object = nullptr;
        f32 elapsed = 0;
    };

    bool active_ = false;
    f32 lifetime_ = -1;
    zd_MTH_tt_Curve* damageRadius_ = nullptr;
    zd_MTH_tt_Curve* playerDamageRadius_ = nullptr;
    f32 damage_ = 50, playerDamage_ = 10, frequency_ = 2;
    f32 period_ = 0, elapsed_ = 0;
    std::vector<zd_MDF*> zones_;
    std::vector<Cooling> cooling_;
};

}  // namespace rabbids
