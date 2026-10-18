#include "rabbids/sound/sound_manager.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

SoundManager::SoundManager(const reflx::View& values) {
    const Tuning t(values, kClassName);
    weaponSwitchVarId_ = i32(t.u("m_Sound_WeaponSwitch_VarId"));
    const char* objects[kImpactCount] = {"m_Sound_ImpactBullet", "m_Sound_ImpactMelee", "m_Sound_ImpactTurret",
                                         "m_Sound_ImpactBoot", "m_Sound_ImpactArrow"};
    for (int i = 0; i < kImpactCount; i++) impactObjects_[i] = t.key(objects[i]);
    countTrameLimitation_ = t.i("m_Sound_CountTrameLimitation");
    limitationPlayInCountTrame_ = t.i("m_Sound_LimitationPlayInCountTrameLimitation");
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
            // mirrored (docs/deviations.md T48 (3)): no field gives an area, the UID stays −1, class 0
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
    // 0x102A4C00's impacts
    for (int i = 0; i < kImpactCount; i++) {
        zd_OBJ* o = impactObjects_[i] ? g_ai_EngineInterface->zd_ObjectGet(impactObjects_[i]) : nullptr;
        if (!o) continue;
        impactSounds_[i].init(o);         // 0x10039B30
        impactLists_[i] = {{-1}, -1};     // 0x10039B10
    }
}

void SoundManager::animalWater(zd_OBJ* object) {
    // 0x102A4EE0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], 1, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
}

void SoundManager::explosionWater(zd_OBJ* object) {
    // 0x102A4EB0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], 2, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
}

void SoundManager::impactSoundPlay(i32 material, zd_OBJ* object, i32 weaponType) {
    // 0x102A4F10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (impactBlocked_ && frameCounter_ < countTrameLimitation_ - 1) return;
    impactTime_ = ai.TIME_GetDT() + impactTime_;
    if (limitationPlayInCountTrame_ == -1 || impactTime_ / ai.TIME_GetDT() <= f32(limitationPlayInCountTrame_) ||
        lastMaterial_ < material) {
        lastMaterial_ = material;
        Impact k = kBullet;
        switch (weaponType) {
            case 4: k = kArrow; break;
            case 6: case 8: case 0x15: case 0x16: k = kMelee; break;
            case 9: k = kBoot; break;
            case 10: k = kTurret; break;
            default: break;
        }
        impactSounds_[k].play(impactLists_[k], 0, object, 0, false, 0xFFFFFFFF, 4, material, 0);
    }
    if (f32(limitationPlayInCountTrame_) <= impactTime_ / ai.TIME_GetDT()) impactBlocked_ = true;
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

void SoundManager::update(f32 dt) {
    // 0x102A51A0: the impacts' play limits
    if (dt <= impactTime_) {
        impactTime_ = 0;
        lastMaterial_ = -1;
    }
    if (frameCounter_ < countTrameLimitation_) {
        frameCounter_++;
    } else {
        frameCounter_ = 0;
        impactBlocked_ = false;
    }
    // (The sound zones' fade with global parameter 0: not mirrored, [I] above.)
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
