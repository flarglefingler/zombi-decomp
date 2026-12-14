#pragma once

#include <string>

#include "Gear/Types.h"

// HudElement (header): the HUD's building blocks, the clips of the FIRe movies that the gamecode changes while the game
// runs. HudElement is one clip with the properties it was asked for (position, size, scale, alpha, frame, visibility,
// text), each sent to FIRe by the next update; formatW is the gamecode's wide-string formatter that the HUD's callers
// use for the arguments of FIRe events; Crosshair, Viseur and ViseurDouble are the HUD's crosshairs (the base that
// does nothing, a clip, and the clip with a second element).
// Was: hud_element.h (HudElement), string_format.h (formatW), HudCrosshair.h (Crosshair, Viseur, ViseurDouble).
// Specified in docs/formats/fire.md 3 (the elements) and 7 (the crosshairs).

namespace Rabbids {

// A HUD element: a clip of a FIRe movie the gamecode changes through the interface's movie
// element (0x3C bytes, vtable 0x1032C9D0, constructor 0x101252B0 -> 0x10125900; no RTTI, so the name is ours).
// It's made with the _fireDPSId the movie gives the clip (dps_healthBar, dps_ammo_indicator...)
// and FIRe's player, keeps the properties it was asked for with a flag each, and its update
// sends the changed ones while its element is valid and its player active (0x10125740). The HUD
// (Rabbids/UserInterface/Hud/Hud.h) holds ten. docs/formats/fire.md 3.
class HudElement {
public:
    // The flags (+0x38): what the element holds, and what its next update has still to send to FIRe.
    static constexpr u32 kFlagVisible = 1;           // shown (the kept visibility)
    static constexpr u32 kFlagVisibilityToSend = 2;  // the visibility to send
    static constexpr u32 kFlagFramePlays = 4;        // the frame plays (else it stops there)
    static constexpr u32 kFlagFrameToSend = 8;       // the frame to send
    static constexpr u32 kFlagSizeToSend = 0x10;     // the size to send
    static constexpr u32 kFlagScaleToSend = 0x20;    // the scale to send
    static constexpr u32 kFlagPositionToSend = 0x40; // the position to send
    static constexpr u32 kFlagAlphaToSend = 0x80;    // the alpha to send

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
    static constexpr f32 kLayout1Width = 854.0f;
    static constexpr f32 kLayout1Height = 480.0f;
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
        if (frame_ != frame || bool(flags_ & kFlagFramePlays) != play) {
            frame_ = frame;
            flags_ = (flags_ & ~kFlagFramePlays) | (play ? kFlagFramePlays : 0u) | kFlagFrameToSend;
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
    // send, 0x10 the size, 0x20 the scale, 0x40 the position, 0x80 the alpha (the kFlag... constants)
    u32 flags() const { return flags_; }
    void flagsSet(u32 newFlags) { flags_ = newFlags; }

    // +0x10: the frame to send (with flags 8 and 1)
    i32 frame() const { return frame_; }
    void frameSet(i32 frame) { frame_ = frame; }

    // +0x14: the alpha (0-1) to send with flag 0x80
    f32 alpha() const { return alpha_; }
    void alphaSet(f32 alpha) { alpha_ = alpha; }
    u32 player() const { return player_; }   // +0x04
    i32 element() const { return element_; } // +0x0C
    f32 x() const { return x_; }             // +0x18
    f32 y() const { return y_; }             // +0x1C
    f32 width() const { return width_; }     // +0x20
    f32 height() const { return height_; }  // +0x24

protected:
    // 0x10125500's position kept without its test (the bag item's override, 0x101264D0)
    void positionKeep(f32 x, f32 y) {
        flags_ |= kFlagPositionToSend;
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
    u32 flags_ = kFlagVisibilityToSend;  // +0x38
};

// 0x102FDC20: the gamecode's formatting of an event's argument, _vsnwprintf_s(buffer, size, count,
// format, ...) on a copy of the wide format (0x102FDAF0): at most `count` characters are kept (the
// CRT's helper writes count + 1, then puts the terminator at `count`), so "%f" of 0.89899 into
// (8, 7) is "0.89899". The formats the HUD's callers pass: "%d" and "%f" (L"%d" 0x10319260, L"%f"
// 0x10329294). [I] The host's printf stands in for the CRT's (the same digits for these values);
// the result is UTF-8 (docs/deviations.md T35 (2)).
std::string formatW(size_t size, size_t count, const char* format, ...);

// The HUD's crosshairs (no RTTI, so the name is ours): the HUD (Rabbids/UserInterface/Hud/Hud.h) holds six,
// +0x30...+0x44, of which +0xC is the current one (the others hidden every update). docs/formats/fire.md 7.
// The crosshairs' base (0xC bytes, vtable 0x1032CC38: +4 0, +8 FIRe's player): every method does
// nothing (the HUD's +0x40, an empty slot)
class Crosshair {
public:
    explicit Crosshair(u32 player) : player_(player) {}
    virtual ~Crosshair() = default;

    // vt+0x04: the position as ratios of the screen
    virtual void positionSet(f32 /*x*/, f32 /*y*/) {}

    // vt+0x08: the alpha (+0x1C)
    virtual void alphaSet(f32 /*alpha*/) {}

    // vt+0x0C: the scale and whether it's sent (flag 4)
    virtual void scaleSet(f32 /*x*/, f32 /*y*/, bool /*send*/) {}

    // vt+0x10: the frame (+0x28)
    virtual void frameSet(i32 /*frame*/) {}

    // vt+0x14: shown or not (flag 1)
    virtual void visibleSet(bool /*shown*/) {}

    // vt+0x18: shown
    virtual bool visible() const { return false; }

    // vt+0x1C: the frame's second set (flag 2: +400)
    virtual void alternateSet(bool /*alternate*/) {}

    // vt+0x20: the update
    virtual void update(f32 /*dt*/) {}

    // vt+0x24: its movie elements made
    virtual void elementCreate() {}

protected:
    u32 player_;  // +0x08
};

// A crosshair clip (0x30 bytes, vtable 0x1032CC60, constructor 0x101284C0): its movie element is
// made with the clip's _fireDPSId (viseur0...); every update sends its place, alpha, frame and
// visibility while the element is valid (0x101287F0).
class Viseur : public Crosshair {
public:
    // 0x101284C0: at (0, 0), alpha 100, scale 1, frame 1, hidden
    Viseur(const std::string& dpsId, u32 player);

    // 0x10128670 -> 0x101285B0: its element removed while its player is active
    ~Viseur() override;

    // 0x10128720: x 1280, y 720 (the stage's pixels)
    void positionSet(f32 x, f32 y) override;
    void alphaSet(f32 alpha) override { alpha_ = alpha; }  // 0x10127590
    void scaleSet(f32 x, f32 y, bool send) override;       // 0x101287A0
    void frameSet(i32 frame) override { frame_ = frame; }  // 0x10128710
    void visibleSet(bool shown) override { bits_ = (bits_ & ~kBitShown) | (shown ? kBitShown : 0u); }  // 0x101287D0
    bool visible() const override { return bits_ & kBitShown; }  // 0x10128700
    void alternateSet(bool alternate) override {  // 0x10128780
        bits_ = (bits_ & ~kBitSecondSet) | (alternate ? kBitSecondSet : 0u);
    }

    void update(f32 dt) override;   // 0x101287F0
    void elementCreate() override;  // 0x101289B0

protected:
    // The bits (+0x2C)
    static constexpr u32 kBitShown = 1;      // shown
    static constexpr u32 kBitSecondSet = 2;  // the second set of frames (frame + 400)
    static constexpr u32 kBitScaleSent = 4;  // the scale is sent

    i32 kind_ = 1;           // +0x04: 1, 2 for the double one
    std::string dpsId_;      // +0x0C
    i32 element_ = -1;       // +0x10
    f32 x_ = 0, y_ = 0;      // +0x14, +0x18 (stage pixels)
    f32 alpha_ = 100;        // +0x1C
    f32 scaleX_ = 1, scaleY_ = 1;  // +0x20, +0x24
    i32 frame_ = 1;          // +0x28
    u32 bits_ = 0;           // +0x2C: 1 shown, 2 the second set of frames, 4 the scale sent (the kBit... constants)
};

// The double crosshair (0x4C bytes, vtable 0x1032CC88, constructor 0x10128540: viseur3 with
// viseur3Sub): a second element, sent its own place, scale and alpha (0x10128900).
class ViseurDouble final : public Viseur {
public:
    ViseurDouble(const std::string& dpsId, const std::string& subDpsId, u32 player);
    ~ViseurDouble() override;  // 0x101286A0 -> 0x10128610
    void update(f32 dt) override;   // 0x10128900
    void elementCreate() override;  // 0x101289E0

private:
    std::string subDpsId_;        // +0x30
    i32 subElement_ = -1;         // +0x34
    f32 subX_ = 0, subY_ = 0;     // +0x38, +0x3C
    f32 subAlpha_ = 100;          // +0x40
    f32 subScaleX_ = 1, subScaleY_ = 1;  // +0x44, +0x48
};

}  // namespace Rabbids
