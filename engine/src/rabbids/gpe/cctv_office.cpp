#include "rabbids/gpe/cctv_office.h"

#include "rabbids/drc/cctv/app_cctv.h"
#include "rabbids/hud/hud.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

CCTV_Office::CCTV_Office(const reflx::View& values)
    : callback_(values.structField("m_UseCCTVCallback")) {}  // 0x10183530

void CCTV_Office::zd_Init() {
    // 0x101834A0, with the begin, use and end delegates at 0x10183410/30/70.
    callback_.objectSet(object, modifier);
    callback_.zd_Reset();
    callback_.beginCheckSet([this](zd_Player*) {
        callback_.genericActionSet(0x1000011);
        return true;
    });

    callback_.activationSet([this] {
        callback_.genericActionSet(0x100003B);
        if (DRCManager* drc = DRCManager::instance()) drc->cctvOpen();
    });

    callback_.endSet([](bool) {
        if (DRCManager* drc = DRCManager::instance()) drc->cctvClose();
    });
}

void CCTV_Office::zd_Update(f32 dt) {
    // 0x10183320: the app's close request changes the running interaction's action.
    callback_.update(dt);
    const DRCManager* drc = DRCManager::instance();
    const auto* app = drc ? dynamic_cast<const APP_CCTV*>(drc->applicationAt(DRCManager::kCctvApplication)) : nullptr;
    if (app && app->closeAsked()) callback_.genericActionSet(0x100003C);

    // vt+0x50 (0x101832C0): keep the desk position and enable the embedded template.
    if (object) callback_.basePositionSet(object->zd_PosGet());
    callback_.enable(true);
}

namespace {
i32 cctvApply(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_CCTV_Apply (0x10183250 -> 0x10183370) {apply} (rabbids::CCTV_Office::TrueFalse,
    // 0x12734B21): with parameters, its object applied or not (OBJ_ControlApplySet); then, whatever,
    // the HUD's active text emptied (0x1012E530(0, "", −1): the four slots emptied and the prompt
    // hidden); 0
    if (!instance) return 0;
    if (const reflx::View* v = methodParams(p))
        g_AIFunctionTable->OBJ_ControlApplySet(instance->object, v->boolField("apply").value_or(false) ? 1 : 0);
    if (zd_Hud* hud = zd_GameHud()) hud->activeTextSet(false, "", -1);

    return 0;
}

reflx::zd_Method g_methods[] = {
    {"Exec_CCTV_Apply", 0, 0, &cctvApply},
};
}  // namespace

void CCTV_Office::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
