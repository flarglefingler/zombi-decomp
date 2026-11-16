#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"

#include <cmath>
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

// BunnyPuppet (source, the special types): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_puppet_super.cpp             (no class of its own)
//   bunny_puppet_effects.cpp           (no class of its own)
//   bunny_puppet_stuck.cpp             (no class of its own)
//   bunny_puppet_jammer.cpp            (no class of its own)
//   bunny_puppet_helmet.cpp            (no class of its own)

namespace Rabbids {

// rabbids::BunnyPuppet's super zombie rush: its generic map (0x10087170). docs/gameplay/zombie_types.md
// 7.1.
void BunnyPuppet::superMapSet() {
    // 0x10087170: the global map 3 (0x10273CF0(3)); made once (0x100D1490) as a copy of map 0
    // (0x100D1200) with, in categories 0x1B (Rage) and 0x26 (RageA), the walk 0x20057, the close
    // range 0x2004F and the roam 0x20058 replaced by kit actions 603 SUPER_STD_RAGE / 604 its close
    // range / 603, and in 0x27 (RageB) by 605 / 606 / 605 (0x100D1650)
    GenericActionMap& map = GenericActionMap::get(3);
    actions_.genericMapSet(&map);  // +0x218
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4
    struct R {
        u32 generic;
        i32 action, category;
    };

    constexpr R kReplaced[] = {
        {0x20057, 0x25B, 0x1B}, {0x2004F, 0x25C, 0x1B}, {0x20058, 0x25B, 0x1B},
        {0x20057, 0x25B, 0x26}, {0x2004F, 0x25C, 0x26}, {0x20058, 0x25B, 0x26},
        {0x20057, 0x25D, 0x27}, {0x2004F, 0x25E, 0x27}, {0x20058, 0x25D, 0x27},
    };
    for (const R& r : kReplaced) map.replace(kit, r.generic, r.action, r.category, false);

    // Category 40 (RageC) cut out of the tree (+0x138's entry 40: parent −1, random 0, no
    // children). Only here, where the map is made: the first super zombie's puppet alone
    // (known-bugs.md #95)
    if (categoryParents_.size() <= 40) return;  // (the tree is the reset's, which comes first)
    categoryParents_[40] = -1;
    categoryRandom_[40] = 0;
    categoryHasChildren_[40] = 0;
}

// rabbids::BunnyPuppet's effect signals (list 4000, vt+0x58 0x10086280): the SFX manager's
// templates by type at the head or the chin (docs/gameplay/zombie_types.md 5.2).
void BunnyPuppet::effectSpawnSignal(i32 id) {
    // 0x10086280: nothing without the SFX manager (the AI manager's +0x4C)
#pragma clang fp contract(off)
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    constexpr u32 kHead = 0x07C159A2;
    const u32 chin = effects_.mouthBone();  // +0x6CC

    switch (id) {
        case 0x6A: {
            if (u32 tpl = sfx->templateGet(id)) {
                Gear::Mat4 m;
                ai.SKL_GlobalGet(skeleton_, kHead, &m);
                effectSpawn(tpl, kHead, &m, true);
            }

            break;
        }
        case 0x6B:
            if (u32 tpl = sfx->templateGet(id)) effectSpawn(tpl, chin, nullptr, true);
            break;
        case 0x6C:
            // The jammer's death: her exploding death for m_TimeJamDeathShader (+0x73C, the
            // CharacterVFX's +0x168; 0x102682B0), her look and hum off (0x10268530(1))
            effects_.explodingDeath(effects_.timeJamDeathShader());
            effects_.jammerLookSet(false, true);

            break;
        case 0x70: {
            if (u32 tpl = sfx->templateGet(id)) {
                Gear::Mat4 m = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
                ai.SKL_GlobalGet(skeleton_, i64(u64(chin)), &m);
                rotateLocalZ(m, 3.14159274f);  // 0x10024BE0(0x40490FDB)
                effectSpawn(tpl, chin, &m, true);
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
// The global map `index` into +0x218 (0x10273CF0); made once (0x100D1490) as a copy of map 0
// (0x100D1200) with, in category 0 and without reuse (0x100D13F0), the brain's generics 8 (lying
// still), 9 (waking), 10 (waiting) and 11 (aggressive) and the hits' 0x80030, 0x80043 and the
// death's 0x100020 as these kit actions
void stuckMapSet(GenericActionMap& map, MDF* kit, const i32 (&actions)[7]) {
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    constexpr u32 kGenerics[7] = {8, 9, 10, 11, 0x80030, 0x80043, 0x100020};
    for (int i = 0; i < 7; i++) map.add(kit, kGenerics[i], actions[i], 0, false);
}
}  // namespace

void BunnyPuppet::stuckMap1Set() {
    // 0x10086AE0: map 4; 608 FirstFake_Stuck_Init, 607 …_Booh, 610 …_WaitNormal, 611
    // …_WaitAggressive, 612 (both hits), 613 (the death)
    GenericActionMap& map = GenericActionMap::get(4);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x260, 0x25F, 0x262, 0x263, 0x264, 0x264, 0x265});
}

void BunnyPuppet::stuckMap2Set() {
    // 0x10086F50: map 6; 615 Stuck_Init, 616 Stuck_InitUp, 617 Stuck_WaitNormal, 618
    // …_WaitAggressive, 619 / 620 (the hits), 621 Death_Stuck
    GenericActionMap& map = GenericActionMap::get(6);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x267, 0x268, 0x269, 0x26A, 0x26B, 0x26C, 0x26D});
}

void BunnyPuppet::stuckMap3Set() {
    // 0x10087060: map 5; type 1's but the wake, 609 FirstFake_Stuck_InitUp
    GenericActionMap& map = GenericActionMap::get(5);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x260, 0x261, 0x262, 0x263, 0x264, 0x264, 0x265});
}

// rabbids::BunnyPuppet's radar jammer: her generic map (0x10086BF0). docs/gameplay/zombie_types.md
// 8.1.
void BunnyPuppet::jammerMapSet() {
    // 0x10086BF0: the global map 2 (0x10273CF0(2)). Every time, Rage (27) loses its children (its
    // has-children flag, +0x138's +0xDD) and RageA, RageB and RageC (38..40) leave the tree (parent
    // −1, random 0, no children), so she stays in Rage, where her map's actions are
    GenericActionMap& map = GenericActionMap::get(2);
    actions_.genericMapSet(&map);  // +0x218
    if (categoryParents_.size() > 40) {
        categoryHasChildren_[27] = 0;
        for (size_t c = 38; c <= 40; c++) {
            categoryParents_[c] = -1;
            categoryRandom_[c] = 0;
            categoryHasChildren_[c] = 0;
        }
    }

    // Made once (0x100D1490) as a copy of map 0 (0x100D1200) with her actions (0x100D1650): the
    // lethal bite 585 JAMMER_CRUNCH_FINISH; in Rage the detections 593..597, the turns 588..592,
    // the waits 598 / 599 and the moves 586 / 587 JAMMER_STD_RAGE; the prepare punch 600 and the
    // punch 601
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4
    struct R {
        u32 generic;
        i32 action, category;
    };

    constexpr R kReplaced[] = {
        {0x20000C, 0x249, 0},     {0x5000000, 0x251, 0x1B}, {0x5000002, 0x251, 0x1B}, {0x5000003, 0x252, 0x1B},
        {0x5000004, 0x253, 0x1B}, {0x5000005, 0x254, 0x1B}, {0x5000006, 0x255, 0x1B}, {0x6000000, 0x24C, 0x1B},
        {0x6000001, 0x24C, 0x1B}, {0x6000002, 0x24D, 0x1B}, {0x6000003, 0x24E, 0x1B}, {0x6000004, 0x24F, 0x1B},
        {0x6000005, 0x250, 0x1B}, {0x10000, 0x256, 0x1B},   {0x10001, 0x257, 0x1B},   {0x20057, 0x24A, 0x1B},
        {0x2004F, 0x24B, 0x1B},   {0x20058, 0x24A, 0x1B},   {0x20050, 0x24A, 0x1B},   {0x20051, 0x24B, 0x1B},
        {0x2000006, 0x258, 0},    {0x20001A, 0x259, 0},
    };
    for (const R& r : kReplaced) map.replace(kit, r.generic, r.action, r.category, false);
}

// rabbids::BunnyPuppet's hat and the armored zombie's helmet: the helmet's sound parameter
// (0x100869C0), the armored puppet's generic map (0x10086A80) and the hat's ejection (0x1008CA20).
// docs/gameplay/zombie_types.md 4.2, 4.4.
void BunnyPuppet::helmetSet(bool on) {
    // 0x100869C0: +0x270, then instance parameter 10 (id 0x78) on the helper's list (0x10039E60(0x78,
    // v, 0)), the own list (+0x1B4) and the untracked one (+0x18C) (0x10039E00)
    soundParam10_ = on;
    const f32 v = on ? 1.0f : 0.0f;
    sounds_.listParamSet(false, 0x78, v);
    soundListParamSet(ownSounds_, 0x78, v);
    soundListParamSet(wetSounds_, 0x78, v);
}

void BunnyPuppet::armoredMapSet() {
    // 0x10086A80: the global map 1 (0x10273CF0(1)); made once (0x100D1490) as a copy of map 0
    // (0x100D1200) with the front heavy kick's reaction 0x80025 replaced by kit action 105
    // HIT_KICK_FRONT_HEAVY_CRS in category 0 (0x100D1650)
    GenericActionMap& map = GenericActionMap::get(1);
    actions_.genericMapSet(&map);  // +0x218
    if (map.empty()) {
        map.copyFrom(GenericActionMap::get(0));
        map.replace(actions_.kit(), 0x80025, 0x69, 0, false);  // P+0xE4
    }
}

void BunnyPuppet::hatEject(Gear::Vec3 dir, Gear::Vec3 pos, bool sound) {
    // 0x1008CA20, once (+0xACA)
#pragma clang fp contract(off)
    if (hatEjected_) return;
    hatEjected_ = true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Shape_Manager* shapes = instanceOf<Shape_Manager>(object);  // 0x100717C0
    if (!shapes) return;

    // The worn part of body part 0x40 (0x1027AE30), rendered: a copy of it from the table, thrown
    OBJ* part = shapes->partObjectGet(0x40);
    if (part && ai.OBJ_IsRender(part) != 0) {
        i32 channel = -1, id = -1;
        shapes->partSlot(0x40, &channel, &id);  // 0x1027AAC0
        if (-1 < id && channel != -1) {
            Gear::Mat4 bind = Gear::Mat4::identity();  // DAT_1035C090 (0x1000C8C0)
            MDF* table = ai.OBJ_MDFGet(object, 7, 0);  // P+0x200
            OBJ* hat = ai.TBL_DuplicateShapeObj(table, i64(i32(Shape_Manager::channelBoneGet(channel))), id, &bind);

            if (hat) {
                ai.OBJ_ControlApplySet(hat, 1);   // vt+0x6C(1)
                ai.OBJ_ControlRenderSet(hat, 1);  // vt+0x74(1)
                if (MDF* motion = ai.OBJ_MDFGet(hat, 0x44, 0)) {
                    ai.MDF_ControlApplySet(motion, 1);
                    if (physics::Entity* e = g_physics_Interface->entityGet(motion)) {
                        const u32 n = e->bodyCountGet();

                        // normalize(normalize(dir) + (0, 0, 1.5)) × m_HatEjection_ImpulsionFactor
                        const f32 k = 1.0f / std::sqrt(dir.y * dir.y + dir.x * dir.x + dir.z * dir.z);
                        const f32 x = k * dir.x, z = k * dir.z + 1.5f, y = k * dir.y;
                        const f32 f = m_HatEjection_ImpulsionFactor;  // +0xA4C
                        const f32 l = 1.0f / std::sqrt(y * y + x * x + z * z);
                        const Gear::Vec3 impulse{f * l * x, f * l * y, l * z * f};
                        Gear::Mat4 m;

                        hat->matrixGetM44(&m);  // vt+0x3C
                        for (u32 i = 0; i < n; i++) {
                            physics::Body* b = e->bodyGet(i);
                            b->matrixSet(&m);                                  // vt+0x78
                            b->impulseApplyAt(&impulse, &pos, true, true, true);  // vt+0x34(.., 1, 1, 1)
                        }

                        // The hat and the zombie's MOTION component 0 kept apart (world 0's vt+0xC)
                        physics::Entity* own = g_physics_Interface->entityGet(ai.OBJ_MDFGet(object, 0x44, 0));
                        if (own)
                            g_physics_Interface->worldCollisionsOff(g_physics_Interface->worldGet(0), e, own, false);
                    }
                }
            }
        }
    }

    shapes->partsShow(0x40, false);  // 0x1027B7F0(0x40, 0): the worn one hidden
    if (sound) {
        // Item 0x1B (the armored banks' Zmb_Armo_Sfx_Hit_Helmet_Explo) through the helper
        // (0x1003A180), the helmet's parameter 10 off on the helper's list and the two lists
        sounds_.playItem(0x1B, false, nullptr, 0, false, i64(0xFFFFFFFFu));
        soundParam10_ = false;
        sounds_.listParamSet(false, 0x78, 0.0f);
        soundListParamSet(ownSounds_, 0x78, 0.0f);
        soundListParamSet(wetSounds_, 0x78, 0.0f);
    }
}

}  // namespace Rabbids
