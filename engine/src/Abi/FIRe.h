#pragma once

#include "Gear/Types.h"

// FIRe::FIRe_Interface: the HUD's Flash player as the gamecode drives it (the exe's
// FIRe::FIRe_Implementation, constructor 0x6E4340, vtable 0xC9D7C8 of 42 entries, registered as
// "FIRe::FIRe_Interface" by 0x607F40; the DLL keeps it in 0x10397C80; docs/formats/fire.md 3). A
// player is an index into FIRe's manager (the .fir's ten, 0x6E5580: the manager's +0x224 array);
// a movie element an index into a player's elements (its +0x54 array), each an entry of the
// movie's registry of display objects by _fireDPSId. Only what the gamecode calls is here, in the
// vtable's order, with the exe's names where its strings give them (movieElementSet...: the
// strings at 0xC9D870...), ours otherwise. [I] Strings cross as UTF-8 where the exe's are wchar_t
// (docs/deviations.md T35).
namespace FIRe {

// A listener of the movies' fscommand2 (the interface's eight slots, vt+0xA0 / +0xA4): FIRe's
// host (0x70F460) hands every listener the player's index (its +0x14), the argument count and the
// arguments after the command (0x6E5350), through the listener's vt+4.
class Listener {
public:
    virtual void fsCommand(u16 player, u16 count, const char* const* args) = 0;
    i32 slot = -1;  // +4: its slot in the interface, −1 while not registered

protected:
    ~Listener() = default;
};

// The gamecode's text localizer FIRe's Localizer.getText reaches (0xB10030 -> the player's host
// +0x510, 0xC398C0 -> the FIR modifier's localizer 0x7103D0 -> 0x7101B0 -> 0x708280: its AI
// instance's vt+0x3C, then this one's vt+4): rabbids::FireLocalizer's +0x30 (vtable 0x1034534C).
class Localizer {
public:
    // vt+4 (0x1024F640): the text of a reference ("5 264 0"), null for none; valid until the next call
    virtual const char* localize(const char* reference) = 0;

protected:
    ~Localizer() = default;
};

class FIRe_Interface {
public:
    // vt+0x0C (0x6E5540 -> 0x6E5580 -> the player's movie 0xAB2A80): the event call, the event's
    // name and its arguments to the player's movie (its ExtendedEvents listeners' onEvent); true
    // when the movie took it, false for no such player
    virtual bool eventCall(u32 player, const char* name, u16 count, const char* const* args) = 0;

    // vt+0x1C (0x6E52D0): the player's flag 0x80 (its +0x18) set or cleared [I: what it does]
    virtual void playerFlag80Set(u32 player, bool on) = 0;

    // vt+0x20 / +0x24 (0x6E4450 / 0x6E4A70): the player's flag 0x10 set or cleared, read: it
    // advances (with its movie's flags 4 and 8, 0x62A9A0) and draws (with 0x100, 0x62A6D0)
    virtual void playerActiveSet(u32 player, bool on) = 0;
    virtual bool playerActiveGet(u32 player) = 0;

    // vt+0x28 / +0x2C (0x6E57B0 / 0x6E4C60): the player's flag 0x100: it draws (0x62A6D0)
    virtual void playerDrawnSet(u32 player, bool on) = 0;
    virtual bool playerDrawnGet(u32 player) = 0;

    // vt+0x30 / +0x34 (0x6E44C0 / 0x6E4AE0): its movie's flag 4: the movie runs and draws
    virtual void movieRunSet(u32 player, bool on) = 0;
    virtual bool movieRunGet(u32 player) = 0;

    // vt+0x38 (0x6E4C00): the player's movie instance (+0x28): non-zero once it's loaded
    virtual bool playerMovieLoaded(u32 player) = 0;

    // vt+0x3C (0x6E5700): its movie's flag 2 set or cleared [I: what it does]
    virtual void movieFlag2Set(u32 player, bool on) = 0;

    // vt+0x4C (0x6E5830 -> 0x629770): the display the player draws on (+0x16; 0x628900 draws it
    // only on that display)
    virtual void playerDisplaySet(u32 player, i16 display) = 0;

    // vt+0x58 (0x6E45E0 -> 0x628A90): the movie element of that _fireDPSId name, made when the
    // player has none (its entry in the movie's registry made too); −1 for no such player
    virtual i32 movieElementCreate(u32 player, const char* name) = 0;

    // vt+0x5C (0x6E4650 -> 0x628C00): the element removed, its object hidden first (its destructor
    // 0x70D150 -> 0xAB4E80 with 0); true when there was one
    virtual bool movieElementRemove(u32 player, i32 element) = 0;

    // vt+0x64...+0x88 (0x6E4F10...): the element's object's properties through FIRe's native
    // setter (0xAFDAE0); each false when the element isn't valid or FIRe refuses the value.
    // Positions in stage pixels (property 0x1A), the scale as a factor (x 100, property 0x1B),
    // the size in pixels (0x1C), the rotation in radians (x 57.295776 to _rotation), the alpha
    // from 0 to 1 (x 100 to _alpha; refused outside, 0xAB4200), the text (0xAC0D90), a frame
    // (1-based) or a label to go to, stopped or playing (0xAD4280)
    virtual bool movieElementSetPosXY(u32 player, i32 element, f32 x, f32 y) = 0;
    virtual bool movieElementSetScale(u32 player, i32 element, f32 x, f32 y) = 0;
    virtual bool movieElementSetSize(u32 player, i32 element, f32 width, f32 height) = 0;
    virtual bool movieElementSetRotation(u32 player, i32 element, f32 radians) = 0;
    virtual bool movieElementSetVisible(u32 player, i32 element, bool visible) = 0;
    virtual bool movieElementSetAlpha(u32 player, i32 element, f32 alpha) = 0;
    virtual bool movieElementSetText(u32 player, i32 element, const char* text) = 0;
    virtual bool movieElementGotoFrame(u32 player, i32 element, i32 frame, bool play) = 0;
    virtual bool movieElementGotoFrameLabel(u32 player, i32 element, const char* label, bool play) = 0;

    // vt+0x8C (0x6E4990 -> 0xAB41E0): the element's entry holds a display object
    virtual bool isMovieElementValid(u32 player, i32 element) = 0;

    // vt+0x90 (0x6E49E0 -> 0xAB3F70): its object's _visible
    virtual bool isMovieElementVisible(u32 player, i32 element) = 0;

    // vt+0x94/+0x9C (called by 0x10006CC0): the stage-space hit
    // rectangle that the PC menu reads in 0x10006CC0.
    virtual bool movieElementSizeGet(u32 player, i32 element, f32* width, f32* height) = 0;

    // vt+0x98 (0x6E4D30 -> 0x70D2F0 -> 0xAB3E30, "movieElementGetScale"): its _xscale and _yscale
    // over 100 (the inventory's bag items' touch zones, 0x101264D0)
    virtual bool movieElementScaleGet(u32 player, i32 element, f32* x, f32* y) = 0;
    virtual bool movieElementPosGet(u32 player, i32 element, f32* x, f32* y) = 0;

    // vt+0xA0 (0x6E5490): the listener in a free slot (its slot written); 0, or 2 when it's
    // registered already, 3 when the eight slots are taken
    virtual i32 listenerAdd(Listener* listener) = 0;

    // vt+0xA4 (0x6E5890): out of its slot; true when it wasn't registered
    virtual bool listenerRemove(Listener* listener) = 0;

    // Port extension: draw the same clip at extra stage positions, within its original masks.
    struct Placement {
        f32 x, y, alpha, radians;
        bool showHeading = false;
    };
    virtual void movieElementCopies(u32 player, i32 element, const Placement* copies, u32 count) = 0;

protected:
    ~FIRe_Interface() = default;
};

}  // namespace FIRe
