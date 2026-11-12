#include "rabbids/sound/sound_area_for_manager.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/sound/sound_manager.h"

namespace rabbids {

void SoundAreaForManager::zd_Init() {
    // 0x102A5F50
    zd_MDF* field = g_AIFunctionTable->OBJ_MDFGet(object, 0x17, 0);
    // [I] The DLL calls the manager without a test; a session without Mng_Sound.obj skips it
    if (AIManager* m = AIManager::instance(); m && m->sound()) m->sound()->fieldAdd(field, object);
    // BeforeDestroy_CB (0x1000B280, mask 0xDFFFF)
    g_ai_EngineInterface->zd_CallbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void SoundAreaForManager::beforeDestroy(ai::Model* model) {
    // 0x102A5F00
    if (AIManager* m = AIManager::instance(); m && m->sound())
        m->sound()->fieldRemove(g_AIFunctionTable->OBJ_MDFGet(model->object, 0x17, 0));
    g_ai_EngineInterface->zd_WorldCallbacksRemove(model->modifier);  // vt+0x58 on +0x20
}

}  // namespace rabbids
