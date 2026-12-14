#include "Rabbids/Gameplay/MountedWeapon.h"

#include <algorithm>
#include <cmath>

#include "Abi/Inspection.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/GPE_Raven.h"

// MountedWeapon (source): the mounted gun the player climbs behind (the two classes of the DLL's family).
// MountedWeapon (rabbids::MountedWeapon, constructor 0x1015B8B0 over 0x10159CE0, class 0x6CC64EB0) owns the
// interaction, the heat and overheat (0x1015A680..0x1015AF70, the barrel colour, the burning and smoke effects) and
// the target search (0x1015A490); its constructor, reset, init and the enter / exit callbacks come first, then the
// overheat, then the target search. MountedWeapon_Gun (rabbids::MountedWeapon_Gun, 0x1015C5E0, class 0xB8A8AE0B)
// is the gun's separate puppet entity.
// Was: mounted_weapon.cpp (the class), mounted_weapon_heat.cpp (the overheat), mounted_weapon_target.cpp (the
// target search).
// Docs: docs/gameplay/firearms.md, Mounted-gun live fixes.

namespace Rabbids {

namespace {

// The modifier types the gun asks its object for (OBJ_MDFGet's type argument).
constexpr i64 kVisualModifierType = 3;     // the gun's visual (body and barrel materials)
constexpr i64 kSkeletonModifierType = 6;   // the skeleton the bones below belong to
constexpr i64 kAnimationModifierType = 7;  // the table that smoke and burning objects are linked to
constexpr i64 kActionModifierType = 0xF;   // the action kit (reload's ACT_CurSet)
constexpr i64 kParticleModifierType = 0xA; // the smoke object's PAR modifiers (0x1015AE40, 0x1015AD90)

// The skeleton's bones (the hashes of their names).
constexpr i64 kRootBone = 0x00596A66;   // read in axesRead (0x1015B4F0)
constexpr i64 kBarrelBone = 0x4CA613DD; // the barrel: its sight and banking, its global transform

// The muzzle: the burning and smoke effects follow it, the target ray starts at it.
constexpr i64 kMuzzleBone = 0xF1F657E4;

// The material parameters the gun writes (MATANIM_SetFloat / MATANIM_SetInt).
constexpr i64 kBarrelColorParameter = 0x10006;     // 0x1015A960: float parameter of the barrel's submaterial
constexpr i64 kLayerSwitchParameter = 0x10000001;  // a layer on or off (0x1015B190, 0x1015B240)
constexpr i64 kBarrelSubmaterial = 3;              // the barrel's submaterial of the gun's visual
constexpr i64 kBurningMaterialCount = 3;           // the burning object's material instances (0x1015AA10)

// The draw-mask bit cleared on the gun's visual (VIS_DrawMaskSet's clear argument; 0x1015A960, 0x1015C4D0).
constexpr i64 kHiddenDrawBit = 0x1000000;

// The smoke object's particle parameters (MDF_Geti / MDF_Seti, 0x1015AE40).
constexpr i64 kParticleSystemCount = 0x32;    // how many sub-systems the PAR modifier has
constexpr i64 kParticleSystemEmission = 0x3A; // a sub-system's emission on or off

// The target ray (0x1015A490): 150 m long, its physics query mask.
constexpr f32 kTargetRayLength = 150.0f;
constexpr u32 kTargetQueryMask = 0x10000; // [I] untraced: which layers the mask selects

// The barrel's colour moves towards its curve at this rate per second, and snaps to 0 under this value
// (0x1015A680).
constexpr f32 kBarrelColorBlendRate = 5.0f;
constexpr f32 kBarrelColorSnap = 0.01f;

// The DRC application slot of the mounted weapon's application (DRCManager::applicationAt).
constexpr i32 kMountedWeaponApplication = 19;

// The gun's own sound kit item that plays when the barrel overheats (0x1015A680). [I] untraced: the item's name.
constexpr i32 kOverheatSoundItem = 2;

// The action category that stops a puppet from being a target (the category test of 0x1015A490).
constexpr i32 kExcludedActionCategory = 6;

OBJ* resolve(OBJRef* reference) { return reference ? g_AIFunctionTable->SCR_ObjRefResolve(reference) : nullptr; }

}  // namespace

MountedWeapon::MountedWeapon(const reflx::View& values)
    : Entity(values, kClassName), enter_(values.structField("m_Enter_Callback")),
      exit_(values.structField("m_Exit_Callback")), rumble_(PadRumbleDescriptor::read(values, "m_RumbleStruct")) {
    // 0x10159CE0 / 0x1015B8B0: instance values over the class defaults.
    const Tuning tuning(values, kClassName);
    maxVerticalAngle_ = tuning.readFloat("m_MaxVerticalAngle");
    maxHorizontalAngle_ = tuning.readFloat("m_MaxHorizontalAngle");
    cameraFocal_ = tuning.readFloat("m_CameraFocal");
    zoomFocal_ = tuning.readFloat("m_ZoomFocal");
    zoomCurve_ = curveGet(tuning.readKey("m_FocalCurve_Zoom"));
    dezoomCurve_ = curveGet(tuning.readKey("m_FocalCurve_Dezoom"));
    projectileKey_ = tuning.readKey("m_Projectile");
    projectileEffectKey_ = tuning.readKey("m_Projectile_Effect");
    shotDelay_ = tuning.readFloat("m_ProjectileDelay");
    magazineSize_ = tuning.readInt("m_ProjectileInMagazine");
    ammunitionAtStart_ = tuning.readInt("m_ProjectileInMagazineAtStart");
    damage_ = tuning.readFloat("m_DamageNormal");

    dispersionCurve_ = curveGet(tuning.readKey("m_Curve_Dispersion"));
    damageRangeCurve_ = curveGet(tuning.readKey("m_Curve_DamageCoefByRange"));
    overheatingCurve_ = curveGet(tuning.readKey("m_Curve_Overheating"));
    coolingThreshold_ = tuning.readFloat("m_Cooling_Threshold");
    hotColorCurve_ = curveGet(tuning.readKey("m_Curve_HotBarrelColor"));
    coldColorCurve_ = curveGet(tuning.readKey("m_Curve_ColdBarrelColor"));
    cameraLength_ = tuning.readFloat("m_Camera_Length");
    cameraHeight_ = tuning.readFloat("m_Camera_Height");
    aimLength_ = tuning.readFloat("m_Camera_Length_Aim");
    aimHeight_ = tuning.readFloat("m_Camera_Height_Aim");
    aimZoom_ = tuning.readFloat("m_Camera_ZoomInAim");
    muzzleFlashKey_ = tuning.readKey("m_SFX_MuzzleFlash");
    smokeKey_ = tuning.readKey("m_SFX_Smoke");
    burningBarrelKey_ = tuning.readKey("m_SFX_BurningBarrel");
    cartridgeKey_ = tuning.readKey("m_SFX_Cartridge");
}

void MountedWeapon::stateGet(MountedWeaponState* out) const {
    *out = {ammunition_,           heat_,          occupied(),         canFire_,       enter_.enabled(),
            exit_.enabled(),       enter_.point(), enter_.direction(), enter_.range(), enter_.angle(),
            enter_.allowedAngle(), enter_.type()};
}

void MountedWeapon::reset() {
    // 0x1015B720 does not call Entity's reset.
    skeleton_ = animation_ = visual_ = action_ = nullptr;
    user_ = nullptr;
    remote_ = remoteReload_ = localMounted_ = false;
    cartridge_ = nullptr;
    cartridgeEnding_ = false;
    heat_ = heatTime_ = barrelColor_ = 0;
    canFire_ = true;
    firing_ = result_ = smokeEnding_ = false;
    smoke_ = burning_ = nullptr;
    burningMaterials_.fill(0);
    bodyMaterials_.fill(0);

    if (MDF* visual = g_AIFunctionTable->OBJ_MDFGet(object, kVisualModifierType, 0)) {
        bodyMaterials_[0] = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, 0);
        bodyMaterials_[1] = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, 1);
    }

    sounds_.init(object);
}

void MountedWeapon::axesRead() {
    const auto& ai = *g_AIFunctionTable;
    ai.SKL_LocalSightGet(skeleton_, kRootBone, &rootSight_);
    ai.SKL_LocalSightGet(skeleton_, kBarrelBone, &barrelSight_);
    ai.SKL_LocalBankingGet(skeleton_, kBarrelBone, &barrelBank_);
}

void MountedWeapon::init() {
    // 0x1015B4F0: the callbacks are embedded, not separate world objects.
    ammunition_ = ammunitionAtStart_;
    reloadRequested_ = reloading_ = false;

    enter_.objectSet(object, modifier);
    enter_.reset();
    enter_.activationSet([this] { activate(); });
    enter_.endSet([this](bool abort) { interactionEnd(abort); });
    enter_.enable(true);

    exit_.objectSet(object, modifier);
    exit_.reset();
    exit_.activationSet([this] { exitRequest(); });
    exit_.enable(false);

    // Both embedded callbacks register the owner's named method through 0x10161D40.
    // 0x10159CB0 dispatches to both templates; one registration performs that cleanup.
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);

    const auto& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeletonModifierType, 0);
    axesRead();
    ai.SKL_GlobalSightGet(skeleton_, kBarrelBone, &barrelWorldSight_);
    ai.SKL_GlobalGet(skeleton_, kBarrelBone, &initialBarrel_);
    ai.SKL_GlobalGet(skeleton_, kBarrelBone, &currentBarrel_);
    animation_ = ai.OBJ_MDFGet(object, kAnimationModifierType, 0);
    visual_ = ai.OBJ_MDFGet(object, kVisualModifierType, 0);
    action_ = ai.OBJ_MDFGet(object, kActionModifierType, 0);
}

AppMountedWeapon* MountedWeapon::application() const {
    DRCManager* drcManager = DRCManager::instance();

    return drcManager ? dynamic_cast<AppMountedWeapon*>(drcManager->applicationAt(kMountedWeaponApplication)) : nullptr;
}

void MountedWeapon::activate() {
    // 0x1015B190
    exitRequested_ = false;
    user_ = enter_.user();
    localMounted_ = true;

    if (AppMountedWeapon* gamepadApplication = application()) {
        gamepadApplication->resultPointerSet(&result_);
        gamepadApplication->weaponSet(this);
    }

    g_AIFunctionTable->SKL_GlobalSet(skeleton_, kBarrelBone, &initialBarrel_);

    for (i64 material : bodyMaterials_) g_AIFunctionTable->MATANIM_SetInt(material, 1, kLayerSwitchParameter, 0);
}

void MountedWeapon::exitRequest() {
    // 0x1015B240: restore the gun's two layer-1 materials on exit.
    exitRequested_ = true;

    if (AppMountedWeapon* gamepadApplication = application()) {
        gamepadApplication->closingStart(g_AIFunctionTable->TIME_GetDT());
    }

    for (i64 material : bodyMaterials_) g_AIFunctionTable->MATANIM_SetInt(material, 1, kLayerSwitchParameter, 1);
}

void MountedWeapon::interactionEnd(bool abort) {
    // 0x1015B3C0: the abort closes the app without the normal exit's material writes.
    if (!abort) return;

    exitRequested_ = true;

    if (AppMountedWeapon* gamepadApplication = application()) {
        gamepadApplication->closingStart(g_AIFunctionTable->TIME_GetDT());
    }
}

void MountedWeapon::reloadReset(bool resetGun) {
    // 0x1015B2D0
    reloadRequested_ = reloading_ = false;
    if (!resetGun) return;

    const auto& ai = *g_AIFunctionTable;
    ai.ACT_CurSet(action_, 1, 0);
    sounds_.trackedStop();
    ai.SKL_GlobalSet(skeleton_, kBarrelBone, &initialBarrel_);
    axesRead();

    if (AppMountedWeapon* gamepadApplication = application()) gamepadApplication->axesReset();
}

void MountedWeapon::update1(f32 dt) {
    // 0x1015A340 / 0x1015B420. Only the enter callback gets an update here.
    // A dropped operator cannot send the normal leave event.
    if (remote_ && (remoteTimeout_ -= dt) <= 0) remoteRelease(ammunition_);
    heatUpdate(dt);

    enter_.baseSet(object->posGet(), object->sightGet());
    enter_.enable(user_ == nullptr && !remote_);
    if (remote_ && cartridgeEnding_) cartridgeEndUpdate();
    exit_.baseSet(object->posGet(), object->sightGet());
    exit_.enable(user_ != nullptr);

    if (smokeEnding_) smokeEndUpdate();

    enter_.callbackUpdate(dt);
}

f32 MountedWeapon::range() const {
    // 0x1015A470
    return damageRangeCurve_ ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(damageRangeCurve_) : 0;
}

void MountedWeapon::beforeDestroy(ai::Model* model) {
    // 0x10159CB0 -> 0x1015A3C0: both callbacks' vt+0xF4.
    auto* weapon = static_cast<MountedWeapon*>(model);
    if (weapon->remote_) {
        weapon->stopEffects();
        weapon->cartridgeDestroy();
    }
    weapon->enter_.beforeDestroy();
    weapon->exit_.beforeDestroy();
}

void MountedWeapon::methodsRegister() {
    static reflx::Method methods[] = {
        {"BeforeDestroy_InteractiveTemplate_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             beforeDestroy(model);
             return 0;
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

MountedWeapon_Gun::MountedWeapon_Gun(const reflx::View& values) : Entity(values, kClassName) {
    // 0x1015C5B0 / 0x1015C5E0
    const Tuning tuning(values, kClassName);
    cameraLength_ = tuning.readFloat("m_Camera_Length");
    cameraHeight_ = tuning.readFloat("m_Camera_Height");
}

void MountedWeapon_Gun::reset() {
    // 0x1015C580: own fields only.
    skeleton_ = visual_ = nullptr;
    material_ = 0;
}

void MountedWeapon_Gun::start() {
    // 0x1015C4D0: own start, not Entity's AfterPhysics callback.
    const auto& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeletonModifierType, 0);
    visual_ = ai.OBJ_MDFGet(object, kVisualModifierType, 0);

    if (visual_) {
        ai.VIS_DrawMaskSet(visual_, 0, kHiddenDrawBit);
        material_ = ai.MATANIM_CreateInstanceAnim(visual_, kBarrelSubmaterial);
    }
}

void MountedWeapon::heatUpdate(f32 dt) {
    // 0x1015A680: test the previous heat before advancing the heating/cooling curve.
    const auto& ai = *g_AIFunctionTable;

    if (ai.MTH_FloatCurveMaxYGet(overheatingCurve_) <= heat_ && canFire_) {
        sounds_.playItem(kOverheatSoundItem, false, nullptr, 0, false, -1);
        canFire_ = false;
    }

    if (heat_ <= coolingThreshold_ && !canFire_) {
        smokeEmissionSet(false);
        canFire_ = true;
    }

    if (!canFire_) smokeUpdate();

    const bool heating = firing_ && canFire_;
    heatTime_ = std::clamp(heatTime_ + (heating ? dt : -dt), 0.0f, ai.MTH_FloatCurveMaxXGet(overheatingCurve_));
    const f32 amount = std::clamp(evalCurve(overheatingCurve_, heatTime_, 0), 0.0f, 1.0f);

    if (heating) {
        heat_ += amount * dt;
    } else if (heat_ <= 0) {
        heat_ = 0;
    } else {
        heat_ -= amount * dt;
    }

    const f32 color = evalCurve(canFire_ ? hotColorCurve_ : coldColorCurve_, heat_, 0);
    barrelColor_ = ai.MTH_FloatBlend(barrelColor_, color, dt * kBarrelColorBlendRate);

    if (std::fabs(barrelColor_) <= kBarrelColorSnap) barrelColor_ = 0;

    barrelColor_ = std::clamp(barrelColor_, 0.0f, 1.0f);
    barrelColorSet(barrelColor_);
    burningUpdate(barrelColor_);
}

void MountedWeapon::barrelColorSet(f32 value) {
    // 0x1015A960: submaterial 3, layers 0 and 1, float parameter 0x10006.
    if (!visual_) return;

    const auto& ai = *g_AIFunctionTable;
    ai.VIS_DrawMaskSet(visual_, 0, kHiddenDrawBit);

    if (const i64 material = ai.MATANIM_CreateInstanceAnim(visual_, kBarrelSubmaterial)) {
        ai.MATANIM_SetFloat(material, 0, kBarrelColorParameter, value);
        ai.MATANIM_SetFloat(material, 1, kBarrelColorParameter, value);
    }
}

void MountedWeapon::burningUpdate(f32 value) {
    // 0x1015AA10: a separate visual follows the muzzle, with three material instances.
    const auto& ai = *g_AIFunctionTable;
    OBJ* burning = resolve(burning_);

    if (value <= 0) {
        if (burning) {
            ai.OBJ_DestroyRequest(burning);
            burning_ = nullptr;
            burningMaterials_.fill(0);
        }

        return;
    }

    if (burning) {
        for (i64 material : burningMaterials_) {
            if (material) ai.MATANIM_SetFloat(material, 0, kBarrelColorParameter, value);
        }

        return;
    }

    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, kMuzzleBone, &position);
    ai.SKL_GlobalSightGet(skeleton_, kMuzzleBone, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, kMuzzleBone, &bank);

    OBJ* model = g_ai_EngineInterface->objectGet(burningBarrelKey_);
    if (!model) return;

    burning = ai.OBJ_DuplicatePosSet(model, &position);
    burning_ = ai.OBJ_ObjRefGet(burning);
    burning->controlApplySet(true);
    burning->controlRenderSet(true);
    burning->posSet(&position);
    burning->sightBankingSet(&sight, &bank);

    if (animation_) ai.TBL_LinkCreate(animation_, kMuzzleBone, burning);

    if (MDF* visual = ai.OBJ_MDFGet(burning, kVisualModifierType, 0)) {
        for (i64 i = 0; i < kBurningMaterialCount; ++i) {
            burningMaterials_[size_t(i)] = ai.MATANIM_CreateInstanceAnim(visual, i);
        }
    }

    // The DLL returns after creation; the first color write is on the following update.
}

void MountedWeapon::smokeUpdate() {
    // 0x1015AF70: create and link once; subsequent overheat frames turn emission on.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, kMuzzleBone, &position);
    ai.SKL_GlobalSightGet(skeleton_, kMuzzleBone, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, kMuzzleBone, &bank);
    smokeEnding_ = false;

    OBJ* model = g_ai_EngineInterface->objectGet(smokeKey_);

    if (!resolve(smoke_)) {
        if (!model) return;

        OBJ* smoke = ai.OBJ_DuplicatePosSet(model, &position);
        smoke_ = ai.OBJ_ObjRefGet(smoke);
        smoke->controlApplySet(true);
        smoke->controlRenderSet(true);

        if (animation_) ai.TBL_LinkCreate(animation_, kMuzzleBone, smoke);

        return;
    }

    smokeEmissionSet(true);

    // The PC function addresses +0x72C (the template), not +0x79C (the smoke copy).
    if (model) {
        model->posSet(&position);
        model->sightBankingSet(&sight, &bank);
    }
}

void MountedWeapon::smokeEmissionSet(bool on) {
    // 0x1015AE40: the rank-0 PAR modifier, each of its sub-system indices.
    OBJ* smoke = resolve(smoke_);
    if (!smoke) return;

    const auto& ai = *g_AIFunctionTable;
    MDF* particles = ai.OBJ_MDFGet(smoke, kParticleModifierType, 0);
    const i64 systemCount = ai.MDF_Geti(particles, kParticleSystemCount, 0);

    for (i64 i = 0; i < systemCount; ++i) ai.MDF_Seti(particles, kParticleSystemEmission, i, on);

    if (!on) smokeEnding_ = true;
}

void MountedWeapon::smokeEndUpdate() {
    // 0x1015AD90: the PC overwrites the count for each PAR and tests the last one only.
    OBJ* smoke = resolve(smoke_);
    if (!smoke) return;

    const auto& ai = *g_AIFunctionTable;
    const i64 modifierCount = ai.OBJ_MdfCountGetByType(smoke, kParticleModifierType);
    if (!modifierCount) return;

    i64 activeParticles = 0;

    for (i64 i = 0; i < modifierCount; ++i) {
        activeParticles = ai.PAR_NumActiveGet(ai.OBJ_MDFGet(smoke, kParticleModifierType, i));
    }

    if (!activeParticles) {
        smokeEnding_ = false;
        ai.OBJ_DestroyRequest(smoke);
        smoke_ = nullptr;
    }
}

bool MountedWeapon::targetHit() const {
    // 0x1015A490: a 150-m muzzle ray, mask 0x10000, context/world 0, one hit.
    Gear::Vec3 origin, sight;
    g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, kMuzzleBone, &origin);
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, kMuzzleBone, &sight);
    const Gear::Vec3 delta = sight * kTargetRayLength;
    auto& physics = *g_physics_Interface;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();

    ray->set(&origin, &delta);
    params->queryMaskSet(kTargetQueryMask, 0);
    ray->commit();
    params->commit();

    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);
    bool target = result && result->countGet() != 0;

    if (target) {
        OBJ* hit = result->hitGet(0)->objectGet();

        if (BunnyPuppet* puppet = instanceOf<BunnyPuppet>(hit)) {
            if (puppet->category(kExcludedActionCategory)) {
                target = false;
            } else if (Actor* actor = dynamic_cast<Actor*>(puppet->entity())) {
                target = actor->health() > 0;
            }
        }

        if (target) {
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(hit)) target = !raven->dead();
        }
    }

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);

    return target;
}

}  // namespace Rabbids
