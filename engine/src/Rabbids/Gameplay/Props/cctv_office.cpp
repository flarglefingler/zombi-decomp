#include "Rabbids/Gameplay/Props/cctv_office.h"

#include "Rabbids/UserInterface/GamePad/Cctv/app_cctv.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

CCTV_Office::CCTV_Office(const reflx::View& values)
    : m_UseCCTVCallback(values.structField("m_UseCCTVCallback")) {}  // 0x10183530

void CCTV_Office::init() {
    // 0x101834A0, with the begin, use and end delegates at 0x10183410/30/70.
    m_UseCCTVCallback.objectSet(object, modifier);
    m_UseCCTVCallback.reset();
    m_UseCCTVCallback.beginCheckSet([this](Player*) {
        m_UseCCTVCallback.genericActionSet(0x1000011);
        return true;
    });

    m_UseCCTVCallback.activationSet([this] {
        m_UseCCTVCallback.genericActionSet(0x100003B);
        if (DRCManager* drc = DRCManager::instance()) drc->cctvOpen();
    });

    m_UseCCTVCallback.endSet([](bool) {
        if (DRCManager* drc = DRCManager::instance()) drc->cctvClose();
    });
}

void CCTV_Office::update(f32 dt) {
    // 0x10183320: the app's close request changes the running interaction's action.
    m_UseCCTVCallback.callbackUpdate(dt);
    const DRCManager* drc = DRCManager::instance();
    const auto* app = drc ? dynamic_cast<const APP_CCTV*>(drc->applicationAt(DRCManager::kCctvApplication)) : nullptr;
    if (app && app->closeAsked()) m_UseCCTVCallback.genericActionSet(0x100003C);

    // vt+0x50 (0x101832C0): keep the desk position and enable the embedded template.
    if (object) m_UseCCTVCallback.basePositionSet(object->posGet());
    m_UseCCTVCallback.enable(true);
}

namespace {
i32 cctvApply(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_CCTV_Apply (0x10183250 -> 0x10183370) {apply} (rabbids::CCTV_Office::TrueFalse,
    // 0x12734B21): with parameters, its object applied or not (OBJ_ControlApplySet); then, whatever,
    // the HUD's active text emptied (0x1012E530(0, "", −1): the four slots emptied and the prompt
    // hidden); 0
    if (!instance) return 0;
    if (const reflx::View* v = methodParams(p))
        g_AIFunctionTable->OBJ_ControlApplySet(instance->object, v->boolField("apply").value_or(false) ? 1 : 0);
    if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);

    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_CCTV_Apply", 0, 0, &cctvApply},
};
}  // namespace

void CCTV_Office::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
