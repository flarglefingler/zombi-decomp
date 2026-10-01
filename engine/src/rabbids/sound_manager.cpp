#include "rabbids/sound_manager.h"

#include "rabbids/ai_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

SoundManager::SoundManager(const reflx::View& values) {
    weaponSwitchVarId_ = i32(Tuning(values, kClassName).u("m_Sound_WeaponSwitch_VarId"));
}

i32 SoundManager::weaponSwitchValue(core::Vec3 point) const {
    // 0x102A46C0 (its +0x30 read as a byte)
    switch (weaponSwitchVarId_ & 0xFF) {
        case 1: return 1;
        case 2: return 2;
        case 3: return 3;
        case 6: {
            // The first field (skipping those whose object is gone) whose layer-1 area at the point
            // (snf::Interface vt+0x24) isn't −1; that UID's class (0x102A4B90). [I] vt+0x24 isn't
            // mirrored (docs/deviations.md T42 (3)): no field gives an area, the UID stays −1, class 0
            (void)point;
            return areaClass(-1);
        }
        default: return 0;
    }
}

i32 SoundManager::areaClass(i32 uid) {
    // 0x102A4B90: the tens of the UID (as unsigned), 0 past 59
    const u32 u = u32(uid);
    return u < 60 ? i32(u / 10) : 0;
}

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
