#pragma once

#include <string>

#include "rabbids/hud/hud_element.h"

// A bag item element (0x94 bytes, constructor 0x101259B0, vtable 0x1032C9F4; no RTTI, so zd_): a
// HUD element (the slot's clip) with four parts of its own, the content (the item's icon, a frame
// per item), the count, the maximum and the selection, which the inventory application's screen
// keeps for each of its 30 slots (bag_<n>), its 32 loot slots (Loot<n>) and the dragged item
// (dps_dragNdrop) on HUD_COMMANDER (FIRe's player 2). docs/gameplay/inventory.md 9.4. [I] Its
// GamePad touch zone (+0x3C, +0x40: the base element's, 0x10197DE0 on a move) isn't mirrored: on
// PC the controller's touch is never pressed (0x10196270 runs for the GamePad's device type only)
namespace rabbids {

class zd_HudBagItem final : public zd_HudElement {
public:
    // 0x101259B0: the main element's dps id and the parts' (content, count, max, selection); the
    // flags 0xAF to send (visibility, frame, scale, size, position, alpha), nothing shown yet, the
    // counts 0 with the colour modes 3 (empty), the content's frame 1
    zd_HudBagItem(const std::string& dpsId, const std::string& content, const std::string& count, const std::string& max,
                  const std::string& selection, u32 player);
    // 0x10125C00 → 0x10125AC0: the parts' movie elements removed (vt+0x5C) while the player is
    // active (vt+0x24), then the base's
    ~zd_HudBagItem() override;

    // vt+0x10 (0x101267F0): the base's update, then the parts: the count's and the maximum's texts
    // by their colour modes (flag 2), the content's frame (flag 0x20), the selection shown (flag
    // 0x80), the count and the maximum shown (flag 0x40)
    void update(f32 dt) override;
    // vt+0x14 (0x10126A70): the base's element, then the parts' (vt+0x58 with their dps ids)
    void elementCreate() override;

    // 0x10126390: the content, the count and the maximum shown or hidden (vt+0x74), kept (+0x80)
    // once all three are valid
    void partsVisibleSet(bool visible);
    // 0x10126350: the item type (+0x8C), its content frame the type's icon rank (0x10125D40, +0x84)
    void typeSet(i32 type);
    // 0x10126710: the selection shown (+0x78)
    void selectionSet(bool on);
    // 0x10126490: the count and the maximum shown (+0x70) once the count's element is valid
    void countShownSet(bool shown);
    // 0x10126450: the count (+0x5C) and the maximum (+0x60) with their colour modes (+0x68, +0x64:
    // 1 green, 2 red, 3 none, 4 orange, else white / black)
    void countsSet(i32 count, i32 max, i32 countMode, i32 maxMode);
    // 0x101262E0: the content's frame sent at once (its element's frame through 0x10096440, then
    // vt+0x84; −1 frame 1), kept (+0x88)
    void contentFrameSet(i32 frame);
    i32 type() const { return type_; }

    // 0x10125D40: the icon rank (the content's frame) of an item type: 2 unknown, 1 none (−1)
    static i32 iconRank(i32 type);

private:
    std::string contentId_, countId_, maxId_, selectionId_;  // +0x58, +0x6C, +0x7C, +0x74
    i32 content_ = -1, count_ = -1, max_ = -1, selection_ = -1;  // +0x44, +0x48, +0x4C, +0x50
    i32 countValue_ = 0;    // +0x5C
    i32 maxValue_ = 0;      // +0x60
    i32 maxMode_ = 3;       // +0x64
    i32 countMode_ = 3;     // +0x68
    i32 countShown_ = -1;   // +0x70
    i32 selected_ = 0;      // +0x78
    bool partsShown_ = false;  // +0x80
    i32 contentFrame_ = 1;  // +0x84
    i32 frameSent_ = -1;    // +0x88
    i32 type_ = -1;         // +0x8C
    u32 partFlags_ = 0xAF;  // +0x90 (the constructor's |= 0xAF on the base's 0)
};

}  // namespace rabbids
