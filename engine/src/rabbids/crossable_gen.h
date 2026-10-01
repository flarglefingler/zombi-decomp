#pragma once

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::Crossable_Gen (hash 0x6C64BE19, size 0x108, registration 0x1014CA40, constructor
// 0x1014C9A0; base rabbids::AIBasic): a navigation link for the NPCs (m_NavLink_Type,
// m_NavLink_IsUniDirectional, m_NavLink_Enable...). A door carries two: its navigation link and its
// sound navigation (ID 6), which it finds among its AI instances (0x10151390, OBJ_MDFGetByID) and
// drives (docs/gpe/doors.md 2.1, 5.4). The link's own life (the navigation interface's links, vt+0x58,
// 0x1014BA40's g_navigation_Interface vt+0x28) isn't implemented: there are no NPCs yet. What the door
// sets is kept (docs/deviations.md).
namespace rabbids {

class Crossable_Gen final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Crossable_Gen";
    static constexpr u32 kHash = 0x6C64BE19;

    explicit Crossable_Gen(const reflx::View&) {}

    // 0x1014C120: the link placed (+0x100 set; +0xE8 the position, +0xF4 the sight), then its
    // update (vt+0x58: the navigation's, not mirrored)
    void placeSet(core::Vec3 position, core::Vec3 sight) {
        placed_ = true;
        position_ = position;
        sight_ = sight;
    }
    // 0x1014BA20: m_NavLink_Type (+0x30)
    void typeSet(i32 type) { type_ = type; }
    // 0x1014BA40: the link's flags (+0x102 with bit 8 when +0x104 holds an object; to the navigation
    // interface on a change, not mirrored)
    void flagsSet(u16 flags) { flags_ = flags; }
    // 0x1014C760 writes +0x34 and calls vt+0x58. [I] The class registration names +0x34
    // m_NavLink_IsUniDirectional and puts m_NavLink_Enable at +0x4E (docs/gameplay/zombies.md);
    // which field the door's calls mean is to be re-checked with the navigation links (zombies stage)
    void enableSet(bool on) { enable_ = on; }
    i32 type() const { return type_; }

private:
    i32 type_ = 0;           // +0x30
    bool enable_ = false;    // +0x34
    bool placed_ = false;    // +0x100
    core::Vec3 position_;    // +0xE8
    core::Vec3 sight_;       // +0xF4
    u16 flags_ = 0;          // +0x102
};

}  // namespace rabbids
