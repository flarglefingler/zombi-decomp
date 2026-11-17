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

// AppMountedWeaponFire (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppMountedWeaponFire.cpp   (no class of its own)
//   AppMountedWeaponFire.cpp     (no class of its own)
//   AppMountedWeaponFire.cpp        (no class of its own)

namespace Rabbids {

void AppMountedWeapon::bodyBlend() {
    // 0x1020D1F0: these are raw puppet actions, not generic-action-map IDs.
    HumanPuppet* human = player_ && player_->actor ? player_->actor->puppet() : nullptr;
    if (!human || !weapon_) return;
    const i32 action = firing_ ? 0x179 : 0x178;
    Puppet* puppet = human->puppetOfKind(0);
    if (!puppet) return;
    if (human->actions().action() != action) {
        human->playAction(action, false, false, 0);  // 0x1025BF60 -> vt+0x128
        return;
    }

    const auto& ai = *g_AIFunctionTable;
    Gear::Mat4 local, global;
    ai.SKL_LocalGet(weapon_->skeleton_, 0x4CA613DD, &local);
    ai.SKL_GlobalGet(weapon_->skeleton_, 0x4CA613DD, &global);
    const Gear::Vec3 initialWorld{weapon_->barrelWorldSight_.x, weapon_->barrelWorldSight_.y, 0};
    const Gear::Vec3 currentWorld{global.at(0, 1), global.at(1, 1), 0};
    const f32 yaw = -vecAngle(initialWorld, currentWorld, {0, 0, 1});
    const Gear::Vec3 initialLocal{0, weapon_->barrelSight_.y, weapon_->barrelSight_.z};
    const Gear::Vec3 currentLocal{0, local.at(1, 1), local.at(2, 1)};
    const f32 pitch = vecAngle(initialLocal, currentLocal, {1, 0, 0});
    const f32 horizontal = weapon_->maxHorizontalAngle_ * 0.017453292f;
    const f32 vertical = weapon_->maxVerticalAngle_ * -0.017453292f;
    const f32 slope = vertical / horizontal;
    Gear::Vec3 a, b;
    i32 quadrant;

    if (-slope * yaw < pitch) {
        if (pitch <= slope * yaw) {
            quadrant = 2;
            a = {horizontal, vertical, 0};
            b = {horizontal, -vertical, 0};
        } else {
            quadrant = 3;
            a = {horizontal, -vertical, 0};
            b = {-horizontal, -vertical, 0};
        }
    } else if (slope * yaw <= pitch) {
        quadrant = 4;
        a = {-horizontal, -vertical, 0};
        b = {-horizontal, vertical, 0};
    } else {
        quadrant = 1;
        a = {-horizontal, vertical, 0};
        b = {horizontal, vertical, 0};
    }

    std::array<f32, 5> weights{};
    const Gear::Vec3 aim{yaw, pitch, 0};
    if (Gear::dot(a, a) == 0 || Gear::dot(b, b) == 0 || Gear::dot(aim, aim) == 0 ||
        (std::fabs(yaw / horizontal) <= 0.001f && std::fabs(pitch / vertical) <= 0.001f)) {
        weights[0] = 1;
    } else {
        const f32 area = Gear::length(Gear::cross(a, b)) * 0.5f;
        if (area != 0) {
            const f32 areaA = Gear::length(Gear::cross(a, aim)) * 0.5f;
            const f32 areaB = Gear::length(Gear::cross(b, aim)) * 0.5f;
            weights[0] = (area - (areaB + areaA)) / area;
            switch (quadrant) {
                case 1:
                    weights[4] = areaB / area;
                    weights[3] = areaA / area;
                    break;
                case 2:
                    weights[1] = areaB / area;
                    weights[4] = areaA / area;
                    break;
                case 3:
                    weights[2] = areaB / area;
                    weights[1] = areaA / area;
                    break;
                case 4:
                    weights[2] = areaA / area;
                    weights[3] = areaB / area;
                    break;
            }
        }
    }

    for (i32 i = 0; i < 5; ++i) puppet->actionVariableSet(action, i, std::max(0.0f, weights[i]));
}

namespace {

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void AppMountedWeapon::muzzleFlash() {
    // 0x1020C2D0: a fresh muzzle effect for each shot, oriented with world up.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight;
    const Gear::Vec3 up{0, 0, 1};

    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0xF1F657E4, &sight);
    OBJ* model = g_ai_EngineInterface->objectGet(weapon_->muzzleFlashKey_);
    if (!model) return;
    OBJ* flash = ai.OBJ_DuplicatePosSet(model, &position);
    flash->controlApplySet(true);
    flash->controlRenderSet(true);
    flash->sightBankingSet(&sight, &up);
    if (weapon_->animation_) ai.TBL_LinkCreate(weapon_->animation_, 0xF1F657E4, flash);
}

void AppMountedWeapon::cartridgeUpdate() {
    // 0x1020C0D0: reuse the casing emitter; its attachment is distinct from the muzzle.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0xF70A8149, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0xF70A8149, &sight);
    ai.SKL_GlobalBankingGet(weapon_->skeleton_, 0xF70A8149, &bank);
    cartridgeEnding_ = false;
    OBJ* cartridge = resolve(cartridge_);
    if (!cartridge) {
        OBJ* model = g_ai_EngineInterface->objectGet(weapon_->cartridgeKey_);
        if (!model) return;
        cartridge = ai.OBJ_DuplicatePosSet(model, &position);
        cartridge_ = ai.OBJ_ObjRefGet(cartridge);
        cartridge->controlApplySet(true);
        cartridge->controlRenderSet(true);
        cartridge->posSet(&position);
        cartridge->sightBankingSet(&sight, &bank);
        if (weapon_->animation_) ai.TBL_LinkCreate(weapon_->animation_, 0xF70A8149, cartridge);

        return;
    }

    cartridgeEmissionSet(true);
    cartridge->posSet(&position);
    cartridge->sightBankingSet(&sight, &bank);
}

void AppMountedWeapon::cartridgeEmissionSet(bool on) {
    // 0x1020BFA0: every sub-system in the rank-0 PAR modifier.
    OBJ* cartridge = resolve(cartridge_);
    if (!cartridge) return;
    const auto& ai = *g_AIFunctionTable;
    MDF* par = ai.OBJ_MDFGet(cartridge, 0xA, 0);
    const i64 count = ai.MDF_Geti(par, 0x32, 0);

    for (i64 i = 0; i < count; ++i) ai.MDF_Seti(par, 0x3A, i, on);
    if (!on) cartridgeEnding_ = true;
}

void AppMountedWeapon::cartridgeEndUpdate() {
    // 0x1020BEF0: as with the barrel smoke, only the last PAR's count is tested.
    OBJ* cartridge = resolve(cartridge_);
    if (!cartridge) return;
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(cartridge, 0xA);
    if (!count) return;
    i64 particles = 0;
    for (i64 i = 0; i < count; ++i) particles = ai.PAR_NumActiveGet(ai.OBJ_MDFGet(cartridge, 0xA, i));
    if (!particles) cartridgeDestroy();
}

void AppMountedWeapon::cartridgeDestroy() {
    // 0x1020C060
    if (OBJ* cartridge = resolve(cartridge_)) {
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
    if (player_ && player_->actor) player_->actor->shakeAdd(18, 4, 0.2f, false);
    if (!player_ || !player_->cameras[1]) return;
    shakeSecond_ = true;
    Gear::Mat4 matrix;
    player_->cameras[1]->viewObject()->matrixGetM44(&matrix);
    const Gear::Vec3 position{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    if (shakeFirst_) {
        lastPosition_ = position;
        shakeFirst_ = false;
    }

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
    const Gear::Vec3 delta = view->sightGet() * 3.0f;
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

void AppMountedWeapon::dispersionApply(Gear::Vec3& direction) {
    // 0x1020A100: clockwise about world Z, then about the original direction.
    const Gear::Vec3 original = direction;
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
        Gear::Vec3 endpoint = view->sightGet();
        const Gear::Vec3 cameraPosition = view->posGet();
        Gear::Vec3 origin = cameraPosition;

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

}  // namespace Rabbids
