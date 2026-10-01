#include "rabbids/sound_manager.h"

#include "rabbids/ai_manager.h"
#include "rabbids/interfaces.h"

namespace rabbids {

SoundManager::SoundManager(const reflx::View&) {}

SoundManager::~SoundManager() {
    if (AIManager* m = AIManager::instance(); m && m->sound() == this) m->soundSet(nullptr);
}

void SoundManager::zd_Init() {
    // 0x102A5770 (the managers' block has no null check)
    if (AIManager* m = AIManager::instance()) m->soundSet(this);
    fields_.clear();
}

void SoundManager::fieldAdd(zd_MDF* field, zd_OBJ* object) {
    // 0x102A45B0: no duplicate; the entries whose object is gone are dropped as the walk passes
    // them ([I] none here, the handles stay valid)
    for (const Field& f : fields_)
        if (f.field == field) return;
    fields_.push_back({field, object});  // 0x102A5B40
}

void SoundManager::fieldRemove(zd_MDF* field) {
    // 0x102A50B0: the first entry of that field
    for (auto it = fields_.begin(); it != fields_.end(); ++it)
        if (it->field == field) {
            fields_.erase(it);
            return;
        }
}

void SoundManager::update(f32) {
    // 0x102A51A0. (The play limits' counters, +0x68 / +0x6C / +0x70, and the sound zones' fade with
    // global parameter 0: not mirrored, [I] above.)
    // 0x102A5370: the first field whose layer 1 has a current bind (snf::Interface vt+0x10) gives
    // its progression (vt+0x18) to +0x84 and to global parameter 16 (slib::ai +0x88, id 0xA6); with
    // none, +0x84 is 0 and the parameter is left as it was. (The debug display of the bind and its
    // areas, m_DEBUG_DisplayInformation_Sound, isn't mirrored.)
    for (const Field& f : fields_) {
        if (g_snf_Interface->zd_BindCurrentGet(f.field, 1) == -1) continue;
        progression_ = g_snf_Interface->zd_ProgressionGet(f.field, 1);
        g_slib_ai->zd_InstanceParamSet(0, 0xA6, g_snf_Interface->zd_ProgressionGet(f.field, 1));
        return;
    }
    progression_ = 0;
}

}  // namespace rabbids
