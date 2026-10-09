#include "rabbids/gpe/cctv_office.h"

#include "rabbids/hud/hud.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

CCTV_Office::CCTV_Office(const reflx::View&) {
    // 0x10183530 ([I] its callback, m_UseCCTVCallback, isn't read: not mirrored)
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
