#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "reflx/reflection.h"

// rabbids::Shape_Manager (a survivor template's AI, Casual_First_H_M_Reg_Test.reflx; registration
// 0x1027D410, size 0xF8): the survivor's outfit. It picks the shape its object's table (the TBL
// modifier, component 7) wears (TBL_SetShape), and shows or hides the outfit's parts by body part
// (m_Objects). Only what the first-person puppet needs so far is here: the set-up for a new puppet
// (0x10278FD0's first-person path) and the parts' visibility (0x1027B7F0). docs/player.md, The
// first-person body.
namespace rabbids {

class Shape_Manager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Shape_Manager";

    explicit Shape_Manager(const reflx::View& values);

    // 0x10278FD0 (from SetupPuppets 0x100E47B0, after 0x1027B0D0 took the actor's spawn data):
    // the puppet (+0xAC), its kind (+0xB0: 1 first person, 2 third), then the spawn data's shape
    // (+0x58) on the puppet's table when the table has that many (TBL_NumShapesGet, TBL_SetShape);
    // in first person, the parts of body part 2 (the lower body) hidden (0x1027B7F0(2, 0)). [I]
    // What the third-person path adds (the head linked to Neck, its colours), the shape table's
    // colours and materials (m_ShapesTab, 0x10278F60) and the material animations of the next
    // updates (0x1027A4B0) aren't mirrored (docs/deviations.md).
    void zd_PuppetSetup(zd_OBJ* puppet, i32 shape, i32 puppetType);
    // 0x1027B7F0: the first of m_Objects whose body part has a bit of `bodyParts` and whose puppet
    // kind is the puppet's (+0xB0): its object on the puppet's table (TBL_ObjGetById with its
    // channel's bone, 0x1027AB00, and its id) renders and applies, or neither
    // (OBJ_ControlRenderSet, OBJ_ControlApplySet).
    void zd_PartsShow(u32 bodyParts, bool show);

private:
    // rabbids::ObjectDefinition, 0x24 bytes in m_Objects (+0x3C, count +0x40)
    struct ObjectDefinition {
        i32 bodyPartType = 0;  // +0x00 m_BodyPartType: 2 the lower body, 4 the arms (bits)
        i32 puppet = 0;        // +0x04 m_ObjectId.m_Puppet: 1 first person, 2 third
        i32 id = 0;            // +0x08 m_ObjectId.m_Id: the table link's id
        i32 channel = 0;       // +0x0C m_ObjectId.m_Channel: the bone, 0x1027AB00's index
        bool display = false;  // +0x10 m_ObjectId.m_DisplayObject
    };
    std::vector<ObjectDefinition> objects_;
    zd_OBJ* puppet_ = nullptr;   // +0xAC
    i32 puppetType_ = 0;         // +0xB0
};

}  // namespace rabbids
