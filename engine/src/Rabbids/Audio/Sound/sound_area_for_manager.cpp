#include "Rabbids/Audio/Sound/sound_area_for_manager.h"

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Audio/Sound/sound_manager.h"

namespace rabbids {

void SoundAreaForManager::init() {
    // 0x102A5F50
    MDF* field = g_AIFunctionTable->OBJ_MDFGet(object, 0x17, 0);

    // [I] The DLL calls the manager without a test; a session without Mng_Sound.obj skips it
    if (AIManager* m = AIManager::instance(); m && m->sound()) m->sound()->fieldAdd(field, object);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);  // 0x1000B280
}

void SoundAreaForManager::beforeDestroy(ai::Model* model) {
    // 0x102A5F00: with the manager and its sound (AI manager +0x40), the object's sound field (class 0x17) out of the
    // manager's list (0x102A50B0), then the AI modifier's world callbacks (engine interface vt+0x58)
    if (AIManager* m = AIManager::instance(); m && m->sound()) {
        MDF* field = g_AIFunctionTable->OBJ_MDFGet(model->object, 0x17, 0);
        m->sound()->fieldRemove(field);
    }

    g_ai_EngineInterface->worldCallbacksRemove(model->modifier);
}

}  // namespace rabbids
