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
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);  // 0x1000B280
}

void SoundAreaForManager::beforeDestroy(ai::Model* model) {
    // 0x102A5F00: with the manager and its sound (AI manager +0x40), the object's sound field (class 0x17) out of the
    // manager's list (0x102A50B0), then the AI modifier's world callbacks (engine interface vt+0x58)
    if (AIManager* m = AIManager::instance(); m && m->sound()) {
        zd_MDF* field = g_AIFunctionTable->OBJ_MDFGet(model->object, 0x17, 0);
        m->sound()->fieldRemove(field);
    }

    g_ai_EngineInterface->zd_WorldCallbacksRemove(model->modifier);
}

}  // namespace rabbids
