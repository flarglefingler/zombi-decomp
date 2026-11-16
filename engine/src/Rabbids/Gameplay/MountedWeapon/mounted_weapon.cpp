#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"

#include "Abi/Inspection.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/Tuning.h"

namespace rabbids {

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
    rabbids::methodsRegister(kClassName, methods);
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

}  // namespace rabbids
