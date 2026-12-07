#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"

#include <cmath>
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

// BunnyPuppetSpecials.cpp: what makes a BunnyPuppet a special kind of zombie (rabbids::BunnyPuppet, see
// BunnyPuppet.h). The super zombie's rush (its generic map, 0x10087170), the effect signals of list 4000 (the SFX
// templates spawned at the head or the chin, vt+0x58, 0x10086280), the three stuck zombies' generic maps (0x10086AE0,
// 0x10086F50, 0x10087060), the radar jammer's generic map (0x10086BF0), and the armored zombie's helmet (its sound
// parameter 0x100869C0, its generic map 0x10086A80, the hat's ejection 0x1008CA20).
// Was: bunny_puppet_super.cpp, bunny_puppet_effects.cpp, bunny_puppet_stuck.cpp, bunny_puppet_jammer.cpp,
// bunny_puppet_helmet.cpp (wave 4.2).
// Specified in docs/gameplay/zombie_types.md (4 the hat and the helmet, 5.2 the effect signals, 7.1 the super zombie,
// 8.1 the jammer, 10 the stuck zombies).
//
// This is a separate file from BunnyPuppet.cpp because that one (the core of the merge) is built with
// -ffp-contract=off and these parts are not; the `#pragma clang fp contract(off)` lines of effectSpawnSignal and
// hatEject are theirs and stay where they are.

namespace Rabbids {

namespace {

// The global generic-action maps of the special types (0x10273CF0(index); map 0 is the ordinary zombie's).
constexpr int kMapArmored = 1;
constexpr int kMapJammer = 2;
constexpr int kMapSuper = 3;
constexpr int kMapStuckType1 = 4;
constexpr int kMapStuckType3 = 5;
constexpr int kMapStuckType2 = 6;

// The categories of the category tree (docs/gameplay/zombies.md 7) the special maps and the tree's cuts name.
constexpr i32 kCategoryRage = 0x1B;   // 27, Rage
constexpr i32 kCategoryRageA = 0x26;  // 38
constexpr i32 kCategoryRageB = 0x27;  // 39
constexpr i32 kCategoryRageC = 40;    // 0x28

// A generic id of the map and the kit action that replaces it, in a category (the jammer's and the super zombie's tables).
struct Replacement {
    u32 generic;
    i32 action, category;
};

// The head's bone (0x07C159A2, Head) and the SFX manager's template types of the effect signals (list 4000).
constexpr u32 kHeadBone = 0x07C159A2;
constexpr i32 kEffectHeadSpawn = 0x6A;  // at the Head's matrix, linked to it
constexpr i32 kEffectChinSpawn = 0x6B;  // on the chin (+0x6CC)
constexpr i32 kEffectJammerDeath = 0x6C;  // the jammer's exploding death (not a template spawn)
constexpr i32 kEffectChinBurst = 0x70;  // on the chin turned pi about its Z (the spitter's mouth burst)
constexpr f32 kPi = 3.14159274f;  // 0x40490FDB

// The helmet's sound parameter (instance parameter 10, id 0x78) and the armored banks' sound item (0x1B,
// Zmb_Armo_Sfx_Hit_Helmet_Explo).
constexpr u32 kHelmetSoundParameter = 0x78;
constexpr i32 kHelmetExplosionSoundItem = 0x1B;

// The armored zombie's map (0x10086A80): the front heavy kick's generic reaction and the kit action that replaces it
// (105, HIT_KICK_FRONT_HEAVY_CRS).
constexpr u32 kGenericKickFrontHeavy = 0x80025;
constexpr i32 kActionKickFrontHeavyCrs = 0x69;

// The hat: its body part (0x40, the armored body's helmet or an outfit's hat), the component classes of the zombie's
// object (7 the shapes' table, 0x44 MOTION) and the lift added to the ejection's direction (0, 0, 1.5).
constexpr i32 kBodyPartHat = 0x40;
constexpr i64 kTableClass = 7;
constexpr i64 kMotionClass = 0x44;
constexpr f32 kHatEjectionLift = 1.5f;

// [I] The helper's last argument of the helmet's explosion sound (0x1003A180): all bits set, as the original
// passes it (not traced further).
constexpr i64 kHelperFlagsAll = i64(0xFFFFFFFFu);

}  // namespace

// rabbids::BunnyPuppet's super zombie rush: its generic map (0x10087170). docs/gameplay/zombie_types.md
// 7.1.
void BunnyPuppet::superMapSet() {
    // 0x10087170: the global map 3 (0x10273CF0(3)); made once (0x100D1490) as a copy of map 0
    // (0x100D1200) with, in categories 0x1B (Rage) and 0x26 (RageA), the walk 0x20057, the close
    // range 0x2004F and the roam 0x20058 replaced by kit actions 603 SUPER_STD_RAGE / 604 its close
    // range / 603, and in 0x27 (RageB) by 605 / 606 / 605 (0x100D1650)
    GenericActionMap& map = GenericActionMap::get(kMapSuper);
    actions_.genericMapSet(&map);  // +0x218
    if (!map.empty()) return;

    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4

    // The DLL's table (0x10087170), in order: { generic, kit action, category }
    constexpr Replacement kReplaced[] = {
        {0x20057, 0x25B, kCategoryRage},  {0x2004F, 0x25C, kCategoryRage},  {0x20058, 0x25B, kCategoryRage},
        {0x20057, 0x25B, kCategoryRageA}, {0x2004F, 0x25C, kCategoryRageA}, {0x20058, 0x25B, kCategoryRageA},
        {0x20057, 0x25D, kCategoryRageB}, {0x2004F, 0x25E, kCategoryRageB}, {0x20058, 0x25D, kCategoryRageB},
    };
    for (const Replacement& replacement : kReplaced) {
        map.replace(kit, replacement.generic, replacement.action, replacement.category, false);
    }

    // Category 40 (RageC) cut out of the tree (+0x138's entry 40: parent −1, random 0, no
    // children). Only here, where the map is made: the first super zombie's puppet alone
    // (known-bugs.md #95)
    if (categoryParents_.size() <= kCategoryRageC) return;  // (the tree is the reset's, which comes first)

    categoryParents_[kCategoryRageC] = -1;
    categoryRandom_[kCategoryRageC] = 0;
    categoryHasChildren_[kCategoryRageC] = 0;
}

// rabbids::BunnyPuppet's effect signals (list 4000, vt+0x58 0x10086280): the SFX manager's
// templates by type at the head or the chin (docs/gameplay/zombie_types.md 5.2).
void BunnyPuppet::effectSpawnSignal(i32 id) {
    // 0x10086280: nothing without the SFX manager (the AI manager's +0x4C)
#pragma clang fp contract(off)
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 chinBone = effects_.mouthBone();  // +0x6CC

    switch (id) {
        case kEffectHeadSpawn: {
            if (u32 templateId = sfx->templateGet(id)) {
                Gear::Mat4 headMatrix;
                ai.SKL_GlobalGet(skeleton_, kHeadBone, &headMatrix);
                effectSpawn(templateId, kHeadBone, &headMatrix, true);
            }

            break;
        }
        case kEffectChinSpawn:
            if (u32 templateId = sfx->templateGet(id)) effectSpawn(templateId, chinBone, nullptr, true);
            break;
        case kEffectJammerDeath:
            // The jammer's death: her exploding death for m_TimeJamDeathShader (+0x73C, the
            // CharacterVFX's +0x168; 0x102682B0), her look and hum off (0x10268530(1))
            effects_.explodingDeath(effects_.timeJamDeathShader());
            effects_.jammerLookSet(false, true);

            break;
        case kEffectChinBurst: {
            if (u32 templateId = sfx->templateGet(id)) {
                Gear::Mat4 chinMatrix = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
                ai.SKL_GlobalGet(skeleton_, i64(u64(chinBone)), &chinMatrix);
                rotateLocalZ(chinMatrix, kPi);  // 0x10024BE0(0x40490FDB)
                effectSpawn(templateId, chinBone, &chinMatrix, true);
            }

            break;
        }
        default:
            break;
    }
}

// rabbids::BunnyPuppet's stuck zombie: its three generic maps (0x10086AE0, 0x10086F50, 0x10087060).
// docs/gameplay/zombie_types.md 10.
namespace {

// The generic ids a stuck map replaces in category 0, in the order of the actions each map is given (0x100D13F0): the
// brain's 8 (lying still), 9 (waking), 10 (waiting) and 11 (aggressive), the hits' 0x80030 and 0x80043 and the
// death's 0x100020.
constexpr int kStuckGenericCount = 7;
constexpr u32 kStuckGenerics[kStuckGenericCount] = {8, 9, 10, 11, 0x80030, 0x80043, 0x100020};

// The kit actions of each stuck type, one per generic above: { init, wake, wait normal, wait aggressive, hit, hit,
// death } (the decimal ids are in the comments of the three maps).
constexpr i32 kStuckType1Actions[kStuckGenericCount] = {0x260, 0x25F, 0x262, 0x263, 0x264, 0x264, 0x265};
constexpr i32 kStuckType2Actions[kStuckGenericCount] = {0x267, 0x268, 0x269, 0x26A, 0x26B, 0x26C, 0x26D};
constexpr i32 kStuckType3Actions[kStuckGenericCount] = {0x260, 0x261, 0x262, 0x263, 0x264, 0x264, 0x265};

// The global map `index` into +0x218 (0x10273CF0); made once (0x100D1490) as a copy of map 0
// (0x100D1200) with, in category 0 and without reuse (0x100D13F0), the brain's generics 8 (lying
// still), 9 (waking), 10 (waiting) and 11 (aggressive) and the hits' 0x80030, 0x80043 and the
// death's 0x100020 as these kit actions
void stuckMapSet(GenericActionMap& map, MDF* kit, const i32 (&actions)[kStuckGenericCount]) {
    if (!map.empty()) return;

    map.copyFrom(GenericActionMap::get(0));
    for (int i = 0; i < kStuckGenericCount; i++) map.add(kit, kStuckGenerics[i], actions[i], 0, false);
}
}  // namespace

void BunnyPuppet::stuckMap1Set() {
    // 0x10086AE0: map 4; 608 FirstFake_Stuck_Init, 607 …_Booh, 610 …_WaitNormal, 611
    // …_WaitAggressive, 612 (both hits), 613 (the death)
    GenericActionMap& map = GenericActionMap::get(kMapStuckType1);
    actions_.genericMapSet(&map);

    stuckMapSet(map, actions_.kit(), kStuckType1Actions);
}

void BunnyPuppet::stuckMap2Set() {
    // 0x10086F50: map 6; 615 Stuck_Init, 616 Stuck_InitUp, 617 Stuck_WaitNormal, 618
    // …_WaitAggressive, 619 / 620 (the hits), 621 Death_Stuck
    GenericActionMap& map = GenericActionMap::get(kMapStuckType2);
    actions_.genericMapSet(&map);

    stuckMapSet(map, actions_.kit(), kStuckType2Actions);
}

void BunnyPuppet::stuckMap3Set() {
    // 0x10087060: map 5; type 1's but the wake, 609 FirstFake_Stuck_InitUp
    GenericActionMap& map = GenericActionMap::get(kMapStuckType3);
    actions_.genericMapSet(&map);

    stuckMapSet(map, actions_.kit(), kStuckType3Actions);
}

// rabbids::BunnyPuppet's radar jammer: her generic map (0x10086BF0). docs/gameplay/zombie_types.md
// 8.1.
void BunnyPuppet::jammerMapSet() {
    // 0x10086BF0: the global map 2 (0x10273CF0(2)). Every time, Rage (27) loses its children (its
    // has-children flag, +0x138's +0xDD) and RageA, RageB and RageC (38..40) leave the tree (parent
    // −1, random 0, no children), so she stays in Rage, where her map's actions are
    GenericActionMap& map = GenericActionMap::get(kMapJammer);
    actions_.genericMapSet(&map);  // +0x218
    if (categoryParents_.size() > kCategoryRageC) {
        categoryHasChildren_[kCategoryRage] = 0;
        for (size_t category = kCategoryRageA; category <= kCategoryRageC; category++) {
            categoryParents_[category] = -1;
            categoryRandom_[category] = 0;
            categoryHasChildren_[category] = 0;
        }
    }

    // Made once (0x100D1490) as a copy of map 0 (0x100D1200) with her actions (0x100D1650): the
    // lethal bite 585 JAMMER_CRUNCH_FINISH; in Rage the detections 593..597, the turns 588..592,
    // the waits 598 / 599 and the moves 586 / 587 JAMMER_STD_RAGE; the prepare punch 600 and the
    // punch 601
    if (!map.empty()) return;

    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4

    // The DLL's table (0x10086BF0), in order: { generic, kit action, category }
    constexpr Replacement kReplaced[] = {
        {0x20000C, 0x249, 0},
        {0x5000000, 0x251, kCategoryRage},
        {0x5000002, 0x251, kCategoryRage},
        {0x5000003, 0x252, kCategoryRage},
        {0x5000004, 0x253, kCategoryRage},
        {0x5000005, 0x254, kCategoryRage},
        {0x5000006, 0x255, kCategoryRage},
        {0x6000000, 0x24C, kCategoryRage},
        {0x6000001, 0x24C, kCategoryRage},
        {0x6000002, 0x24D, kCategoryRage},
        {0x6000003, 0x24E, kCategoryRage},
        {0x6000004, 0x24F, kCategoryRage},
        {0x6000005, 0x250, kCategoryRage},
        {0x10000, 0x256, kCategoryRage},
        {0x10001, 0x257, kCategoryRage},
        {0x20057, 0x24A, kCategoryRage},
        {0x2004F, 0x24B, kCategoryRage},
        {0x20058, 0x24A, kCategoryRage},
        {0x20050, 0x24A, kCategoryRage},
        {0x20051, 0x24B, kCategoryRage},
        {0x2000006, 0x258, 0},
        {0x20001A, 0x259, 0},
    };

    for (const Replacement& replacement : kReplaced) {
        map.replace(kit, replacement.generic, replacement.action, replacement.category, false);
    }
}

// rabbids::BunnyPuppet's hat and the armored zombie's helmet: the helmet's sound parameter
// (0x100869C0), the armored puppet's generic map (0x10086A80) and the hat's ejection (0x1008CA20).
// docs/gameplay/zombie_types.md 4.2, 4.4.
void BunnyPuppet::helmetSet(bool on) {
    // 0x100869C0: +0x270, then instance parameter 10 (id 0x78) on the helper's list (0x10039E60(0x78,
    // v, 0)), the own list (+0x1B4) and the untracked one (+0x18C) (0x10039E00)
    soundParam10_ = on;
    const f32 value = on ? 1.0f : 0.0f;
    sounds_.listParamSet(false, kHelmetSoundParameter, value);
    soundListParamSet(ownSounds_, kHelmetSoundParameter, value);
    soundListParamSet(wetSounds_, kHelmetSoundParameter, value);
}

void BunnyPuppet::armoredMapSet() {
    // 0x10086A80: the global map 1 (0x10273CF0(1)); made once (0x100D1490) as a copy of map 0
    // (0x100D1200) with the front heavy kick's reaction 0x80025 replaced by kit action 105
    // HIT_KICK_FRONT_HEAVY_CRS in category 0 (0x100D1650)
    GenericActionMap& map = GenericActionMap::get(kMapArmored);
    actions_.genericMapSet(&map);  // +0x218
    if (map.empty()) {
        map.copyFrom(GenericActionMap::get(0));
        map.replace(actions_.kit(), kGenericKickFrontHeavy, kActionKickFrontHeavyCrs, 0, false);  // P+0xE4
    }
}

void BunnyPuppet::hatEject(Gear::Vec3 dir, Gear::Vec3 pos, bool sound) {
    // 0x1008CA20, once (+0xACA)
#pragma clang fp contract(off)
    if (hatEjected_) return;

    hatEjected_ = true;
    // Ours (co-op, docs/after-finishing/coop.md 12.67): the host's thrown off on the guests' copies too (a riot zombie's helmet, a hat
    // with the head); their hit reactions run on the host only
    CoopLink::goreSend(*this, CoopLink::GoreKind::HatEject, pos, dir, 0, 0, 0, 0, 0, sound);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Shape_Manager* shapes = instanceOf<Shape_Manager>(object);  // 0x100717C0
    if (!shapes) return;

    // The worn part of body part 0x40 (0x1027AE30), rendered: a copy of it from the table, thrown
    OBJ* part = shapes->partObjectGet(kBodyPartHat);
    if (part && ai.OBJ_IsRender(part) != 0) {
        i32 channel = -1;
        i32 slotId = -1;
        shapes->partSlot(kBodyPartHat, &channel, &slotId);  // 0x1027AAC0
        if (-1 < slotId && channel != -1) {
            Gear::Mat4 bind = Gear::Mat4::identity();  // DAT_1035C090 (0x1000C8C0)
            MDF* table = ai.OBJ_MDFGet(object, kTableClass, 0);  // P+0x200
            OBJ* hat = ai.TBL_DuplicateShapeObj(table, i64(i32(Shape_Manager::channelBoneGet(channel))), slotId, &bind);

            if (hat) {
                ai.OBJ_ControlApplySet(hat, 1);  // vt+0x6C(1)
                ai.OBJ_ControlRenderSet(hat, 1);  // vt+0x74(1)
                if (MDF* motion = ai.OBJ_MDFGet(hat, kMotionClass, 0)) {
                    ai.MDF_ControlApplySet(motion, 1);
                    if (physics::Entity* hatEntity = g_physics_Interface->entityGet(motion)) {
                        const u32 bodyCount = hatEntity->bodyCountGet();

                        // normalize(normalize(dir) + (0, 0, 1.5)) × m_HatEjection_ImpulsionFactor
                        const f32 inverseDirLength = 1.0f / std::sqrt(dir.y * dir.y + dir.x * dir.x + dir.z * dir.z);
                        const f32 x = inverseDirLength * dir.x;
                        const f32 z = inverseDirLength * dir.z + kHatEjectionLift;
                        const f32 y = inverseDirLength * dir.y;
                        const f32 impulseFactor = m_HatEjection_ImpulsionFactor;  // +0xA4C
                        const f32 inverseLiftedLength = 1.0f / std::sqrt(y * y + x * x + z * z);
                        const Gear::Vec3 impulse{impulseFactor * inverseLiftedLength * x,
                                                 impulseFactor * inverseLiftedLength * y,
                                                 inverseLiftedLength * z * impulseFactor};
                        Gear::Mat4 hatMatrix;

                        hat->matrixGetM44(&hatMatrix);  // vt+0x3C
                        for (u32 i = 0; i < bodyCount; i++) {
                            physics::Body* body = hatEntity->bodyGet(i);
                            body->matrixSet(&hatMatrix);  // vt+0x78
                            body->impulseApplyAt(&impulse, &pos, true, true, true);  // vt+0x34(.., 1, 1, 1)
                        }

                        // The hat and the zombie's MOTION component 0 kept apart (world 0's vt+0xC)
                        physics::Entity* zombieEntity =
                            g_physics_Interface->entityGet(ai.OBJ_MDFGet(object, kMotionClass, 0));
                        if (zombieEntity) {
                            g_physics_Interface->worldCollisionsOff(g_physics_Interface->worldGet(0), hatEntity,
                                                                    zombieEntity, false);
                        }
                    }
                }
            }
        }
    }

    shapes->partsShow(kBodyPartHat, false);  // 0x1027B7F0(0x40, 0): the worn one hidden
    if (sound) {
        // Item 0x1B (the armored banks' Zmb_Armo_Sfx_Hit_Helmet_Explo) through the helper
        // (0x1003A180), the helmet's parameter 10 off on the helper's list and the two lists
        sounds_.playItem(kHelmetExplosionSoundItem, false, nullptr, 0, false, kHelperFlagsAll);
        soundParam10_ = false;
        sounds_.listParamSet(false, kHelmetSoundParameter, 0.0f);
        soundListParamSet(ownSounds_, kHelmetSoundParameter, 0.0f);
        soundListParamSet(wetSounds_, kHelmetSoundParameter, 0.0f);
    }
}

}  // namespace Rabbids
