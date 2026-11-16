#include "Rabbids/Audio/Sound/SoundManager.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/Tuning.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids {

SoundManager::SoundManager(const reflx::View& values) {
    const Tuning t(values, kClassName);
    m_Sound_WeaponSwitch_VarId = i32(t.u("m_Sound_WeaponSwitch_VarId"));
    const char* objects[kImpactCount] = {"m_Sound_ImpactBullet", "m_Sound_ImpactMelee", "m_Sound_ImpactTurret",
                                         "m_Sound_ImpactBoot", "m_Sound_ImpactArrow"};
    for (int i = 0; i < kImpactCount; i++) impactObjects_[i] = t.key(objects[i]);
    countTrameLimitation_ = t.i("m_Sound_CountTrameLimitation");
    limitationPlayInCountTrame_ = t.i("m_Sound_LimitationPlayInCountTrameLimitation");
}

i32 SoundManager::weaponSwitchValue(Gear::Vec3 point) const {
    // 0x102A46C0 (its +0x30 read as a byte)
    switch (m_Sound_WeaponSwitch_VarId & 0xFF) {
        case 1:
            return 1;
        case 2:
            return 2;
        case 3:
            return 3;
        case 6: {
            // The first field (skipping those whose object is gone) whose layer-1 area at the point
            // (snf::Interface vt+0x24) isn't −1; that UID's class (0x102A4B90). With no field: 0; with
            // fields and no area: the class of −1, 0
            if (fields_.empty()) return 0;
            i32 uid = -1;
            for (const Field& f : fields_) {
                uid = g_snf_Interface->areaFind(f.field, 1, &point);
                if (uid != -1) break;
            }

            return areaClass(uid);
        }
        default:
            return 0;
    }
}

i32 SoundManager::areaPairClass(i32 first, i32 second) {
    // 0x102A4A20: the classes' pairs, 10..18, the last that matches winning (as its ifs overwrite)
    if (first == second || first == -1 || second == -1) return -1;
    const u32 a = u32(first), b = u32(second);
    auto in = [](u32 uid, u32 from) { return uid - from < 10; };  // (unsigned: below the range wraps)
    i32 item = -1;

    if ((a < 10 || in(a, 10)) && (b < 10 || in(b, 10))) item = 10;
    if ((a < 10 || in(a, 20)) && (b < 10 || in(b, 20))) item = 11;
    if ((a < 10 || in(a, 30)) && (b < 10 || in(b, 30))) item = 12;
    if ((a < 10 || in(a, 40)) && (b < 10 || in(b, 40))) item = 13;
    if ((in(a, 10) || in(a, 20)) && (in(b, 20) || in(b, 10))) item = 14;
    if ((in(a, 10) || in(a, 30)) && (in(b, 30) || in(b, 10))) item = 15;
    if ((in(a, 10) || in(a, 40)) && (in(b, 40) || in(b, 10))) item = 16;
    if ((in(a, 20) || in(a, 40)) && (in(b, 40) || in(b, 20))) item = 17;
    if ((in(a, 20) || in(a, 30)) && (in(b, 30) || in(b, 20))) return 18;

    return item;
}

i32 SoundManager::weaponBindAreas(i32& first, i32& second) const {
    // 0x102A4800: the fields in order (an entry whose object is gone erased on the way: none is left, see fieldAdd);
    // the first with a current bind on layer 1 (vt+0x10) is the one asked (vt+0x14), and the walk ends
    // there whether or not it gives two areas
    i32 sides[4] = {-1, -1, -1, -1};
    i32 count = -1;
    bool found = false;

    for (const Field& f : fields_) {
        if (g_snf_Interface->bindCurrentGet(f.field, 1) == -1) continue;
        found = true;

        // (vt+0x14 returns how many of the bind's area slots are filled: the weapons need exactly the two sides)
        count = g_snf_Interface->bindAreasGet(f.field, 1, sides);
        break;
    }

    if (!found || count != 2) return -1;
    first = sides[0];
    second = sides[1];

    // (the debug display, m_DEBUG_DisplayInformation_Sound: "Sound Area1: ", "Area2: ", "ToPlay": not mirrored)
    return areaPairClass(first, second);
}

i32 SoundManager::areaClass(i32 uid) {
    // 0x102A4B90: the tens of the UID (as unsigned), 0 past 59
    const u32 u = u32(uid);
    return u < 60 ? i32(u / 10) : 0;
}

SoundManager::~SoundManager() {
    if (AIManager* m = AIManager::instance(); m && m->sound() == this) m->soundSet(nullptr);
}

void SoundManager::init() {
    // 0x102A5770 (the managers' block has no null check)
    if (AIManager* m = AIManager::instance()) m->soundSet(this);
    fields_.clear();

    // 0x102A4C00's impacts
    for (int i = 0; i < kImpactCount; i++) {
        OBJ* o = impactObjects_[i] ? g_ai_EngineInterface->objectGet(impactObjects_[i]) : nullptr;
        if (!o) continue;
        impactSounds_[i].init(o);         // 0x10039B30
        impactLists_[i] = {{-1}, -1};     // 0x10039B10
    }
}

void SoundManager::animalWater(OBJ* object) {
    // 0x102A4EE0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], 1, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
}

void SoundManager::explosionWater(OBJ* object) {
    // 0x102A4EB0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], 2, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
}

void SoundManager::impactSoundPlay(i32 material, OBJ* object, i32 weaponType) {
    // 0x102A4F10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (impactBlocked_ && frameCounter_ < countTrameLimitation_ - 1) return;
    impactTime_ = ai.TIME_GetDT() + impactTime_;

    if (limitationPlayInCountTrame_ == -1 || impactTime_ / ai.TIME_GetDT() <= f32(limitationPlayInCountTrame_) ||
        lastMaterial_ < material) {
        lastMaterial_ = material;
        Impact k = kBullet;
        switch (weaponType) {
            case 4:
                k = kArrow;
                break;
            case 6:
            case 8:
            case 0x15:
            case 0x16:
                k = kMelee;
                break;
            case 9:
                k = kBoot;
                break;
            case 10:
                k = kTurret;
                break;
            default:
                break;
        }

        impactSounds_[k].play(impactLists_[k], 0, object, 0, false, 0xFFFFFFFF, 4, material, 0);
    }

    if (f32(limitationPlayInCountTrame_) <= impactTime_ / ai.TIME_GetDT()) impactBlocked_ = true;
}

void SoundManager::fieldAdd(MDF* field, OBJ* object) {
    // 0x102A45B0: no duplicate; the entries whose object is gone are dropped as the walk passes
    // them (none is left to drop here: a field's object takes it out when it is deleted,
    // SoundAreaForManager::beforeDestroy)
    for (const Field& f : fields_)
        if (f.field == field) return;
    fields_.push_back({field, object});  // 0x102A5B40
}

void SoundManager::fieldRemove(MDF* field) {
    // 0x102A50B0: the first entry of that field
    for (auto it = fields_.begin(); it != fields_.end(); ++it)
        if (it->field == field) {
            fields_.erase(it);
            return;
        }
}

void SoundManager::managerUpdate(f32 dt) {
    // Tools: ZD_SOUND_FIELDS_TRACE prints "sound fields N" (stderr) when the number of fields the manager holds changes
    const bool trace = Gear::traceOn(Gear::Channel::SoundFields);
    if (trace && fieldsTraced_ != fields_.size()) {
        fieldsTraced_ = fields_.size();
        Gear::trace(Gear::Channel::SoundFields, "sound fields %zu\n", fieldsTraced_);
    }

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
        if (g_snf_Interface->bindCurrentGet(f.field, 1) == -1) continue;
        progression_ = g_snf_Interface->progressionGet(f.field, 1);
        g_slib_ai->instanceParamSet(0, 0xA6, g_snf_Interface->progressionGet(f.field, 1));
        return;
    }

    progression_ = 0;
}

}  // namespace Rabbids
