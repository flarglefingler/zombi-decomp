#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include "Rabbids/Library/interfaces.h"

#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/projectile_base.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

bool AppMountedWeapon::cameraOriginBlocked() const {
    // 0x10209F30: a three-metre ray from camera 0; true for a hit other than the player's puppet.
    if (!player_ || !player_->cameras[0] || !g_physics_Interface) return false;
    auto& physics = *g_physics_Interface;
    OBJ* view = player_->cameras[0]->viewObject();
    const core::Vec3 origin = view->posGet();
    const core::Vec3 delta = view->sightGet() * 3.0f;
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
        Puppet* puppet =
            player_->actor && player_->actor->puppet() ? player_->actor->puppet()->puppetOfKind(0) : nullptr;

        blocked = hit && hit != (puppet ? puppet->object : nullptr);
    }

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
    return blocked;
}

void AppMountedWeapon::dispersionApply(core::Vec3& direction) {
    // 0x1020A100: clockwise about world Z, then about the original direction.
    const core::Vec3 original = direction;
    const f32 spread = evalCurve(weapon_->dispersionCurve_, dispersionTime_, 0);
    direction = rotateCW(direction, spread * 0.017453292f * g_zd_RandomTable.next(), {0, 0, 1});
    direction = rotateCW(direction, g_zd_RandomTable.next() * 6.2831855f, original);
}

void AppMountedWeapon::firingUpdate(f32 dt) {
    // 0x1020CA20
    weapon_->firing_ = true;
    if (!controller_->held(6) || !weapon_->canFire_) {
        firingStop();
        firing_ = reload_ = false;
        idle_ = true;
    }

    Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (controller_->held(20) && !reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory &&
        inventory->has(110)) {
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
        const auto& ai = *g_AIFunctionTable;
        if (crosshairFrame_ - 50 < crosshairMin_) crosshairFrame_ = crosshairMin_;
        crosshairFrame_ += 50;
        OBJ* view = player_->cameras[1]->viewObject();
        core::Vec3 endpoint = view->sightGet();
        const core::Vec3 cameraPosition = view->posGet();
        core::Vec3 origin = cameraPosition;

        if (!cameraOriginBlocked()) {
            endpoint = endpoint * weapon_->range();
            ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0xF1F657E4, &origin);
        }

        // Projectile_Base vt+0x78 (0x10045B30): only an original template can create a shot.
        OBJ* model = g_ai_EngineInterface->objectGet(weapon_->projectileKey_);
        OBJ* projectileObject = model && !ai.OBJ_IsDuplicated(model) ? ai.OBJ_DuplicatePosSet(model, &origin) : nullptr;

        if (projectileObject) {
            projectileObject->controlApplySet(true);
            projectileObject->controlRenderSet(true);
        }

        endpoint = endpoint * 100.0f;
        core::Vec3 rayDelta = endpoint;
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
        const core::Vec3 direction = endpoint - origin;
        if (auto* projectile = instanceOf<Projectile_Base>(projectileObject)) {
            core::Mat4 matrix;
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

        hudDirty_ = true;
        cameraShake();
        muzzleFlash();
        cartridgeUpdate();
        rumble();
        if (InterestManager* interests = InterestManager::instance())
            interests->emit(weapon_->object->posGet(), 2.0f, 40.0f, 50.0f, 0, false, nullptr, 0x110, nullptr);
        weapon_->sounds_.play(weapon_->shots_, 0, weapon_->object, 0, false, -1, -1, -1, 0);
        weapon_->sounds_.play(weapon_->firingSound_, 3, weapon_->object, 0, false, -1, -1, -1, 0);
        shotDelay_ = weapon_->shotDelay_;

        // 0x1020D0D0: BasicGlobal's constructor always allocates +0x40 (0x1018DB00).
        // The developer menu itself is not needed to read Universe's reflected cheat switch.
        const Universe* universe = Universe::instance();
        if (universe && universe->ammoUnlimited()) {
            if (!weapon_->ammunition_) weapon_->ammunition_ = 999;
        } else if (BasicGlobal::instance()) {
            --weapon_->ammunition_;
        }
    }

    if (dispersionTime_ < g_AIFunctionTable->MTH_FloatCurveMaxXGet(weapon_->dispersionCurve_))
        dispersionTime_ += dt * 2.0f;
}

}  // namespace rabbids
