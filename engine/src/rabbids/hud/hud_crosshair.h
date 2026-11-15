#pragma once

#include <string>

#include "gear/types.h"

// The HUD's crosshairs (no RTTI, so zd_): the HUD (rabbids/hud/hud.h) holds six, +0x30...+0x44, of
// which +0xC is the current one (the others hidden every update). docs/formats/fire.md 7.
namespace rabbids {

// The crosshairs' base (0xC bytes, vtable 0x1032CC38: +4 0, +8 FIRe's player): every method does
// nothing (the HUD's +0x40, an empty slot)
class zd_Crosshair {
public:
    explicit zd_Crosshair(u32 player) : player_(player) {}
    virtual ~zd_Crosshair() = default;

    // vt+0x04: the position as ratios of the screen
    virtual void positionSet(f32, f32) {}

    // vt+0x08: the alpha (+0x1C)
    virtual void alphaSet(f32) {}

    // vt+0x0C: the scale and whether it's sent (flag 4)
    virtual void scaleSet(f32, f32, bool) {}

    // vt+0x10: the frame (+0x28)
    virtual void frameSet(i32) {}

    // vt+0x14: shown or not (flag 1)
    virtual void visibleSet(bool) {}

    // vt+0x18: shown
    virtual bool visible() const { return false; }

    // vt+0x1C: the frame's second set (flag 2: +400)
    virtual void alternateSet(bool) {}

    // vt+0x20: the update
    virtual void update(f32) {}

    // vt+0x24: its movie elements made
    virtual void elementCreate() {}

protected:
    u32 player_;  // +0x08
};

// A crosshair clip (0x30 bytes, vtable 0x1032CC60, constructor 0x101284C0): its movie element is
// made with the clip's _fireDPSId (viseur0...); every update sends its place, alpha, frame and
// visibility while the element is valid (0x101287F0).
class zd_Viseur : public zd_Crosshair {
public:
    // 0x101284C0: at (0, 0), alpha 100, scale 1, frame 1, hidden
    zd_Viseur(const std::string& dpsId, u32 player);

    // 0x10128670 -> 0x101285B0: its element removed while its player is active
    ~zd_Viseur() override;

    // 0x10128720: x 1280, y 720 (the stage's pixels)
    void positionSet(f32 x, f32 y) override;
    void alphaSet(f32 a) override { alpha_ = a; }  // 0x10127590
    void scaleSet(f32 x, f32 y, bool send) override;  // 0x101287A0
    void frameSet(i32 f) override { frame_ = f; }     // 0x10128710
    void visibleSet(bool v) override { bits_ = (bits_ & ~1u) | (v ? 1u : 0u); }  // 0x101287D0
    bool visible() const override { return bits_ & 1; }  // 0x10128700
    void alternateSet(bool a) override { bits_ = (bits_ & ~2u) | (a ? 2u : 0u); }  // 0x10128780
    void update(f32 dt) override;   // 0x101287F0
    void elementCreate() override;  // 0x101289B0

protected:
    i32 kind_ = 1;           // +0x04: 1, 2 for the double one
    std::string dpsId_;      // +0x0C
    i32 element_ = -1;       // +0x10
    f32 x_ = 0, y_ = 0;      // +0x14, +0x18 (stage pixels)
    f32 alpha_ = 100;        // +0x1C
    f32 scaleX_ = 1, scaleY_ = 1;  // +0x20, +0x24
    i32 frame_ = 1;          // +0x28
    u32 bits_ = 0;           // +0x2C: 1 shown, 2 the second set of frames, 4 the scale sent
};

// The double crosshair (0x4C bytes, vtable 0x1032CC88, constructor 0x10128540: viseur3 with
// viseur3Sub): a second element, sent its own place, scale and alpha (0x10128900).
class zd_ViseurDouble final : public zd_Viseur {
public:
    zd_ViseurDouble(const std::string& dpsId, const std::string& subDpsId, u32 player);
    ~zd_ViseurDouble() override;  // 0x101286A0 -> 0x10128610
    void update(f32 dt) override;   // 0x10128900
    void elementCreate() override;  // 0x101289E0

private:
    std::string subDpsId_;        // +0x30
    i32 subElement_ = -1;         // +0x34
    f32 subX_ = 0, subY_ = 0;     // +0x38, +0x3C
    f32 subAlpha_ = 100;          // +0x40
    f32 subScaleX_ = 1, subScaleY_ = 1;  // +0x44, +0x48
};

}  // namespace rabbids
