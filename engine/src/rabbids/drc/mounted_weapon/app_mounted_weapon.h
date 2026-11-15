#pragma once

#include <vector>

#include "gear/math.h"
#include "rabbids/drc/drc_application.h"

namespace rabbids {

class MountedWeapon;
class CAM_BaseCamera;
class zd_BehaviourMountedWeapon;

// 0x1020D930, class 0x335F9720. Application 19 owns the mounted gun's input,
// projectile launch, HUD and camera; the world entity owns its heat and ammunition.
class AppMountedWeapon final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppMountedWeapon";
    explicit AppMountedWeapon(const reflx::View& values);

    // The overrides in vtable 0x1033D9E8; reset/init retain the DRCApplication bodies.
    void zd_Update(f32 dt) override;
    std::string name() const override;
    void activeSet(bool on) override;
    bool ready() override;
    void openingPhase(f32 dt) override;
    void shownPhase(f32 dt) override;
    void closingPhase(f32 dt) override;

    void weaponSet(MountedWeapon* weapon) { weapon_ = weapon; }
    void axesReset();  // 0x1020BE00, called by the weapon's reload reset
    void bodyBlend();  // 0x1020D1F0, called by behaviour 0x5B

private:
    friend class zd_BehaviourMountedWeapon;
    void inputUpdate();
    void firingUpdate(f32 dt);
    void firingStop();
    void reloadUpdate();
    void lookUpdate(f32 dt);
    void cameraUpdate(f32 dt);  // vt+0xAC: 0x10209BD0
    void hudUpdate(f32 dt);
    void exitRequest();
    void puppetVisibility(bool visible);
    void dispersionApply(core::Vec3& direction);
    bool cameraOriginBlocked() const;
    void muzzleFlash();
    void cartridgeUpdate();
    void cartridgeEmissionSet(bool on);
    void cartridgeEndUpdate();
    void cartridgeDestroy();
    void cameraShake();
    void rumble();

    f32 stopDelay_ = 0, horizontalThreshold_ = 0;
    f32 horizontalSpeed_ = 0, verticalSpeed_ = 0;
    zd_MTH_tt_Curve* acceleration_ = nullptr;
    zd_MTH_tt_Curve* horizontalAcceleration_ = nullptr;
    zd_MTH_tt_Curve* horizontalCurve_ = nullptr;
    zd_MTH_tt_Curve* verticalCurve_ = nullptr;
    zd_MTH_tt_Curve* diagonalCurve_ = nullptr;
    f32 rotationAngleCoef_ = 0;
    i32 gyroSamples_ = 0;
    f32 padCoefficient_ = 0, padTolerance_ = 0, gyroPitch_ = 0, gyroRoll_ = 0;
    f32 shakeAmplitude_ = 0, shakeBlend_ = 0;
    i32 crosshairMin_ = 0, crosshairMax_ = 0;
    f32 anglePillow_ = 0;

    MountedWeapon* weapon_ = nullptr;
    CAM_BaseCamera* camera_ = nullptr;
    core::Vec3 up_{0, 0, 1}, barrelAxis_{}, rootAxis_{};
    f32 idleTime_ = 0, horizontalTime_ = 0, accelerationTime_ = 0;
    bool firing_ = false, reload_ = false, idle_ = true, reloading_ = false;
    i32 savedAmmo_ = 0;
    f32 shotDelay_ = 0, dispersionTime_ = 0;
    zd_OBJRef* cartridge_ = nullptr;
    bool cartridgeEnding_ = false, puppetHidden_ = false, exit_ = false;
    bool hudDirty_ = false, lastCanFire_ = true, reloadPrompt_ = false, reloadCamera_ = false, flag193_ = false;
    core::Mat4 openingMatrix_ = core::Mat4::identity();
    std::vector<f32> gyroYawSamples_, gyroPitchSamples_;
    f32 movementMaximum_ = 0, movement_ = 0;
    bool shakeFirst_ = false, shakeSecond_ = false;
    core::Vec3 lastPosition_{};
    i32 crosshairFrame_ = 0;
    f32 field258_ = 0, previousPitch_ = 0, previousYaw_ = 0;
};

}  // namespace rabbids
