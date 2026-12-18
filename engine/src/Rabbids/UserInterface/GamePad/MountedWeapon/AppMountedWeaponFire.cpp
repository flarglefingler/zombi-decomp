#include "Rabbids/Coop/CoopLink.h"
#include <algorithm>
#include <array>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"

// The firing side of the mounted gun's application (rabbids::AppMountedWeapon): the body's pose blend that follows the
// gun's aim (bodyBlend, 0x1020D1F0), the muzzle flash (0x1020C2D0), the ejected casing and its emitter (0x1020C0D0,
// 0x1020BFA0, 0x1020BEF0, 0x1020C060), the rumble (0x1020BE90), the camera's shake (0x1020C520), the blocked-origin test
// (0x10209F30), the shot's dispersion (0x1020A100) and the firing update that launches a projectile (0x1020CA20).
// Was: app_mounted_weapon_animation.cpp, app_mounted_weapon_effects.cpp, app_mounted_weapon_fire.cpp.
// Specified by docs/gameplay/firearms.md (Mounted-gun live fixes) and docs/player.md (the camera's shakes).

namespace Rabbids {

namespace {

// The body's puppet actions (0x1020D1F0): raw puppet actions, not generic-action-map IDs
// The body's pose blend: five weights (the pose and four corners of the gun's aim range) and the aim's dead zone
constexpr i32 kBlendWeightCount = 5;
constexpr f32 kBlendDeadZone = 0.001f;

// A degree in radians and a full turn in radians (0x1020D1F0, 0x1020A100)
constexpr f32 kRadians = 0.017453292f;
constexpr f32 kTurn = 6.2831855f;

// The PAR modifier of the casing's emitter (0x1020BFA0, 0x1020BEF0): the modifier type, its sub-system count and the
// sub-system's emission parameter
constexpr i64 kParticleModifierType = 0xA;
constexpr i64 kParticleSystemCount = 0x32;
constexpr i64 kParticleSystemEmission = 0x3A;

// The camera's shake of a shot (0x1020C520): the actor's shake action, its channel and its length
constexpr i32 kShotShakeAction = 18;
constexpr i32 kShotShakeChannel = 4;
constexpr f32 kShotShakeDuration = 0.2f;

// The ray that tests the camera's origin (0x10209F30): three metres along the sight
constexpr f32 kOriginRayLength = 3.0f;

// A shot (0x1020CA20): the crosshair's kick, the aim ray's scale (the sight times the range, times this) and the
// noise it makes for the zombies (InterestManager::emit: life, radius, path radius, priority, type)
constexpr i32 kCrosshairKick = 50;
constexpr f32 kAimRayScale = 100.0f;
constexpr f32 kShotNoiseLife = 2.0f;
constexpr f32 kShotNoiseRadius = 40.0f;
constexpr f32 kShotNoisePathRadius = 50.0f;
constexpr i32 kShotNoisePriority = 0;
constexpr u32 kShotNoiseType = 0x110;

// The gun's sound items (the kit's items): a shot (weapon_->shots_) and the firing loop (weapon_->firingSound_)
constexpr i32 kShotSoundItem = 0;
constexpr i32 kFiringSoundItem = 3;

// The dispersion's time runs at this rate (0x1020CA20)
constexpr f32 kDispersionTimeRate = 2.0f;

// The unlimited-ammunition cheat refills an empty gun to this (0x1020D0D0)
constexpr i32 kCheatAmmunition = 999;

OBJ* resolveObject(OBJRef* reference) { return reference ? g_AIFunctionTable->SCR_ObjRefResolve(reference) : nullptr; }

}  // namespace

void AppMountedWeapon::bodyBlend() {
    // 0x1020D1F0: these are raw puppet actions, not generic-action-map IDs.
    HumanPuppet* human = player_ && player_->actor ? player_->actor->puppet() : nullptr;
    if (!human || !weapon_) return;

    const i32 poseAction = firing_ ? kBodyActionFiring : kBodyActionIdle;
    blendPose(*weapon_, *human, poseAction);
}

void AppMountedWeapon::blendPose(MountedWeapon& gun, HumanPuppet& human, i32 poseAction) {
    Puppet* puppet = human.puppetOfKind(kCurrentPuppetKind);
    if (!puppet) return;

    if (human.actions().action() != poseAction) {
        human.playAction(poseAction, false, false, 0);  // 0x1025BF60 -> vt+0x128
        return;
    }

    // The barrel's yaw (about world Z) and pitch (about X) against the aim's initial values
    const auto& ai = *g_AIFunctionTable;
    Gear::Mat4 local, global;
    ai.SKL_LocalGet(gun.skeleton_, kBarrelBone, &local);
    ai.SKL_GlobalGet(gun.skeleton_, kBarrelBone, &global);
    const Gear::Vec3 initialWorld{gun.barrelWorldSight_.x, gun.barrelWorldSight_.y, 0};
    const Gear::Vec3 currentWorld{global.at(0, 1), global.at(1, 1), 0};
    const f32 yaw = -vecAngle(initialWorld, currentWorld, {0, 0, 1});
    const Gear::Vec3 initialLocal{0, gun.barrelSight_.y, gun.barrelSight_.z};
    const Gear::Vec3 currentLocal{0, local.at(1, 1), local.at(2, 1)};
    const f32 pitch = vecAngle(initialLocal, currentLocal, {1, 0, 0});

    // The aim range's rectangle and the diagonal's slope; the aim falls in one of its four triangles
    const f32 horizontal = gun.maxHorizontalAngle_ * kRadians;
    const f32 vertical = gun.maxVerticalAngle_ * -kRadians;
    const f32 slope = vertical / horizontal;
    Gear::Vec3 cornerFirst, cornerSecond;
    i32 quadrant;

    if (-slope * yaw < pitch) {
        if (pitch <= slope * yaw) {
            quadrant = 2;
            cornerFirst = {horizontal, vertical, 0};
            cornerSecond = {horizontal, -vertical, 0};
        } else {
            quadrant = 3;
            cornerFirst = {horizontal, -vertical, 0};
            cornerSecond = {-horizontal, -vertical, 0};
        }
    } else if (slope * yaw <= pitch) {
        quadrant = 4;
        cornerFirst = {-horizontal, -vertical, 0};
        cornerSecond = {-horizontal, vertical, 0};
    } else {
        quadrant = 1;
        cornerFirst = {-horizontal, vertical, 0};
        cornerSecond = {horizontal, vertical, 0};
    }

    // The weights: the centre pose by what the aim leaves, the two corners by the triangles' areas
    std::array<f32, kBlendWeightCount> weights{};
    const Gear::Vec3 aim{yaw, pitch, 0};
    if (Gear::dot(cornerFirst, cornerFirst) == 0 || Gear::dot(cornerSecond, cornerSecond) == 0 ||
        Gear::dot(aim, aim) == 0 ||
        (std::fabs(yaw / horizontal) <= kBlendDeadZone && std::fabs(pitch / vertical) <= kBlendDeadZone)) {
        weights[0] = 1;
    } else {
        const f32 area = Gear::length(Gear::cross(cornerFirst, cornerSecond)) * 0.5f;
        if (area != 0) {
            const f32 areaFirst = Gear::length(Gear::cross(cornerFirst, aim)) * 0.5f;
            const f32 areaSecond = Gear::length(Gear::cross(cornerSecond, aim)) * 0.5f;
            weights[0] = (area - (areaSecond + areaFirst)) / area;

            switch (quadrant) {
                case 1:
                    weights[4] = areaSecond / area;
                    weights[3] = areaFirst / area;
                    break;
                case 2:
                    weights[1] = areaSecond / area;
                    weights[4] = areaFirst / area;
                    break;
                case 3:
                    weights[2] = areaSecond / area;
                    weights[1] = areaFirst / area;
                    break;
                case 4:
                    weights[2] = areaFirst / area;
                    weights[3] = areaSecond / area;
                    break;
            }
        }
    }

    for (i32 i = 0; i < kBlendWeightCount; ++i) puppet->actionVariableSet(poseAction, i, std::max(0.0f, weights[i]));
}

void MountedWeapon::shotEffects() {
    // Both the local and replicated shot reach this point exactly once.
    if (InterestManager* interests = InterestManager::instance())
        interests->emit(object->posGet(), kShotNoiseLife, kShotNoiseRadius, kShotNoisePathRadius,
                        kShotNoisePriority, false, nullptr, kShotNoiseType, nullptr);
    muzzleFlash();
    cartridgeUpdate();
    sounds_.play(shots_, kShotSoundItem, object, 0, false, -1, -1, -1, 0);
    sounds_.play(firingSound_, kFiringSoundItem, object, 0, false, -1, -1, -1, 0);
}

void MountedWeapon::remoteShot() {
    if (localUse() || !skeleton_) return;
    remote_ = true;
    remoteTimeout_ = 1.0f;
    firing_ = true;
    shotEffects();
}

void MountedWeapon::muzzleFlash() {
    // 0x1020C2D0: a fresh muzzle effect for each shot, oriented with world up.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight;
    const Gear::Vec3 up{0, 0, 1};

    ai.SKL_GlobalTranslationGet(skeleton_, AppMountedWeapon::kMuzzleBone, &position);
    ai.SKL_GlobalSightGet(skeleton_, AppMountedWeapon::kMuzzleBone, &sight);
    OBJ* model = g_ai_EngineInterface->objectGet(muzzleFlashKey_);
    if (!model) return;

    OBJ* flash = ai.OBJ_DuplicatePosSet(model, &position);
    flash->controlApplySet(true);
    flash->controlRenderSet(true);
    flash->sightBankingSet(&sight, &up);
    if (animation_) ai.TBL_LinkCreate(animation_, AppMountedWeapon::kMuzzleBone, flash);
}

void MountedWeapon::cartridgeUpdate() {
    // 0x1020C0D0: reuse the casing emitter; its attachment is distinct from the muzzle.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, AppMountedWeapon::kCartridgeBone, &position);
    ai.SKL_GlobalSightGet(skeleton_, AppMountedWeapon::kCartridgeBone, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, AppMountedWeapon::kCartridgeBone, &bank);
    cartridgeEnding_ = false;

    OBJ* cartridge = resolveObject(cartridge_);
    if (!cartridge) {
        // The first shot makes the emitter: a duplicate of the template, linked to the casing's bone
        OBJ* model = g_ai_EngineInterface->objectGet(cartridgeKey_);
        if (!model) return;

        cartridge = ai.OBJ_DuplicatePosSet(model, &position);
        cartridge_ = ai.OBJ_ObjRefGet(cartridge);
        cartridge->controlApplySet(true);
        cartridge->controlRenderSet(true);
        cartridge->posSet(&position);
        cartridge->sightBankingSet(&sight, &bank);
        if (animation_) ai.TBL_LinkCreate(animation_, AppMountedWeapon::kCartridgeBone, cartridge);

        return;
    }

    cartridgeEmissionSet(true);
    cartridge->posSet(&position);
    cartridge->sightBankingSet(&sight, &bank);
}

void MountedWeapon::cartridgeEmissionSet(bool on) {
    // 0x1020BFA0: every sub-system in the rank-0 PAR modifier.
    OBJ* cartridge = resolveObject(cartridge_);
    if (!cartridge) return;

    const auto& ai = *g_AIFunctionTable;
    MDF* particles = ai.OBJ_MDFGet(cartridge, kParticleModifierType, 0);
    const i64 count = ai.MDF_Geti(particles, kParticleSystemCount, 0);

    for (i64 i = 0; i < count; ++i) ai.MDF_Seti(particles, kParticleSystemEmission, i, on);
    if (!on) cartridgeEnding_ = true;
}

void MountedWeapon::cartridgeEndUpdate() {
    // 0x1020BEF0: as with the barrel smoke, only the last PAR's count is tested.
    OBJ* cartridge = resolveObject(cartridge_);
    if (!cartridge) return;

    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(cartridge, kParticleModifierType);
    if (!count) return;

    i64 activeParticles = 0;
    for (i64 i = 0; i < count; ++i)
        activeParticles = ai.PAR_NumActiveGet(ai.OBJ_MDFGet(cartridge, kParticleModifierType, i));
    if (!activeParticles) cartridgeDestroy();
}

void MountedWeapon::cartridgeDestroy() {
    // 0x1020C060
    if (OBJ* cartridge = resolveObject(cartridge_)) {
        cartridgeEnding_ = false;
        g_AIFunctionTable->OBJ_DestroyRequest(cartridge);
        cartridge_ = nullptr;
    }
}

void AppMountedWeapon::rumble() {
    // 0x1020BE90 passes all fields of the gun's +0x6F4 descriptor to 0x102BE6B0.
    PadRumble::queue(weapon_->rumble_);
}

void AppMountedWeapon::cameraShake() {
    // 0x1020C520: actor shake 18 on channel 4, then the secondary camera's local X/Z displacement.
    if (player_ && player_->actor)
        player_->actor->shakeAdd(kShotShakeAction, kShotShakeChannel, kShotShakeDuration, false);
    if (!player_ || !player_->cameras[kSecondaryCameraSlot]) return;

    shakeSecond_ = true;
    Gear::Mat4 matrix;
    player_->cameras[kSecondaryCameraSlot]->viewObject()->matrixGetM44(&matrix);
    const Gear::Vec3 position{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    if (shakeFirst_) {
        lastPosition_ = position;
        shakeFirst_ = false;
    }

    // The displacement along the view's right (X, from -amplitude to amplitude) and up (Z, from a third of
    // -amplitude to amplitude)
    const f32 x = 2.0f * shakeAmplitude_ * g_zd_RandomTable.next() - shakeAmplitude_;
    const f32 zMin = -shakeAmplitude_ * (1.0f / 3.0f);
    const f32 z = (shakeAmplitude_ - zMin) * g_zd_RandomTable.next() + zMin;
    const Gear::Vec3 displaced = position + Gear::Vec3{matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)} * x +
                                 Gear::Vec3{matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)} * z;

    object->posSet(&displaced);
}

bool AppMountedWeapon::cameraOriginBlocked() const {
    // 0x10209F30: a three-metre ray from camera 0; true for a hit other than the player's puppet.
    if (!player_ || !player_->cameras[0] || !g_physics_Interface) return false;

    auto& physics = *g_physics_Interface;
    OBJ* view = player_->cameras[0]->viewObject();
    const Gear::Vec3 origin = view->posGet();
    const Gear::Vec3 delta = view->sightGet() * kOriginRayLength;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();

    ray->set(&origin, &delta);
    ray->commit();
    params->commit();
    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);

    bool blocked = false;
    if (result && result->countGet()) {
        OBJ* hit = result->hitGet(0)->objectGet();
        Puppet* puppet = player_->actor && player_->actor->puppet()
                             ? player_->actor->puppet()->puppetOfKind(kCurrentPuppetKind)
                             : nullptr;

        blocked = hit && hit != (puppet ? puppet->object : nullptr);
    }

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);

    return blocked;
}

void AppMountedWeapon::dispersionApply(Gear::Vec3& direction) {
    // 0x1020A100: clockwise about world Z, then about the original direction.
    const Gear::Vec3 original = direction;
    const f32 spread = evalCurve(weapon_->dispersionCurve_, dispersionTime_, 0);
    direction = rotateCW(direction, spread * kRadians * g_zd_RandomTable.next(), {0, 0, 1});
    direction = rotateCW(direction, g_zd_RandomTable.next() * kTurn, original);
}

void AppMountedWeapon::firingUpdate(f32 dt) {
    // 0x1020CA20
    weapon_->firing_ = true;
    if (!controller_->held(action::Fire) || !weapon_->canFire_) {
        firingStop();
        firing_ = reload_ = false;
        idle_ = true;
    }

    Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (controller_->held(action::Reload) && !reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ &&
        inventory && inventory->has(kAmmunitionItemType)) {
        firingStop();
        firing_ = idle_ = false;
        reload_ = true;
    }

    if (!firing_) return;

    if (shotDelay_ > 0) {
        shotDelay_ -= dt;
    } else if (weapon_->ammunition_ < 1 && weapon_->ammunition_ != -1) {
        firingStop();
        firing_ = reload_ = false;
        idle_ = true;
    } else {
        // A shot: the crosshair's kick, then the origin and the end of the aim ray
        const auto& ai = *g_AIFunctionTable;
        if (crosshairFrame_ - kCrosshairKick < crosshairMin_) crosshairFrame_ = crosshairMin_;
        crosshairFrame_ += kCrosshairKick;
        OBJ* view = player_->cameras[kSecondaryCameraSlot]->viewObject();
        Gear::Vec3 endpoint = view->sightGet();
        const Gear::Vec3 cameraPosition = view->posGet();
        Gear::Vec3 origin = cameraPosition;

        if (!cameraOriginBlocked()) {
            endpoint = endpoint * weapon_->range();
            ai.SKL_GlobalTranslationGet(weapon_->skeleton_, kMuzzleBone, &origin);
        }

        // Projectile_Base vt+0x78 (0x10045B30): only an original template can create a shot.
        OBJ* model = g_ai_EngineInterface->objectGet(weapon_->projectileKey_);
        OBJ* projectileObject = model && !ai.OBJ_IsDuplicated(model) ? ai.OBJ_DuplicatePosSet(model, &origin) : nullptr;

        if (projectileObject) {
            projectileObject->controlApplySet(true);
            projectileObject->controlRenderSet(true);
        }

        // The ray from the camera, spread by the dispersion, finds where the shot lands
        endpoint = endpoint * kAimRayScale;
        Gear::Vec3 rayDelta = endpoint;
        dispersionApply(rayDelta);
        auto& physics = *g_physics_Interface;
        auto* params = physics.queryParamsNew();
        auto* ray = physics.rayNew();

        ray->set(&cameraPosition, &rayDelta);
        ray->commit();
        params->commit();
        auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
        physics.queriesRun(0);
        if (result && result->countGet()) endpoint = result->hitGet(0)->position;

        // 0x1020CF09..0x1020CF4D subtracts the shot origin even on a ray miss.
        const Gear::Vec3 direction = endpoint - origin;
        if (auto* projectile = instanceOf<Projectile_Base>(projectileObject)) {
            Gear::Mat4 matrix;
            projectileObject->matrixGetM44(&matrix);
            ProjectileAttack attack;
            attack.damageCurve = weapon_->damageRangeCurve_;
            attack.damage = weapon_->damage_;
            projectile->launchBy(direction, matrix, weapon_->range(), attack,
                                 g_ai_EngineInterface->objectGet(weapon_->projectileEffectKey_), {}, player_->actor);
        }

        if (result) physics.resultRelease(result);
        physics.queryParamsRelease(params);
        physics.rayRelease(ray);

        // The shot's effects: the HUD, the shake, the flash, the casing, the rumble, the noise and the sounds
        hudDirty_ = true;
        cameraShake();
        rumble();
        weapon_->shotEffects();
        shotDelay_ = weapon_->shotDelay_;

        // 0x1020D0D0: BasicGlobal's constructor always allocates +0x40 (0x1018DB00).
        // The developer menu itself is not needed to read Universe's reflected cheat switch.
        const Universe* universe = Universe::instance();
        if (universe && universe->ammoUnlimited()) {
            if (!weapon_->ammunition_) weapon_->ammunition_ = kCheatAmmunition;
        } else if (BasicGlobal::instance()) {
            --weapon_->ammunition_;
        }
        CoopLink::mountedEvent(weapon_->object->saveKeyGet(), CoopLink::MountEvent::Shot, weapon_->ammunition_);
    }

    if (dispersionTime_ < g_AIFunctionTable->MTH_FloatCurveMaxXGet(weapon_->dispersionCurve_))
        dispersionTime_ += dt * kDispersionTimeRate;
}

}  // namespace Rabbids
