#pragma once

#include <array>

struct MountedWeaponState;

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Player/PadRumble.h"

namespace Rabbids {

class HumanPuppet;
class AppMountedWeapon;
class BehaviourMountedWeapon;

// 0x1015B8B0, class 0x6CC64EB0. The gun owns the interaction, heat, skeleton and effects;
// AppMountedWeapon owns its user's controls, shooting and camera.
class MountedWeapon final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::MountedWeapon";
    explicit MountedWeapon(const reflx::View& values);
    void reset() override;
    void init() override;
    void start() override {}  // vt+0x18: 0x101FFEF0
    static void methodsRegister();
    static void beforeDestroy(ai::Model* model);

    void stateGet(MountedWeaponState* out) const;

    i32 ammunition() const { return ammunition_; }
    f32 heat() const { return heat_; }
    bool canFire() const { return canFire_; }
    bool occupied() const { return user_ != nullptr || remote_; }

    struct Pose {
        u32 key = 0;
        Gear::Vec3 root{}, barrel{};
        i32 ammo = 0;
        bool firing = false, reload = false;
    };
    Pose pose() const;
    void remotePose(const Pose& pose, HumanPuppet* human, i32 action);
    void remoteShot();
    void stopEffects();
    void emptyClick();
    void reloadSound();
    void remoteRelease(i32 ammo);
    bool localUse() const { return localMounted_; }

protected:
    i32 rank() const override { return 30; }  // vt+0xC4: 0x100A09B0
    void update1(f32 dt) override;
    void update3(f32) override { commandResolve(); }  // vt+0x50: 0x1025B300

private:
    friend class AppMountedWeapon;
    friend class BehaviourMountedWeapon;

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
    MathCurve* zoomCurve_ = nullptr;
    MathCurve* dezoomCurve_ = nullptr;
    u32 projectileKey_ = 0, projectileEffectKey_ = 0;
    f32 shotDelay_ = 0;
    i32 magazineSize_ = 0, ammunitionAtStart_ = 0;
    f32 damage_ = 0;
    MathCurve* dispersionCurve_ = nullptr;
    MathCurve* damageRangeCurve_ = nullptr;
    MathCurve* overheatingCurve_ = nullptr;
    f32 coolingThreshold_ = 0;
    MathCurve* hotColorCurve_ = nullptr;
    MathCurve* coldColorCurve_ = nullptr;
    PadRumbleDescriptor rumble_;
    f32 cameraLength_ = 0, cameraHeight_ = 0, aimLength_ = 0, aimHeight_ = 0, aimZoom_ = 0;
    u32 muzzleFlashKey_ = 0, smokeKey_ = 0, burningBarrelKey_ = 0, cartridgeKey_ = 0;

    f32 remoteTimeout_ = 0;
    bool localMounted_ = false, remote_ = false, remoteReload_ = false;
    OBJRef* cartridge_ = nullptr;
    bool cartridgeEnding_ = false;
    void muzzleFlash();
    void cartridgeUpdate();
    void cartridgeEmissionSet(bool on);
    void cartridgeEndUpdate();
    void cartridgeDestroy();
    void shotEffects();

    Player* user_ = nullptr;         // +0x744
    bool exitRequested_ = false;
    f32 heat_ = 0, heatTime_ = 0, barrelColor_ = 0;
    bool result_ = false;
    MDF* skeleton_ = nullptr;
    MDF* animation_ = nullptr;
    MDF* visual_ = nullptr;
    MDF* action_ = nullptr;
    bool canFire_ = true, firing_ = false;
    SoundInstanceList shots_, firingSound_;  // +0x774 / +0x788
    OBJRef* smoke_ = nullptr;
    bool smokeEnding_ = false;
    OBJRef* burning_ = nullptr;
    std::array<i64, 3> burningMaterials_{};
    Gear::Vec3 rootSight_{}, barrelSight_{}, barrelWorldSight_{}, barrelBank_{};
    i32 ammunition_ = 0;
    bool reloadRequested_ = false, reloading_ = false, reloadCamera_ = false;
    Gear::Mat4 initialBarrel_ = Gear::Mat4::identity();
    Gear::Mat4 currentBarrel_ = Gear::Mat4::identity();
    std::array<i64, 2> bodyMaterials_{};
};

// 0x1015C5E0, class 0xB8A8AE0B: the mounted gun's separate puppet entity.
class MountedWeapon_Gun final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::MountedWeapon_Gun";
    explicit MountedWeapon_Gun(const reflx::View& values);
    void reset() override;
    void start() override;

protected:
    i32 rank() const override { return 30; }
    void update1(f32 dt) override { entityUpdate(dt); }
    void update3(f32) override { commandResolve(); }

private:
    f32 cameraLength_ = 0, cameraHeight_ = 0;
    MDF* skeleton_ = nullptr;
    MDF* visual_ = nullptr;
    i64 material_ = 0;
};

}  // namespace Rabbids
