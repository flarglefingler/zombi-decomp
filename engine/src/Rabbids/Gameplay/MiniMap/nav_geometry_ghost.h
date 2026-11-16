#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::NavGeometryGhost (hash 0x9F7F4ACE, 0x48 bytes, registration 0x1010C0D0 over 0x615C5E7A,
// factory 0x1010C090, vtable 0x1032B9B8): a floor of the minimap, the floor plan's mesh the level
// places at the floor's height (LD_Minimap_SafehouseLevelMinus1 and the like: a blue map with its
// outlines, LD_AI_MiniMap_Manager_*.mat), not rendered at load. Its zone (or box) is the floor's
// volume: the players list's floors (rabbids::PlayerManager's minimap lists) give a point the
// floor whose ghost holds it, and render the ghosts of the player's floor (0x102DBD20); its
// viewports leave it to the minimap's views. docs/gameplay/minimap.md 2.
namespace rabbids {

class NavGeometryGhost final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::NavGeometryGhost";
    static constexpr u32 kHash = 0x9F7F4ACE;

    explicit NavGeometryGhost(const reflx::View& values);

    // 0x1010BF60: (with the players list) its floor out (0x102DCAD0)
    ~NavGeometryGhost() override;

    // vt+0x18 (0x1010BFF0): its object in the viewports 0x300010 under the mask 0x300070
    // (OBJ_SetViewportVisibility: the minimap's views' 0x100000 and 0x200000 and 0x10 on, the TV's
    // 0x20 and 0x40 off); (with the players list) its floor added (0x102DC3B0); with a hub
    // (m_CCTV_Hub) whose object has a scanner pickable, its object kept on the hub's (0x101E0380)
    void start() override;

    i32 layer() const { return m_pathFindLayer; }   // m_pathFindLayer (+0x30)
    i32 floor() const { return m_FloorID; }   // m_FloorID (+0x34)
    bool visible() const { return visible_; }  // mb_Visible (+0x38)

    // 0x1010BFE0: mb_Visible
    void visibleSet(bool on) { visible_ = on; }

    // m_CCTV_Hub (+0x3C): the hub's object, as the world runs it (null without one)
    OBJ* hub() const;

private:
    i32 m_pathFindLayer = 0;          // +0x30 m_pathFindLayer
    i32 m_FloorID = 0;          // +0x34 m_FloorID
    bool visible_ = false;   // +0x38 mb_Visible
    u32 m_CCTV_Hub = 0;         // +0x3C m_CCTV_Hub (an object reference)
};

}  // namespace rabbids
