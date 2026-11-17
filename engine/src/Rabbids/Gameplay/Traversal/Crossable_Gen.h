#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/Navigation.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Crossable_Gen (hash 0x6C64BE19, size 0x108, registration 0x1014CA40, constructor
// 0x1014B6E0, vtable 0x103305B0; base rabbids::AIBasic): a navigation link for the NPCs, a pair of
// points across an obstacle, a door or a drop that navigation::Interface joins (vt+0x10). The
// path follower crosses it with its type's actions (Rabbids/Behaviours/Zombies/ZombiePathMove.h). Placed by its
// object (its position, and its sight or its X axis), or by a door that carries one (its
// navigation link, and its sound navigation of ID 6 on layer 7: docs/gpe/doors.md 2.1, 5.4), which
// also drives its type, flags and one-way flag. docs/gameplay/zombies.md 6.2.
namespace Rabbids {

class Crossable_Gen final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Crossable_Gen";
    static constexpr u32 kHash = 0x6C64BE19;

    // 0x1014B6E0 with the reflected fields (0x1014CA40): the link's client id from the navigation
    // (vt+0x34)
    explicit Crossable_Gen(const reflx::View& values);

    // 0x1014B9C0 -> 0x1014B830: the link removed (0x1014BF20, `remove`), the crosser's reference let go and
    // the NET's two vectors freed (memory only); nothing else
    ~Crossable_Gen() override;

    // vt+0x10 (0x1014C970): the link removed (vt+0x54), the object's run-time control bit 0x40000
    // cleared
    void reset() override;

    // vt+0x18 (0x1014C8F0): the object's NET (+0x58), the apply events' callbacks, the link built
    // when it isn't yet
    void start() override;

    // 0x1014BA00 / 0x1014B9F0 (ApplyOn_CB / ApplyOff_CB): the link built when its object applies
    // again and it isn't, removed when its object stops applying. A level switches links this way
    // (Exec_GaoControlFlagSet on the Circus arena's: SEQ_ActivateAllNavlinks, SEQSAV_ActNavLinks,
    // SEQSAV_DesactNavLinks)
    void applyOn();
    void applyOff();

    // vt+0x58 (0x1014BAA0): the link (re)built: removed, its two ends p ∓ h snapped to the ground,
    // the descriptor to the navigation (vt+0x10), enabled by m_NavLink_Enable, and registered by its
    // client id
    void build();

    // vt+0x54 (0x1014BF20): the link removed from the navigation and the registry
    void remove();

    // 0x1014C120: placed by a door: the position and the sight (+0xE8, +0xF4; +0x100 set), rebuilt
    void placeSet(Gear::Vec3 position, Gear::Vec3 sight);

    // 0x1014BA20: m_NavLink_Type (+0x30), rebuilt on a change
    void typeSet(i32 type);

    // m_NavLink_Type (+0x30) written directly, with no rebuild (the door's init, 0x101574C0)
    void typeStore(i32 type) { m_NavLink_Type = type; }

    // 0x1014BA40: the state flags (+0x102), with bit 8 while an object crosses (+0x104), to the
    // navigation (vt+0x28) on a change
    void flagsSet(u16 flags);

    // 0x1014C760: m_NavLink_IsUniDirectional (+0x34), rebuilt on a change (a door blocked by a
    // commode from one side)
    void uniDirectionalSet(bool on);

    // 0x1014C670: whether `candidate` is the object crossing it (+0x104; null: nobody is). The crosser is a
    // reference (a weak handle): an object destroyed while it crosses lets the link go
    bool crosser(OBJ* candidate) const { return crosserObject() == candidate; }

    // 0x1014C780: the object crossing it, its flags' bit 8 with it
    void crosserSet(OBJ* newCrosser);

    i32 type() const { return m_NavLink_Type; }
    u64 clientId() const { return clientId_; }

    // The descriptor's ends (+0x7C, +0xA4) as the last build placed them
    Gear::Vec3 end(int endIndex) const { return desc_.extremities[endIndex & 1].position; }

    // 0x1014C3D0: the NET node objects between a start and destination on opposite ends.
    std::vector<OBJ*> nodePath(Gear::Vec3 start, Gear::Vec3 destination) const;

    // vt+0x60 (0x1014C6A0): the navigation's link enabled or not (Exec_NavLinkEnable); false without one
    bool linkEnableSet(bool on);

    // 0x1014CA40's methods (vt+0x28; Rabbids/Gameplay/Traversal/Crossable_Gen.cpp): Exec_NavLinkEnable and
    // Exec_ChangeLinkType, the two the data names
    static void methodsRegister();

    // 0x1014C170: the link of a client id, from the registry (0x1014C1B0, DAT_10372704)
    static Crossable_Gen* byClientId(u64 id);

private:
    OBJ* crosserObject() const;  // the crosser's object, null once destroyed or when nobody crosses

    // Reflected
    i32 m_NavLink_Type = 1;             // +0x30 m_NavLink_Type
    bool m_NavLink_IsUniDirectional = false;  // +0x34 m_NavLink_IsUniDirectional
    u8 m_NavLink_LayerVal = 0;             // +0x38 m_NavLink_LayerVal
    u32 m_NavLink_Surface[2] = {1, 1};  // +0x3C m_NavLink_Surface
    bool m_NavLink_CanEditDistance = false;  // +0x44 m_NavLink_CanEditDistance
    f32 m_NavLink_Distance = 1;         // +0x48 m_NavLink_Distance
    bool m_NavLink_CrossOverHorizon = false;  // +0x4C m_NavLink_CrossOverHorizon
    bool m_NavLink_InvertDirection = false;   // +0x4D m_NavLink_InvertDirection
    bool m_NavLink_Enable = true;       // +0x4E m_NavLink_Enable

    // Run time
    bool built_ = false;       // +0x4F
    u64 clientId_ = 0;         // +0x50
    MDF* net_ = nullptr;    // +0x58: the object's NET (class 5)
    std::vector<i32> netEndRanks_[2];  // +0xCC / +0xDC
    navigation::LinkDescriptor desc_;  // +0x60
    Gear::Vec3 placedPosition_, placedSight_;  // +0xE8, +0xF4
    bool placed_ = false;      // +0x100
    u16 flags_ = 0;            // +0x102
    OBJRef* crosser_ = nullptr;  // +0x104: the crossing object's reference (weak handle)
};

}  // namespace Rabbids
