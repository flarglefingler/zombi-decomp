#pragma once

#include <array>

struct zd_MountedWeaponState;

#include "rabbids/entity/entity.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/player/pad_rumble.h"

namespace rabbids {

class AppMountedWeapon;
class zd_BehaviourMountedWeapon;

// 0x1015B8B0, class 0x6CC64EB0. The gun owns the interaction, heat, skeleton and effects;
// AppMountedWeapon owns its user's controls, shooting and camera.
class MountedWeapon final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::MountedWeapon";
    explicit MountedWeapon(const reflx::View& values);
    void zd_Reset() override;
    void zd_Init() override;
    void zd_Start() override {}  // vt+0x18: 0x101FFEF0
    static void methodsRegister();
    static void beforeDestroy(ai::Model* model);

    void zd_StateGet(zd_MountedWeaponState* out) const;

    i32 ammunition() const { return ammunition_; }
    f32 heat() const { return heat_; }
    bool canFire() const { return canFire_; }
    bool occupied() const { return user_ != nullptr; }

protected:
    i32 rank() const override { return 30; }  // vt+0xC4: 0x100A09B0
    void zd_Update1(f32 dt) override;
    void zd_Update3(f32) override { commandResolve(); }  // vt+0x50: 0x1025B300

private:
    friend class AppMountedWeapon;
    friend class zd_BehaviourMountedWeapon;

    AppMountedWeapon* application() const;
    void activate();                 // 0x1015B190
    void exitRequest();              // 0x1015B240
    void interactionEnd(bool abort); // 0x1015B3C0
    void reloadReset(bool resetGun); // 0x1015B2D0
    void axesRead();
    void heatUpdate(f32 dt);         // 0x1015A680
    void barrelColorSet(f32 value);  // 0x1015A960
    void burningUpdate(f32 value);   // 0x1015AA10
    void smokeUpdate();              // 0x1015AF70
    void smokeEmissionSet(bool on);  // 0x1015AE40
    void smokeEndUpdate();           // 0x1015AD90
    bool targetHit() const;          // 0x1015A490
    f32 range() const;               // 0x1015A470

    InteractiveCallback enter_, exit_;  // +0x1A8 / +0x418
    f32 maxVerticalAngle_ = 0, maxHorizontalAngle_ = 0;
    f32 cameraFocal_ = 0, zoomFocal_ = 0;
    zd_MTH_tt_Curve* zoomCurve_ = nullptr;
    zd_MTH_tt_Curve* dezoomCurve_ = nullptr;
    u32 projectileKey_ = 0, projectileEffectKey_ = 0;
    f32 shotDelay_ = 0;
    i32 magazineSize_ = 0, ammunitionAtStart_ = 0;
    f32 damage_ = 0;
    zd_MTH_tt_Curve* dispersionCurve_ = nullptr;
    zd_MTH_tt_Curve* damageRangeCurve_ = nullptr;
    zd_MTH_tt_Curve* overheatingCurve_ = nullptr;
    f32 coolingThreshold_ = 0;
    zd_MTH_tt_Curve* hotColorCurve_ = nullptr;
    zd_MTH_tt_Curve* coldColorCurve_ = nullptr;
    PadRumbleDescriptor rumble_;
    f32 cameraLength_ = 0, cameraHeight_ = 0, aimLength_ = 0, aimHeight_ = 0, aimZoom_ = 0;
    u32 muzzleFlashKey_ = 0, smokeKey_ = 0, burningBarrelKey_ = 0, cartridgeKey_ = 0;

    zd_Player* user_ = nullptr;         // +0x744
    bool exitRequested_ = false;
    f32 heat_ = 0, heatTime_ = 0, barrelColor_ = 0;
    bool result_ = false;
    zd_MDF* skeleton_ = nullptr;
    zd_MDF* animation_ = nullptr;
    zd_MDF* visual_ = nullptr;
    zd_MDF* action_ = nullptr;
    bool canFire_ = true, firing_ = false;
    zd_SoundInstanceList shots_, firingSound_;  // +0x774 / +0x788
    zd_OBJRef* smoke_ = nullptr;
    bool smokeEnding_ = false;
    zd_OBJRef* burning_ = nullptr;
    std::array<i64, 3> burningMaterials_{};
    core::Vec3 rootSight_{}, barrelSight_{}, barrelWorldSight_{}, barrelBank_{};
    i32 ammunition_ = 0;
    bool reloadRequested_ = false, reloading_ = false, reloadCamera_ = false;
    core::Mat4 initialBarrel_ = core::Mat4::identity();
    core::Mat4 currentBarrel_ = core::Mat4::identity();
    std::array<i64, 2> bodyMaterials_{};
};

// 0x1015C5E0, class 0xB8A8AE0B: the mounted gun's separate puppet entity.
class MountedWeapon_Gun final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::MountedWeapon_Gun";
    explicit MountedWeapon_Gun(const reflx::View& values);
    void zd_Reset() override;
    void zd_Start() override;

protected:
    i32 rank() const override { return 30; }
    void zd_Update1(f32 dt) override { entityUpdate(dt); }
    void zd_Update3(f32) override { commandResolve(); }

private:
    f32 cameraLength_ = 0, cameraHeight_ = 0;
    zd_MDF* skeleton_ = nullptr;
    zd_MDF* visual_ = nullptr;
    i64 material_ = 0;
};

}  // namespace rabbids
