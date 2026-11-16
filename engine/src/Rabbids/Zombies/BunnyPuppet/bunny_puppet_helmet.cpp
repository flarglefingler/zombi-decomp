// rabbids::BunnyPuppet's hat and the armored zombie's helmet: the helmet's sound parameter
// (0x100869C0), the armored puppet's generic map (0x10086A80) and the hat's ejection (0x1008CA20).
// docs/gameplay/zombie_types.md 4.2, 4.4.

#include <cmath>

#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/generic_action_map.h"

namespace Rabbids {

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
