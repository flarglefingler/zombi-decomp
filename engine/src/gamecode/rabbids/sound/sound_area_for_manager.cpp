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
}

}  // namespace rabbids
