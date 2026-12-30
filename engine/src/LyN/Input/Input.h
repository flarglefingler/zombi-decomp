#pragma once

#include <array>
#include <functional>
#include <utility>

#include "Abi/Input.h"
#include "Gear/Math/Math.h"

// The input the game reads each frame and the pad view of it.
//   Input           this frame's keyboard, mouse and pad state, which the platform sets (or a scripted input), and
//                   the IO_* natives that read it (the keyboard by virtual key, the mouse buttons and wheel)
//   LastDevice      [I] T356: which device the player used last (the keyboard or a pad), for the prompts' glyphs
//   PadInterface    LyN's view of the XInput pads, the io::Interface the gamecode asks (Abi/Input.h)
// Was: Input.h / Input.cpp (Input), LastDevice.h / LastDevice.cpp (LastDevice), Pad.h / Pad.cpp (PadInterface).
// Docs: docs/player.md, docs/deviations.md T155 and T356.

namespace LyN::Input {

// IO: the input the game reads this frame, which the platform (or a scripted input) sets before
// the frame, and the IO_* natives that read it (Abi/AiFunctionTable.h). The game reads the
// keyboard by Windows virtual key; the platform maps its key codes to them.
struct Input {
    std::array<bool, 256> vk{};  // Windows virtual-key states
    u32 mouseButtons = 0;        // bit 0 left, 1 right, 2 middle (masks 8 and 16 are the wheel's below)
    f32 mouseX = 0, mouseY = 0;  // the mouse's move since the last frame, in counts (x right, y down)

    // the pointer normalised to the 16:9 rectangle centred in the window (0x45EB30, io vt+0xB8; the host's app.mm)
    f32 pointerX = 0, pointerY = 0;

    // The wheel's move this frame (DirectInput's lZ: 120 a notch, up positive), which the exe's mouse
    // "buttons" 8 (up) and 16 (down) read (0x45F0F0, 0x45EF90, 0x45F040; the poll 0x45EEE0 keeps it
    // at 0xD92834 and the change, the last poll's less this one, at 0xD92838)
    i32 wheel = 0;
    ::io::XInputPad pads[4];  // XInputGetState's four user indices (0x54F850, 0x5677A0)
    bool windowActive = true;  // GetActiveWindow == the game's display (0x10001A80)
#ifdef ZD_VR
    ::io::Hands hands;
#endif
};

// The cursor (client pixels, or points on a Retina display, with their own window size) as the IO's
// pointer: normalised to the 16:9 rectangle centred in the window (0x45EE70 sizes it, 0x45EB30 reads it):
// the width (height / 9) x 16 and the height (width / 16) x 9 in integers, each kept within the window,
// its origin half the leftover rounded down (which can differ by a pixel from the game's viewport,
// 0x48D2D0, rounded to the nearest). A cursor in a bar reads below 0 or above 1; a window with no
// rectangle reads 0.
void pointerInWindow(f32 cursorX, f32 cursorY, i32 windowWidth, i32 windowHeight, f32& x, f32& y);

// This frame's input (the last frame's kept for the edge tests).
void set(const Input& input);
const Input& current();
const Input& previous();

// The natives.
i64 IO_KeyboardKeyPressed(i64 virtualKey);  // 0x6BDD80 -> 0xBB6F20

// A mask of 8: the wheel moved up this frame; 16: down (0x45F0F0); the others the buttons.
i64 IO_MouseButtonPressed(i64 buttonMask);  // 0x6BE0A0 -> 0x45F0F0
void IO_MouseMove(Gear::Vec3* move);         // 0x6BE180 -> 0x45EA20

// The edges: held this frame and not the last (just pressed), or the other way round (just
// released). The exe asks its input device (the keyboard's 0xBB6xxx, the mouse's 0x45EF90 /
// 0x45F040: DirectInput's per-button "pressed / released since the last poll", the device's vt+0x40
// and +8's vt+4); here the platform's input, frame to frame. The wheel's masks (8, 16) are the
// exe's own: just pressed when it moves that way more than the last frame (8: this frame's move
// positive and above the last's), just released when it stops (0x45EF90, 0x45F040).
i64 IO_KeyboardKeyJustPressed(i64 virtualKey);   // 582, 0x6BDC00
i64 IO_KeyboardKeyJustReleased(i64 virtualKey);  // 583, 0x6BDCC0
i64 IO_MouseButtonJustPressed(i64 buttonMask);   // 585, 0x6BDE40 -> 0x45EF90
i64 IO_MouseButtonJustReleased(i64 buttonMask);  // 586, 0x6BDF00 -> 0x45F040

// [I] The input device the player last used, which decides whether the movies' buttons are the pad's
// or the keyboard's while a pad is connected (docs/deviations.md T356). The exe and the DLL keep no
// such state: no code was found that clears a registered pad's "in use" flag (io::Interface vt+0x5C
// and +0x60 are called only with 1 and, at a start screen's press, the chosen pad); the rule comes
// from the retail game as the user played it (a pad plugged in and untouched shows the pad's glyph
// at the start screen; after the keyboard has been used the prompts show the keyboard's keys, and
// the next time a prompt is shown after the pad was used, the pad's button).
enum class LastDevice { None, Keyboard, Pad };

// The state after this frame's input (`before` the last frame's): a key, a mouse button, the wheel or
// a mouse move makes the keyboard the last device; a pad button pressed, a trigger past the pad's
// threshold or a stick moved past its dead zone, or a pad that has just been connected, the pad.
// With the game's window not the active one nothing counts (0x10001A80). Called by io::set.
void lastDeviceUpdate(const Input& before, const Input& now);

LastDevice lastDevice();
void lastDeviceReset();

// LyN's pad view over XInputGetState, 0x54F850 -> 0x5677A0/0x567340 -> 0xBB6F60/0xBB7940.
class PadInterface final : public ::io::Interface {
public:
    i32 drcPadIndex() const override { return -1; }  // 0xBA0A00
    i32 xboxPadIndex() const override;
    f32 padDeadZone() const override { return deadZone_; }
    void padDeadZoneSet(f32 zone) override { deadZone_ = zone; }  // 0xBB4D00
    bool padExists(i32 pad) const override;
    void padStick(Gear::Vec3* out, i32 pad, i32 stick) const override;
    bool padInUse(i32 pad) const override;
    bool padLastUsed(i32 pad) const override;
    bool padHeld(i32 pad, u32 mask) const override;
    bool padJustPressed(i32 pad, u32 mask) const override;
    bool padJustReleased(i32 pad, u32 mask) const override;
    bool windowActive() const override;
    void mousePosition(Gear::Vec3* out) const override;
    bool mouseJustPressed(u32 mask) const override { return IO_MouseButtonJustPressed(i64(mask)) != 0; }
    bool mouseJustReleased(u32 mask) const override { return IO_MouseButtonJustReleased(i64(mask)) != 0; }
    void padVibrate(i32 pad, i32 motor, f32 force, f32 duration) override;
    void cursorCentre() override { cursorCentred_ = true; }
#ifdef ZD_VR
    const ::io::Hands& hands() const override { return current().hands; }
    void handStateSet(const ::io::HandState& state) override { handState_ = state; }
    const ::io::HandState& handState() const { return handState_; }
    void handScannerSet(const ::io::HandScanner& scanner) override { handScanner_ = scanner; }
    const ::io::HandScanner& handScanner() const { return handScanner_; }
#endif

    void rumbleOutputSet(std::function<void(i32, u16, u16, u32)> output) { rumble_ = std::move(output); }

    // Whether the gamecode put the cursor at the window's centre (cursorCentre) since the last
    // call: the host's mouse capture for the frames it does
    bool cursorCentredTake() {
        const bool centred = cursorCentred_;
        cursorCentred_ = false;
        return centred;
    }

private:
    f32 deadZone_ = 0.1f;  // +4, 0xBA0790
    std::function<void(i32, u16, u16, u32)> rumble_;
    bool cursorCentred_ = false;
#ifdef ZD_VR
    ::io::HandState handState_;
    ::io::HandScanner handScanner_;
#endif
};

}  // namespace LyN::Input
