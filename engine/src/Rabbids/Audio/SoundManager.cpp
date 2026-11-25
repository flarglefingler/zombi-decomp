#include "Rabbids/Audio/SoundManager.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids {

namespace {
// The sound fields have two layers; the weapons' reverb and the binds' progression read the layer 1 (0x102A46C0,
// 0x102A4800, 0x102A5370)
constexpr u32 kWeaponsLayer = 1;

// The number of area slots a bind fills (snf::Interface::bindAreasGet's array), and how many the weapons need: the
// two sides of the bind (0x102A4800)
constexpr i32 kBindAreaSlots = 4;
constexpr i32 kBindSides = 2;

// Weapon_Reverb_Switch, the weapon sounds' switch variable 3 (0x102A46C0): 0 Gen, 1 Street, 2 Ext Wide, 3 Indoor,
// 4 WareHouse. m_Sound_WeaponSwitch_VarId 1, 2 and 3 give the value as they are; 6 (the data's) asks the area
constexpr i32 kReverbStreet = 1;
constexpr i32 kReverbExtWide = 2;
constexpr i32 kReverbIndoor = 3;
constexpr i32 kWeaponSwitchFromArea = 6;
constexpr i32 kWeaponSwitchByteMask = 0xFF;  // the field is read as a byte (0x102A46C0)

// An area UID's class is its tens (0x102A4B90): UIDs 0..59 are the classes 0..5, any other UID is class 0
constexpr u32 kUidsPerClass = 10;
constexpr u32 kAreaUidLimit = 60;

// The first UID of the area classes 1 to 4 (the class 0 is the UIDs below kUidsPerClass; 0x102A4A20)
constexpr u32 kClass1FirstUid = 10;
constexpr u32 kClass2FirstUid = 20;
constexpr u32 kClass3FirstUid = 30;
constexpr u32 kClass4FirstUid = 40;

// The item class of a pair of areas (0x102A4A20), named by the two area classes it joins
constexpr i32 kPairItem01 = 10;
constexpr i32 kPairItem02 = 11;
constexpr i32 kPairItem03 = 12;
constexpr i32 kPairItem04 = 13;
constexpr i32 kPairItem12 = 14;
constexpr i32 kPairItem13 = 15;
constexpr i32 kPairItem14 = 16;
constexpr i32 kPairItem24 = 17;
constexpr i32 kPairItem23 = 18;

// The impact kit's items (0x102A4EB0, 0x102A4EE0, 0x102A4F10)
constexpr i32 kItemImpact = 0;
constexpr i32 kItemAnimalWater = 1;
constexpr i32 kItemExplosionWater = 2;

// The Material switch variable of the impacts' kits (0x102A4F10)
constexpr i32 kMaterialSwitchVariable = 4;

// The weapon types impactSoundPlay tells apart (0x102A4F10); any other is a bullet's
constexpr i32 kWeaponTypeArrow = 4;
constexpr i32 kWeaponTypeBat = 6;
constexpr i32 kWeaponTypeMelee8 = 8;  // [I] a melee weapon besides the bat (the header's "melee": 6, 8, 0x15, 0x16)
constexpr i32 kWeaponTypeBoot = 9;
constexpr i32 kWeaponTypeTurret = 10;
constexpr i32 kWeaponTypeMelee15 = 0x15;  // [I] the same
constexpr i32 kWeaponTypeMelee16 = 0x16;  // [I] the same

// SND_Play's flags as the DLL passes them: every bit (0xFFFFFFFF)
constexpr u32 kPlayFlagsAll = 0xFFFFFFFFu;

// Global parameter 16 of the sound system (slib::ai vt+0x88, id 0x96 + 16): the progression through the bind
constexpr u32 kBindProgressionParameter = 0xA6;
}  // namespace

SoundManager::SoundManager(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    m_Sound_WeaponSwitch_VarId = i32(tuning.readUint("m_Sound_WeaponSwitch_VarId"));

    const char* objects[kImpactCount] = {"m_Sound_ImpactBullet", "m_Sound_ImpactMelee", "m_Sound_ImpactTurret",
                                         "m_Sound_ImpactBoot", "m_Sound_ImpactArrow"};
    for (int i = 0; i < kImpactCount; i++) impactObjects_[i] = tuning.readKey(objects[i]);

    countTrameLimitation_ = tuning.readInt("m_Sound_CountTrameLimitation");
    limitationPlayInCountTrame_ = tuning.readInt("m_Sound_LimitationPlayInCountTrameLimitation");
}

i32 SoundManager::weaponSwitchValue(Gear::Vec3 point) const {
    // 0x102A46C0 (its +0x30 read as a byte)
    switch (m_Sound_WeaponSwitch_VarId & kWeaponSwitchByteMask) {
        case kReverbStreet:
            return kReverbStreet;
        case kReverbExtWide:
            return kReverbExtWide;
        case kReverbIndoor:
            return kReverbIndoor;
        case kWeaponSwitchFromArea: {
            // The first field (skipping those whose object is gone) whose layer-1 area at the point
            // (snf::Interface vt+0x24) isn't −1; that UID's class (0x102A4B90). With no field: 0; with
            // fields and no area: the class of −1, 0
            if (fields_.empty()) return 0;

            i32 uid = -1;
            for (const Field& field : fields_) {
                uid = g_snf_Interface->areaFind(field.field, kWeaponsLayer, &point);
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

    const u32 firstUid = u32(first);
    const u32 secondUid = u32(second);

    // (unsigned: a UID below the range wraps)
    auto inClass = [](u32 uid, u32 classFirstUid) { return uid - classFirstUid < kUidsPerClass; };
    i32 item = -1;

    // The class 0 is the UIDs below kUidsPerClass (the class 0 and the class 1 together are item 10, and so on)
    if ((firstUid < kUidsPerClass || inClass(firstUid, kClass1FirstUid)) &&
        (secondUid < kUidsPerClass || inClass(secondUid, kClass1FirstUid)))
        item = kPairItem01;

    if ((firstUid < kUidsPerClass || inClass(firstUid, kClass2FirstUid)) &&
        (secondUid < kUidsPerClass || inClass(secondUid, kClass2FirstUid)))
        item = kPairItem02;

    if ((firstUid < kUidsPerClass || inClass(firstUid, kClass3FirstUid)) &&
        (secondUid < kUidsPerClass || inClass(secondUid, kClass3FirstUid)))
        item = kPairItem03;

    if ((firstUid < kUidsPerClass || inClass(firstUid, kClass4FirstUid)) &&
        (secondUid < kUidsPerClass || inClass(secondUid, kClass4FirstUid)))
        item = kPairItem04;

    if ((inClass(firstUid, kClass1FirstUid) || inClass(firstUid, kClass2FirstUid)) &&
        (inClass(secondUid, kClass2FirstUid) || inClass(secondUid, kClass1FirstUid)))
        item = kPairItem12;

    if ((inClass(firstUid, kClass1FirstUid) || inClass(firstUid, kClass3FirstUid)) &&
        (inClass(secondUid, kClass3FirstUid) || inClass(secondUid, kClass1FirstUid)))
        item = kPairItem13;

    if ((inClass(firstUid, kClass1FirstUid) || inClass(firstUid, kClass4FirstUid)) &&
        (inClass(secondUid, kClass4FirstUid) || inClass(secondUid, kClass1FirstUid)))
        item = kPairItem14;

    if ((inClass(firstUid, kClass2FirstUid) || inClass(firstUid, kClass4FirstUid)) &&
        (inClass(secondUid, kClass4FirstUid) || inClass(secondUid, kClass2FirstUid)))
        item = kPairItem24;

    if ((inClass(firstUid, kClass2FirstUid) || inClass(firstUid, kClass3FirstUid)) &&
        (inClass(secondUid, kClass3FirstUid) || inClass(secondUid, kClass2FirstUid)))
        return kPairItem23;

    return item;
}

i32 SoundManager::weaponBindAreas(i32& first, i32& second) const {
    // 0x102A4800: the fields in order (an entry whose object is gone erased on the way: none is left, see fieldAdd);
    // the first with a current bind on layer 1 (vt+0x10) is the one asked (vt+0x14), and the walk ends
    // there whether or not it gives two areas
    i32 sides[kBindAreaSlots] = {-1, -1, -1, -1};
    i32 count = -1;
    bool found = false;

    for (const Field& field : fields_) {
        if (g_snf_Interface->bindCurrentGet(field.field, kWeaponsLayer) == -1) continue;

        found = true;

        // (vt+0x14 returns how many of the bind's area slots are filled: the weapons need exactly the two sides)
        count = g_snf_Interface->bindAreasGet(field.field, kWeaponsLayer, sides);
        break;
    }

    if (!found || count != kBindSides) return -1;

    first = sides[0];
    second = sides[1];

    // (the debug display, m_DEBUG_DisplayInformation_Sound: "Sound Area1: ", "Area2: ", "ToPlay": not mirrored)
    return areaPairClass(first, second);
}

i32 SoundManager::areaClass(i32 uid) {
    // 0x102A4B90: the tens of the UID (as unsigned), 0 past 59
    const u32 unsignedUid = u32(uid);
    return unsignedUid < kAreaUidLimit ? i32(unsignedUid / kUidsPerClass) : 0;
}

SoundManager::~SoundManager() {
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->sound() == this)
        aiManager->soundSet(nullptr);
}

void SoundManager::init() {
    // 0x102A5770 (the managers' block has no null check)
    if (AIManager* aiManager = AIManager::instance()) aiManager->soundSet(this);

    fields_.clear();

    // 0x102A4C00's impacts
    for (int i = 0; i < kImpactCount; i++) {
        OBJ* impactObject = impactObjects_[i] ? g_ai_EngineInterface->objectGet(impactObjects_[i]) : nullptr;
        if (!impactObject) continue;

        impactSounds_[i].init(impactObject);  // 0x10039B30
        impactLists_[i] = {{-1}, -1};  // 0x10039B10
    }
}

void SoundManager::animalWater(OBJ* object) {
    // 0x102A4EE0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], kItemAnimalWater, object, 0, false, kPlayFlagsAll, -1, -1, 0);
}

void SoundManager::explosionWater(OBJ* object) {
    // 0x102A4EB0: +0x88 / +0xCC, no material switch or impact-count limit.
    impactSounds_[kBullet].play(impactLists_[kBullet], kItemExplosionWater, object, 0, false, kPlayFlagsAll, -1, -1, 0);
}

void SoundManager::impactSoundPlay(i32 material, OBJ* object, i32 weaponType) {
    // 0x102A4F10
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (impactBlocked_ && frameCounter_ < countTrameLimitation_ - 1) return;

    impactTime_ = aiTable.TIME_GetDT() + impactTime_;

    if (limitationPlayInCountTrame_ == -1 || impactTime_ / aiTable.TIME_GetDT() <= f32(limitationPlayInCountTrame_) ||
        lastMaterial_ < material) {
        lastMaterial_ = material;

        Impact impact = kBullet;
        switch (weaponType) {
            case kWeaponTypeArrow:
                impact = kArrow;
                break;
            case kWeaponTypeBat:
            case kWeaponTypeMelee8:
            case kWeaponTypeMelee15:
            case kWeaponTypeMelee16:
                impact = kMelee;
                break;
            case kWeaponTypeBoot:
                impact = kBoot;
                break;
            case kWeaponTypeTurret:
                impact = kTurret;
                break;
            default:
                break;
        }

        impactSounds_[impact].play(impactLists_[impact], kItemImpact, object, 0, false, kPlayFlagsAll,
                                   kMaterialSwitchVariable, material, 0);
    }

    if (f32(limitationPlayInCountTrame_) <= impactTime_ / aiTable.TIME_GetDT()) impactBlocked_ = true;
}

void SoundManager::fieldAdd(MDF* field, OBJ* object) {
    // 0x102A45B0: no duplicate; the entries whose object is gone are dropped as the walk passes
    // them (none is left to drop here: a field's object takes it out when it is deleted,
    // SoundAreaForManager::beforeDestroy)
    for (const Field& registered : fields_) {
        if (registered.field == field) return;
    }

    fields_.push_back({field, object});  // 0x102A5B40
}

void SoundManager::fieldRemove(MDF* field) {
    // 0x102A50B0: the first entry of that field
    for (auto entry = fields_.begin(); entry != fields_.end(); ++entry) {
        if (entry->field == field) {
            fields_.erase(entry);
            return;
        }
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

    // (The sound zones' fade with global parameter 0 isn't built: its zones are the zone modifiers of ID 5, and none of
    // the shipped .zde has it, so the fade stays 0, global parameter 0 is read by no insert, and the list 0x102A4C00
    // builds is empty. docs/deviations.md T28.)
    // 0x102A5370: the first field whose layer 1 has a current bind (snf::Interface vt+0x10) gives
    // its progression (vt+0x18) to +0x84 and to global parameter 16 (slib::ai +0x88, id 0xA6); with
    // none, +0x84 is 0 and the parameter is left as it was. (The debug display of the bind and its
    // areas, m_DEBUG_DisplayInformation_Sound, isn't mirrored.)
    for (const Field& field : fields_) {
        if (g_snf_Interface->bindCurrentGet(field.field, kWeaponsLayer) == -1) continue;

        progression_ = g_snf_Interface->progressionGet(field.field, kWeaponsLayer);
        g_slib_ai->instanceParamSet(0, kBindProgressionParameter,
                                    g_snf_Interface->progressionGet(field.field, kWeaponsLayer));
        return;
    }

    progression_ = 0;
}

}  // namespace Rabbids
