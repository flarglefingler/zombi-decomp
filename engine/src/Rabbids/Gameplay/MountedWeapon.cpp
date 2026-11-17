#include "Rabbids/Gameplay/MountedWeapon.h"

#include <algorithm>
#include <cmath>

#include "Abi/Inspection.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/GPE_Raven.h"

// MountedWeapon (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   mounted_weapon.cpp                (no class of its own)
//   mounted_weapon_heat.cpp      (no class of its own)
//   mounted_weapon_target.cpp  (no class of its own)

namespace Rabbids {

MountedWeapon::MountedWeapon(const reflx::View& values)
    : Entity(values, kClassName), enter_(values.structField("m_Enter_Callback")),
      exit_(values.structField("m_Exit_Callback")), rumble_(PadRumbleDescriptor::read(values, "m_RumbleStruct")) {
    // 0x10159CE0 / 0x1015B8B0: instance values over the class defaults.
    const Tuning t(values, kClassName);
    maxVerticalAngle_ = t.f("m_MaxVerticalAngle");
    maxHorizontalAngle_ = t.f("m_MaxHorizontalAngle");
    cameraFocal_ = t.f("m_CameraFocal");
    zoomFocal_ = t.f("m_ZoomFocal");
    zoomCurve_ = curveGet(t.key("m_FocalCurve_Zoom"));
    dezoomCurve_ = curveGet(t.key("m_FocalCurve_Dezoom"));
    projectileKey_ = t.key("m_Projectile");
    projectileEffectKey_ = t.key("m_Projectile_Effect");
    shotDelay_ = t.f("m_ProjectileDelay");
    magazineSize_ = t.i("m_ProjectileInMagazine");
    ammunitionAtStart_ = t.i("m_ProjectileInMagazineAtStart");
    damage_ = t.f("m_DamageNormal");

    dispersionCurve_ = curveGet(t.key("m_Curve_Dispersion"));
    damageRangeCurve_ = curveGet(t.key("m_Curve_DamageCoefByRange"));
    overheatingCurve_ = curveGet(t.key("m_Curve_Overheating"));
    coolingThreshold_ = t.f("m_Cooling_Threshold");
    hotColorCurve_ = curveGet(t.key("m_Curve_HotBarrelColor"));
    coldColorCurve_ = curveGet(t.key("m_Curve_ColdBarrelColor"));
    cameraLength_ = t.f("m_Camera_Length");
    cameraHeight_ = t.f("m_Camera_Height");
    aimLength_ = t.f("m_Camera_Length_Aim");
    aimHeight_ = t.f("m_Camera_Height_Aim");
    aimZoom_ = t.f("m_Camera_ZoomInAim");
    muzzleFlashKey_ = t.key("m_SFX_MuzzleFlash");
    smokeKey_ = t.key("m_SFX_Smoke");
    burningBarrelKey_ = t.key("m_SFX_BurningBarrel");
    cartridgeKey_ = t.key("m_SFX_Cartridge");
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
    heat_ = heatTime_ = barrelColor_ = 0;
    canFire_ = true;
    firing_ = result_ = smokeEnding_ = false;
    smoke_ = burning_ = nullptr;
    burningMaterials_.fill(0);
    bodyMaterials_.fill(0);
    if (MDF* visual = g_AIFunctionTable->OBJ_MDFGet(object, 3, 0)) {
        bodyMaterials_[0] = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, 0);
        bodyMaterials_[1] = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, 1);
    }

    sounds_.init(object);
}

void MountedWeapon::axesRead() {
    const auto& ai = *g_AIFunctionTable;
    ai.SKL_LocalSightGet(skeleton_, 0x00596A66, &rootSight_);
    ai.SKL_LocalSightGet(skeleton_, 0x4CA613DD, &barrelSight_);
    ai.SKL_LocalBankingGet(skeleton_, 0x4CA613DD, &barrelBank_);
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
    skeleton_ = ai.OBJ_MDFGet(object, 6, 0);
    axesRead();
    ai.SKL_GlobalSightGet(skeleton_, 0x4CA613DD, &barrelWorldSight_);
    ai.SKL_GlobalGet(skeleton_, 0x4CA613DD, &initialBarrel_);
    ai.SKL_GlobalGet(skeleton_, 0x4CA613DD, &currentBarrel_);
    animation_ = ai.OBJ_MDFGet(object, 7, 0);
    visual_ = ai.OBJ_MDFGet(object, 3, 0);
    action_ = ai.OBJ_MDFGet(object, 0xF, 0);
}

AppMountedWeapon* MountedWeapon::application() const {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<AppMountedWeapon*>(drc->applicationAt(19)) : nullptr;
}

void MountedWeapon::activate() {
    // 0x1015B190
    exitRequested_ = false;
    user_ = enter_.user();
    if (AppMountedWeapon* app = application()) {
        app->resultPointerSet(&result_);
        app->weaponSet(this);
    }

    g_AIFunctionTable->SKL_GlobalSet(skeleton_, 0x4CA613DD, &initialBarrel_);
    for (i64 material : bodyMaterials_) g_AIFunctionTable->MATANIM_SetInt(material, 1, 0x10000001, 0);
}

void MountedWeapon::exitRequest() {
    // 0x1015B240: restore the gun's two layer-1 materials on exit.
    exitRequested_ = true;
    if (AppMountedWeapon* app = application()) app->closingStart(g_AIFunctionTable->TIME_GetDT());
    for (i64 material : bodyMaterials_) g_AIFunctionTable->MATANIM_SetInt(material, 1, 0x10000001, 1);
}

void MountedWeapon::interactionEnd(bool abort) {
    // 0x1015B3C0: the abort closes the app without the normal exit's material writes.
    if (!abort) return;
    exitRequested_ = true;
    if (AppMountedWeapon* app = application()) app->closingStart(g_AIFunctionTable->TIME_GetDT());
}

void MountedWeapon::reloadReset(bool resetGun) {
    // 0x1015B2D0
    reloadRequested_ = reloading_ = false;
    if (!resetGun) return;
    const auto& ai = *g_AIFunctionTable;
    ai.ACT_CurSet(action_, 1, 0);
    sounds_.trackedStop();
    ai.SKL_GlobalSet(skeleton_, 0x4CA613DD, &initialBarrel_);
    axesRead();
    if (AppMountedWeapon* app = application()) app->axesReset();
}

void MountedWeapon::update1(f32 dt) {
    // 0x1015A340 / 0x1015B420. Only the enter callback gets an update here.
    heatUpdate(dt);
    enter_.baseSet(object->posGet(), object->sightGet());
    enter_.enable(user_ == nullptr);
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
    const Tuning t(values, kClassName);
    cameraLength_ = t.f("m_Camera_Length");
    cameraHeight_ = t.f("m_Camera_Height");
}

void MountedWeapon_Gun::reset() {
    // 0x1015C580: own fields only.
    skeleton_ = visual_ = nullptr;
    material_ = 0;
}

void MountedWeapon_Gun::start() {
    // 0x1015C4D0: own start, not Entity's AfterPhysics callback.
    const auto& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, 6, 0);
    visual_ = ai.OBJ_MDFGet(object, 3, 0);
    if (visual_) {
        ai.VIS_DrawMaskSet(visual_, 0, 0x1000000);
        material_ = ai.MATANIM_CreateInstanceAnim(visual_, 3);
    }
}

namespace {

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void MountedWeapon::heatUpdate(f32 dt) {
    // 0x1015A680: test the previous heat before advancing the heating/cooling curve.
    const auto& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatCurveMaxYGet(overheatingCurve_) <= heat_ && canFire_) {
        sounds_.playItem(2, false, nullptr, 0, false, -1);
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
    if (heating)
        heat_ += amount * dt;
    else if (heat_ <= 0)
        heat_ = 0;
    else
        heat_ -= amount * dt;

    const f32 color = evalCurve(canFire_ ? hotColorCurve_ : coldColorCurve_, heat_, 0);
    barrelColor_ = ai.MTH_FloatBlend(barrelColor_, color, dt * 5.0f);
    if (std::fabs(barrelColor_) <= 0.01f) barrelColor_ = 0;
    barrelColor_ = std::clamp(barrelColor_, 0.0f, 1.0f);
    barrelColorSet(barrelColor_);
    burningUpdate(barrelColor_);
}

void MountedWeapon::barrelColorSet(f32 value) {
    // 0x1015A960: submaterial 3, layers 0 and 1, float parameter 0x10006.
    if (!visual_) return;
    const auto& ai = *g_AIFunctionTable;
    ai.VIS_DrawMaskSet(visual_, 0, 0x1000000);
    if (const i64 material = ai.MATANIM_CreateInstanceAnim(visual_, 3)) {
        ai.MATANIM_SetFloat(material, 0, 0x10006, value);
        ai.MATANIM_SetFloat(material, 1, 0x10006, value);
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
        for (i64 material : burningMaterials_)
            if (material) ai.MATANIM_SetFloat(material, 0, 0x10006, value);
        return;
    }

    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, 0xF1F657E4, &bank);
    OBJ* model = g_ai_EngineInterface->objectGet(burningBarrelKey_);
    if (!model) return;
    burning = ai.OBJ_DuplicatePosSet(model, &position);
    burning_ = ai.OBJ_ObjRefGet(burning);
    burning->controlApplySet(true);
    burning->controlRenderSet(true);
    burning->posSet(&position);
    burning->sightBankingSet(&sight, &bank);
    if (animation_) ai.TBL_LinkCreate(animation_, 0xF1F657E4, burning);
    if (MDF* visual = ai.OBJ_MDFGet(burning, 3, 0))
        for (i64 i = 0; i < 3; ++i) burningMaterials_[size_t(i)] = ai.MATANIM_CreateInstanceAnim(visual, i);
    // The DLL returns after creation; the first color write is on the following update.
}

void MountedWeapon::smokeUpdate() {
    // 0x1015AF70: create and link once; subsequent overheat frames turn emission on.
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, 0xF1F657E4, &bank);
    smokeEnding_ = false;
    OBJ* model = g_ai_EngineInterface->objectGet(smokeKey_);
    if (!resolve(smoke_)) {
        if (!model) return;
        OBJ* smoke = ai.OBJ_DuplicatePosSet(model, &position);
        smoke_ = ai.OBJ_ObjRefGet(smoke);
        smoke->controlApplySet(true);
        smoke->controlRenderSet(true);
        if (animation_) ai.TBL_LinkCreate(animation_, 0xF1F657E4, smoke);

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
    MDF* par = ai.OBJ_MDFGet(smoke, 0xA, 0);
    const i64 count = ai.MDF_Geti(par, 0x32, 0);

    for (i64 i = 0; i < count; ++i) ai.MDF_Seti(par, 0x3A, i, on);
    if (!on) smokeEnding_ = true;
}

void MountedWeapon::smokeEndUpdate() {
    // 0x1015AD90: the PC overwrites the count for each PAR and tests the last one only.
    OBJ* smoke = resolve(smoke_);
    if (!smoke) return;
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(smoke, 0xA);
    if (!count) return;
    i64 particles = 0;
    for (i64 i = 0; i < count; ++i) particles = ai.PAR_NumActiveGet(ai.OBJ_MDFGet(smoke, 0xA, i));
    if (!particles) {
        smokeEnding_ = false;
        ai.OBJ_DestroyRequest(smoke);
        smoke_ = nullptr;
    }
}

bool MountedWeapon::targetHit() const {
    // 0x1015A490: a 150-m muzzle ray, mask 0x10000, context/world 0, one hit.
    Gear::Vec3 origin, sight;
    g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &origin);
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    const Gear::Vec3 delta = sight * 150.0f;
    auto& physics = *g_physics_Interface;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();

    ray->set(&origin, &delta);
    params->queryMaskSet(0x10000, 0);
    ray->commit();
    params->commit();
    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);
    bool target = result && result->countGet() != 0;
    if (target) {
        OBJ* hit = result->hitGet(0)->objectGet();
        if (BunnyPuppet* puppet = instanceOf<BunnyPuppet>(hit)) {
            if (puppet->category(6))
                target = false;
            else if (Actor* actor = dynamic_cast<Actor*>(puppet->entity()))
                target = actor->health() > 0;
        }

        if (target)
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(hit)) target = !raven->dead();
    }

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
    return target;
}

}  // namespace Rabbids
