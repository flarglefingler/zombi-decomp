#include "rabbids/drc/mounted_weapon/app_mounted_weapon.h"

#include "rabbids/interfaces.h"

#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/random.h"

namespace rabbids {
namespace {

zd_OBJ* resolve(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void AppMountedWeapon::muzzleFlash() {
    // 0x1020C2D0: a fresh muzzle effect for each shot, oriented with world up.
    const auto& ai = *g_AIFunctionTable;
    core::Vec3 position, sight;
    const core::Vec3 up{0, 0, 1};

    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0xF1F657E4, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0xF1F657E4, &sight);
    zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(weapon_->muzzleFlashKey_);
    if (!model) return;
    zd_OBJ* flash = ai.OBJ_DuplicatePosSet(model, &position);
    flash->zd_ControlApplySet(true);
    flash->zd_ControlRenderSet(true);
    flash->zd_SightBankingSet(&sight, &up);
    if (weapon_->animation_) ai.TBL_LinkCreate(weapon_->animation_, 0xF1F657E4, flash);
}

void AppMountedWeapon::cartridgeUpdate() {
    // 0x1020C0D0: reuse the casing emitter; its attachment is distinct from the muzzle.
    const auto& ai = *g_AIFunctionTable;
    core::Vec3 position, sight, bank;
    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0xF70A8149, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0xF70A8149, &sight);
    ai.SKL_GlobalBankingGet(weapon_->skeleton_, 0xF70A8149, &bank);
    cartridgeEnding_ = false;
    zd_OBJ* cartridge = resolve(cartridge_);
    if (!cartridge) {
        zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(weapon_->cartridgeKey_);
        if (!model) return;
        cartridge = ai.OBJ_DuplicatePosSet(model, &position);
        cartridge_ = ai.OBJ_ObjRefGet(cartridge);
        cartridge->zd_ControlApplySet(true);
        cartridge->zd_ControlRenderSet(true);
        cartridge->zd_PosSet(&position);
        cartridge->zd_SightBankingSet(&sight, &bank);
        if (weapon_->animation_) ai.TBL_LinkCreate(weapon_->animation_, 0xF70A8149, cartridge);

        return;
    }

    cartridgeEmissionSet(true);
    cartridge->zd_PosSet(&position);
    cartridge->zd_SightBankingSet(&sight, &bank);
}

void AppMountedWeapon::cartridgeEmissionSet(bool on) {
    // 0x1020BFA0: every sub-system in the rank-0 PAR modifier.
    zd_OBJ* cartridge = resolve(cartridge_);
    if (!cartridge) return;
    const auto& ai = *g_AIFunctionTable;
    zd_MDF* par = ai.OBJ_MDFGet(cartridge, 0xA, 0);
    const i64 count = ai.MDF_Geti(par, 0x32, 0);

    for (i64 i = 0; i < count; ++i) ai.MDF_Seti(par, 0x3A, i, on);
    if (!on) cartridgeEnding_ = true;
}

void AppMountedWeapon::cartridgeEndUpdate() {
    // 0x1020BEF0: as with the barrel smoke, only the last PAR's count is tested.
    zd_OBJ* cartridge = resolve(cartridge_);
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
    if (zd_OBJ* cartridge = resolve(cartridge_)) {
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
    core::Mat4 matrix;
    player_->cameras[1]->viewObject()->zd_MatrixGetM44(&matrix);
    const core::Vec3 position{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    if (shakeFirst_) {
        lastPosition_ = position;
        shakeFirst_ = false;
    }

    const f32 x = 2.0f * shakeAmplitude_ * g_zd_RandomTable.next() - shakeAmplitude_;
    const f32 zMin = -shakeAmplitude_ * (1.0f / 3.0f);
    const f32 z = (shakeAmplitude_ - zMin) * g_zd_RandomTable.next() + zMin;
    const core::Vec3 displaced = position + core::Vec3{matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)} * x +
                                 core::Vec3{matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)} * z;

    object->zd_PosSet(&displaced);
}

}  // namespace rabbids
