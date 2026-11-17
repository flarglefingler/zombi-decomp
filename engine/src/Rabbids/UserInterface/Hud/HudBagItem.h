#pragma once

#include <string>

#include "Rabbids/UserInterface/Hud/HudElement.h"

// HudBagItem (header): the one class of this file, HudBagItem, a slot of the GamePad's inventory screen (the bag's
// slots, the loot slots and the dragged item). It is a HudElement (the slot's clip) that also drives four movie
// elements of its own, the item's icon, its count, its maximum and the selection frame, and owns the touch zone
// that the mouse presses on PC. It has no table slot id (it is not a behaviour); its vtable is 0x1032C9F4.
// Was: HudBagItem.h / HudBagItem.cpp (never folded together with another file).
// Specified in docs/gameplay/inventory.md 9.4 (the screen's model) and docs/gameplay/quest_items.md (the icons).

namespace Rabbids {

class PlayerManager;

// A bag item element (0x94 bytes, constructor 0x101259B0, vtable 0x1032C9F4; no RTTI, so the name is ours): a
// HUD element (the slot's clip) with four parts of its own, the content (the item's icon, a frame
// per item), the count, the maximum and the selection, which the inventory application's screen
// keeps for each of its 30 slots (bag_<n>), its 32 loot slots (Loot<n>) and the dragged item
// (dps_dragNdrop) on HUD_COMMANDER (FIRe's player 2), with its touch zone in the controller (+0x3C,
// +0x40), which the PC's mouse reaches (docs/gameplay/inventory.md 9.4)

class HudBagItem final : public HudElement {
public:
    // The colour modes of the count and the maximum (+0x68, +0x64): the colour their text takes, or none.
    static constexpr i32 kCountModeGreen = 1;
    static constexpr i32 kCountModeRed = 2;
    static constexpr i32 kCountModeNone = 3;  // no text (an empty slot)
    static constexpr i32 kCountModeOrange = 4;

    // The zone id that means "no zone" (+0x3C).
    static constexpr u32 kNoZone = 0x80;

    // 0x101259B0: the main element's dps id and the parts' (content, count, max, selection); the
    // flags 0xAF to send (visibility, frame, scale, size, position, alpha), nothing shown yet, the
    // counts 0 with the colour modes 3 (empty), the content's frame 1
    HudBagItem(const std::string& dpsId, const std::string& content, const std::string& count, const std::string& max,
               const std::string& selection, u32 player);

    // 0x10125C00 → 0x10125AC0: the parts' movie elements removed (vt+0x5C) while the player is
    // active (vt+0x24), then the base's
    ~HudBagItem() override;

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
    // 1 green, 2 red, 3 none, 4 orange, else white / black; the kCountMode... constants)
    void countsSet(i32 count, i32 max, i32 countMode, i32 maxMode);

    // 0x101262E0: the content's frame sent at once (its element's frame through 0x10096440, then
    // vt+0x84; −1 frame 1), kept (+0x88)
    void contentFrameSet(i32 frame);
    i32 type() const { return type_; }

    // 0x10125D40: the icon rank (the content's frame) of an item type: 2 unknown, 1 none (−1)
    static i32 iconRank(i32 type);

    // vt+0x04 (0x101264D0): the base's position (0x10125500's test and store), and with a zone the
    // zone moved to its place and its movie element's size x scale (FIRe vt+0x94, vt+0x98) over the
    // 1280 x 720 window (0x10197DE0)
    void positionSet(f32 x, f32 y) override;

    // 0x10125C30: its zone made in the controller (`controller` kept when given, +0x40): the place
    // (the position + (298, 168)) and the size (+0x20, +0x24) over the 1280 x 720 window, an old
    // one freed first
    void zoneAdd(PlayerManager* controller);

    // 0x10125D20: its zone freed (+0x3C 0x80)
    void zoneRemove();

    // 0x101F7600 / 0x101F7650: the touch pressed / released in its zone this frame (none without)
    bool zonePressed() const;
    bool zoneReleased() const;

    // +0x3C: its zone in the controller, 0x80 none (kNoZone)
    u32 zone() const { return zone_; }

    // 0x101262A0 (the inventory application's reset, 0x101FF8C0): the flags 0xAF to send, no zone
    // nor controller (+0x3C 0x80, +0x40 0: the zone itself isn't freed), the content's frame 1, the
    // frame sent and the type -1, the count's shown state -1
    void reset();

private:
    // The parts' flags (+0x90): what the next update has still to send to the parts' movie elements.
    static constexpr u32 kPartCountText = 0x02;      // the count's and the maximum's texts
    static constexpr u32 kPartContentFrame = 0x20;   // the content's frame
    static constexpr u32 kPartCountShown = 0x40;     // the count and the maximum shown or hidden
    static constexpr u32 kPartSelection = 0x80;      // the selection shown or hidden
    static constexpr u32 kPartFlagsAll = 0xAF;       // what the constructor and the reset set: all of them to send

    std::string contentId_, countId_, maxId_, selectionId_;  // +0x58, +0x6C, +0x7C, +0x74
    i32 content_ = -1, count_ = -1, max_ = -1, selection_ = -1;  // +0x44, +0x48, +0x4C, +0x50
    i32 countValue_ = 0;    // +0x5C
    i32 maxValue_ = 0;      // +0x60
    i32 maxMode_ = kCountModeNone;    // +0x64
    i32 countMode_ = kCountModeNone;  // +0x68
    i32 countShown_ = -1;   // +0x70
    i32 selected_ = 0;      // +0x78
    bool partsShown_ = false;  // +0x80
    i32 contentFrame_ = 1;  // +0x84
    i32 frameSent_ = -1;    // +0x88
    i32 type_ = -1;         // +0x8C
    u32 partFlags_ = kPartFlagsAll;  // +0x90 (the constructor's |= 0xAF on the base's 0)
    u32 zone_ = kNoZone;                      // +0x3C: the controller's zone, 0x80 none
    PlayerManager* zoneController_ = nullptr; // +0x40
};

}  // namespace Rabbids
