#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"

#include <algorithm>
#include <cmath>

#include "rabbids/curves.h"

namespace rabbids {
namespace {

zd_OBJ* resolve(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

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
    zd_OBJ* burning = resolve(burning_);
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

    core::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, 0xF1F657E4, &bank);
    zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(burningBarrelKey_);
    if (!model) return;
    burning = ai.OBJ_DuplicatePosSet(model, &position);
    burning_ = ai.OBJ_ObjRefGet(burning);
    burning->zd_ControlApplySet(true);
    burning->zd_ControlRenderSet(true);
    burning->zd_PosSet(&position);
    burning->zd_SightBankingSet(&sight, &bank);
    if (animation_) ai.TBL_LinkCreate(animation_, 0xF1F657E4, burning);
    if (zd_MDF* visual = ai.OBJ_MDFGet(burning, 3, 0))
        for (i64 i = 0; i < 3; ++i) burningMaterials_[size_t(i)] = ai.MATANIM_CreateInstanceAnim(visual, i);
    // The DLL returns after creation; the first color write is on the following update.
}

void MountedWeapon::smokeUpdate() {
    // 0x1015AF70: create and link once; subsequent overheat frames turn emission on.
    const auto& ai = *g_AIFunctionTable;
    core::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    ai.SKL_GlobalBankingGet(skeleton_, 0xF1F657E4, &bank);
    smokeEnding_ = false;
    zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(smokeKey_);
    if (!resolve(smoke_)) {
        if (!model) return;
        zd_OBJ* smoke = ai.OBJ_DuplicatePosSet(model, &position);
        smoke_ = ai.OBJ_ObjRefGet(smoke);
        smoke->zd_ControlApplySet(true);
        smoke->zd_ControlRenderSet(true);
        if (animation_) ai.TBL_LinkCreate(animation_, 0xF1F657E4, smoke);

        return;
    }

    smokeEmissionSet(true);

    // The PC function addresses +0x72C (the template), not +0x79C (the smoke copy).
    if (model) {
        model->zd_PosSet(&position);
        model->zd_SightBankingSet(&sight, &bank);
    }
}

void MountedWeapon::smokeEmissionSet(bool on) {
    // 0x1015AE40: the rank-0 PAR modifier, each of its sub-system indices.
    zd_OBJ* smoke = resolve(smoke_);
    if (!smoke) return;
    const auto& ai = *g_AIFunctionTable;
    zd_MDF* par = ai.OBJ_MDFGet(smoke, 0xA, 0);
    const i64 count = ai.MDF_Geti(par, 0x32, 0);

    for (i64 i = 0; i < count; ++i) ai.MDF_Seti(par, 0x3A, i, on);
    if (!on) smokeEnding_ = true;
}

void MountedWeapon::smokeEndUpdate() {
    // 0x1015AD90: the PC overwrites the count for each PAR and tests the last one only.
    zd_OBJ* smoke = resolve(smoke_);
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

}  // namespace rabbids
