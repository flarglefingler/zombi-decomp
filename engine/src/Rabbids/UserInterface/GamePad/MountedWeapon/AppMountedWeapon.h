#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"

namespace Rabbids {

class MountedWeapon;
class HumanPuppet;
class CAM_BaseCamera;
class BehaviourMountedWeapon;

// 0x1020D930, class 0x335F9720. Application 19 owns the mounted gun's input,
// projectile launch, HUD and camera; the world entity owns its heat and ammunition.
class AppMountedWeapon final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppMountedWeapon";
    explicit AppMountedWeapon(const reflx::View& values);

    // The overrides in vtable 0x1033D9E8; reset/init retain the DRCApplication bodies.
    void update(f32 dt) override;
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
    friend class BehaviourMountedWeapon;
    friend class MountedWeapon;
    static constexpr i32 kBodyActionIdle = 0x178;    // standing at the gun
    static constexpr i32 kBodyActionFiring = 0x179;  // firing it

    static void blendPose(MountedWeapon& gun, HumanPuppet& human, i32 poseAction);

    // The gun's bones (their name hashes, the skeleton's joints): the camera's (0x10209BD0), the root the yaw turns
    // (0x1020A1D0), the barrel the pitch turns (0x1020A1D0, 0x1020D1F0), the muzzle where the shot and its flash start
    // (0x1020C2D0) and the casing's ejection point (0x1020C0D0)
    static constexpr i64 kCameraBone = 0x51E2BAEB;
    static constexpr i64 kRootBone = 0x00596A66;
    static constexpr i64 kBarrelBone = 0x4CA613DD;
    static constexpr i64 kMuzzleBone = 0xF1F657E4;
    static constexpr i64 kCartridgeBone = 0xF70A8149;

    // The inventory item type the gun's reload takes its rounds from (the last of the rounds' types 102..110,
    // docs/gameplay/firearms.md, The inventory)
    static constexpr i32 kAmmunitionItemType = 110;

    // The player's camera slot 1: the app's own camera (Player::cameraSet, 0x1019A7C0); slot 0 is the actor's
    static constexpr u32 kSecondaryCameraSlot = 1;

    // HumanPuppet::puppetOfKind's kinds: the puppet the player's view shows now (0) and the third person (2)
    static constexpr i32 kCurrentPuppetKind = 0;
    static constexpr i32 kThirdPersonPuppetKind = 2;

    void inputUpdate();
    void firingUpdate(f32 dt);
    void firingStop();
    void reloadUpdate();
    void lookUpdate(f32 dt);
    void cameraUpdate(f32 dt);  // vt+0xAC: 0x10209BD0
    void hudUpdate(f32 dt);
    void exitRequest();
    void puppetVisibility(bool visible);
    void dispersionApply(Gear::Vec3& direction);
    bool cameraOriginBlocked() const;
    void cameraShake();
    void rumble();

    // The reflected fields (the constructor's Tuning reads, 0x10209930)
    f32 stopDelay_ = 0;                                 // C_Player_Displacements_PadStopDelay
    f32 horizontalThreshold_ = 0;                       // ..._PadRotHorAccelThreshold
    f32 horizontalSpeed_ = 0;                           // ..._RotSpeedFromPad_Hor
    f32 verticalSpeed_ = 0;                             // ..._RotSpeedFromPad_Ver
    MathCurve* acceleration_ = nullptr;                 // m_Move_Rotation_Accel
    MathCurve* horizontalAcceleration_ = nullptr;       // m_Move_Rotation_HorAccel
    MathCurve* horizontalCurve_ = nullptr;              // m_Move_Rotation_Horizontal
    MathCurve* verticalCurve_ = nullptr;                // m_Move_Rotation_Vertical
    MathCurve* diagonalCurve_ = nullptr;                // m_PadControl_DiagonalAccel
    f32 rotationAngleCoef_ = 0;                         // m_Coef_RotationAngleCamera
    i32 gyroSamples_ = 0;                               // m_Gyro_ValueMaxStore_ForSmooth
    f32 padCoefficient_ = 0;                            // m_Pad_CoefRotationFromAimView
    f32 padTolerance_ = 0;                              // m_Pad_ToleranceNoPush
    f32 gyroPitch_ = 0;                                 // m_Gyro_CoefMulPitch
    f32 gyroRoll_ = 0;                                  // m_Gyro_CoefMulRoll
    f32 shakeAmplitude_ = 0;                            // m_CameraSecondary_ShakeEmplitude
    f32 shakeBlend_ = 0;                                // m_CameraSecondary_BlendShake
    i32 crosshairMin_ = 0;                              // m_Crosshair_Hud_Frame_Min
    i32 crosshairMax_ = 0;                              // m_Crosshair_Hud_Frame_Max
    f32 anglePillow_ = 0;                               // m_PercentAngleMax_ForAirPillowReachMax

    // The state of the opening, shown and closing phases
    MountedWeapon* weapon_ = nullptr;
    CAM_BaseCamera* camera_ = nullptr;
    Gear::Vec3 up_{0, 0, 1};
    Gear::Vec3 barrelAxis_{};
    Gear::Vec3 rootAxis_{};
    f32 idleTime_ = 0;
    f32 horizontalTime_ = 0;
    f32 accelerationTime_ = 0;
    bool firing_ = false;
    bool reload_ = false;
    bool idle_ = true;
    bool reloading_ = false;
    i32 savedAmmo_ = 0;
    f32 shotDelay_ = 0;
    f32 dispersionTime_ = 0;
    bool puppetHidden_ = false;
    bool exit_ = false;
    bool hudDirty_ = false;
    bool lastCanFire_ = true;
    bool reloadPrompt_ = false;
    bool reloadCamera_ = false;
    bool wheelDownSeen_ = false;  // +0x193: the wheel-down action was held since the app became ready
    Gear::Mat4 openingMatrix_ = Gear::Mat4::identity();
    std::vector<f32> gyroYawSamples_;
    std::vector<f32> gyroPitchSamples_;
    f32 movementMaximum_ = 0;
    f32 movement_ = 0;
    bool shakeFirst_ = false;
    bool shakeSecond_ = false;
    Gear::Vec3 lastPosition_{};
    i32 crosshairFrame_ = 0;
    f32 field258_ = 0;  // +0x258: cleared by the opening phase, [I] no reader found
    f32 previousPitch_ = 0;
    f32 previousYaw_ = 0;
};

}  // namespace Rabbids
