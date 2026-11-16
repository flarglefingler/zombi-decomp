#pragma once

#include <string>

#include "Gear/Core/Types.h"

// A HUD element: a clip of a FIRe movie the gamecode changes through the interface's movie
// element (0x3C bytes, vtable 0x1032C9D0, constructor 0x101252B0 -> 0x10125900; no RTTI, so the name is ours).
// It's made with the _fireDPSId the movie gives the clip (dps_healthBar, dps_ammo_indicator...)
// and FIRe's player, keeps the properties it was asked for with a flag each, and its update
// sends the changed ones while its element is valid and its player active (0x10125740). The HUD
// (Rabbids/UserInterface/Hud/Hud.h) holds ten. docs/formats/fire.md 3.
namespace Rabbids {

class HudElement {
public:
    // 0x101252B0 -> 0x10125900: no element yet, every property unset (−1), the visibility to send
    // (flag 2) as hidden
    HudElement(const std::string& dpsId, u32 player);

    // 0x10125350: the element removed (vt+0x5C) when it has one and its player is active
    virtual ~HudElement();

    // vt+0x04 (0x10125500): the position (stage pixels) to send when either coordinate changed
    // by more than MTH_FloatNullEpsilon's 0.0001 (flag 0x40)
    virtual void positionSet(f32 x, f32 y);

    // vt+0x08 (0x10125640): the scale (flag 0x20)
    virtual void scaleSet(f32 x, f32 y);

    // vt+0x0C (0x10125620): the rotation (radians), sent by every update while it's >= 0
    virtual void rotationSet(f32 radians) { rotation_ = radians; }

    // vt+0x10 (0x10125740): the update
    virtual void update(f32 dt);

    // vt+0x14 (0x10125980): its movie element made (vt+0x58 with its _fireDPSId) when it has none
    virtual void elementCreate();

    // vt+0x18 (0x101256B0): the size (flag 0x10)
    virtual void sizeSet(f32 width, f32 height);

    // 0x10125570: the position from a ratio of the screen: without `ratio` 1280 × 720, else by the
    // layout 0 (684 × 384), 1 (854 × 480) or another (1280 × 720); the position set (vt+4) and +0x34
    void positionSetRatio(f32 x, f32 y, i32 layout, bool ratio);

    // 0x101258C0: its size (FIRe vt+0x94, +0x20 / +0x24) and place (vt+0x9C, +0x18 / +0x1C) read
    // from its movie element
    void placeRead();

    // 0x101253C0: the size read from its movie element unless known (+0x35), the place unless set
    // (+0x34), then both known
    void placeKnow();

    // 0x10125420: the size to be read again by the next 0x101253C0
    void sizeForget() { sizeKnown_ = false; }

    // 0x101254E0: the size (0x101253C0, then +0x20 / +0x24)
    void sizeGet(f32* width, f32* height) {
        placeKnow();
        *width = width_;
        *height = height_;
    }

    // 0x10125430: its place (0x101253C0) as a ratio of the screen: without `ratio` of 1280 × 720,
    // else of the layout 0 (684 × 384), 1 (854 × 480) or another (1280 × 720)
    void positionGetRatio(f32* x, f32* y, i32 layout, bool ratio);

    // 0x10096440: the frame to send (+0x10, flag 8) and whether it plays (flag 4), when either differs
    void framePlaySet(i32 frame, bool play) {
        if (frame_ != frame || bool(flags_ & 4) != play) {
            frame_ = frame;
            flags_ = (flags_ & ~4u) | (play ? 4u : 0u) | 8u;
        }
    }

    // 0x10125720: its text (FIRe vt+0x80), sent at once
    void textSet(const std::string& text);

    // 0x10098A80: shown or hidden (flag 1), the visibility to send (flag 2), when FIRe's _visible
    // (the interface's vt+0x90) or the flag differs, or one is to send already
    void visibleSet(bool visible);

    // 0x100E2420: the alpha (0-1) to send (flag 0x80) when it differs from the kept one by more
    // than MTH_FloatNullEpsilon's 0.0001
    void alphaSetIfChanged(f32 alpha);

    // The flags (+0x38): 1 visible, 2 the visibility to send, 4 the frame plays, 8 the frame to
    // send, 0x10 the size, 0x20 the scale, 0x40 the position, 0x80 the alpha
    u32 flags() const { return flags_; }
    void flagsSet(u32 f) { flags_ = f; }

    // +0x10: the frame to send (with flags 8 and 1)
    i32 frame() const { return frame_; }
    void frameSet(i32 f) { frame_ = f; }

    // +0x14: the alpha (0-1) to send with flag 0x80
    f32 alpha() const { return alpha_; }
    void alphaSet(f32 a) { alpha_ = a; }
    u32 player() const { return player_; }   // +0x04
    i32 element() const { return element_; } // +0x0C
    f32 x() const { return x_; }             // +0x18
    f32 y() const { return y_; }             // +0x1C
    f32 width() const { return width_; }     // +0x20
    f32 height() const { return height_; }  // +0x24

protected:
    // 0x10125500's position kept without its test (the bag item's override, 0x101264D0)
    void positionKeep(f32 x, f32 y) {
        flags_ |= 0x40;
        x_ = x;
        y_ = y;
        changed_ = true;
    }

private:
    u32 player_ = 0;           // +0x04: FIRe's player
    std::string dpsId_;        // +0x08
    i32 element_ = -1;         // +0x0C
    i32 frame_ = 0;            // +0x10
    f32 alpha_ = -1;           // +0x14
    f32 x_ = -1, y_ = -1;      // +0x18, +0x1C
    f32 width_ = -1, height_ = -1;  // +0x20, +0x24
    f32 scaleX_ = -1, scaleY_ = -1; // +0x28, +0x2C
    f32 rotation_ = -1;        // +0x30
    bool changed_ = false;     // +0x34: the position or size set (0x101253C0 reads the place unless it is)
    bool sizeKnown_ = false;   // +0x35: the size read (0x101253C0)
    u32 flags_ = 2;            // +0x38
};

}  // namespace Rabbids
