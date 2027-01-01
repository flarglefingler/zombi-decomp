#pragma once

#include <optional>

#include "Gear/Math/Math.h"

// io::Interface: the pad half of the exe's input interface (vtable 0xD14768), plus the mouse and
// window-focus reads the gamecode makes. The DLL obtains it from the interface registry, as it does
// the other engine interfaces. XInputPad is the host's raw pad state: the host supplies XInput
// state, and the engine applies Gear's button and axis rules before these LyN-facing methods
// read it. Slots (vt+...) and the exe/DLL addresses are in the method comments below.
namespace io {

struct XInputPad {
    bool connected = false;
    u32 packet = 0;
    u16 buttons = 0;
    u8 leftTrigger = 0;
    u8 rightTrigger = 0;
    i16 thumbLX = 0;
    i16 thumbLY = 0;
    i16 thumbRX = 0;
    i16 thumbRY = 0;
};

#ifdef ZD_VR
// Ours, not the exe's (docs/after-finishing/vr.md): the player's hands in a headset. The matrices' axes are the game's
// (X right, Y ahead, Z up); their places are from the player's camera's, in the world's directions.
struct Hands {
    bool eyes = false;  // the level is drawn for a headset's eyes: STR shows kWorldTextViewport's entries
    bool control = false;  // the player moves freely: no menu, cinematic, ladder or forced move
    bool tracked = false;  // the right one
    Gear::Mat4 aim;        // where it points
    Gear::Mat4 grip;       // in the fist, ahead along what it holds
    bool leftTracked = false;
    Gear::Mat4 leftGrip, leftAim;
    bool leftHolds = false;  // it is closed on what is near
    Gear::Mat4 head;
    bool shove = false;  // both were pushed out ahead, this frame
    f32 swing = 0;       // metres a second of what it swings, 0 without a swing
    f32 swingAge = 0;    // seconds since that motion began
    Gear::Vec3 toss;     // its velocity, in the frame a throw lets go
};

// STR's viewport whose entries' positions are places in the world, which each eye projects for itself
constexpr i64 kWorldTextViewport = 0x40;

// Of the pad's screen, all around what is drawn on it: its glass goes on under the bezels
constexpr f32 kPadMargin = 0.03f;

// How much wider the backpack and the other applications are drawn on it, to its glass's sides: their movie leaves its own
// empty
constexpr f32 kPadMenuAcross = 1 / (1 - 2 * kPadMargin);

// The tab's height, in parts of the screen's
constexpr f32 kPadTabHeight = 0.11f;

// What the gamecode has put in that hand
enum class HandUse { Free, Pointing, Swinging, Scanning };

// The Prepper pad as the map: not the player's or in the scanner's use, on the left hip, or in the left hand
enum class HandPad { None, Worn, Held };

// What the gamecode makes of the hands
struct HandState {
    HandUse use = HandUse::Free;
    bool arms = false;  // the first-person arms are on them
    bool both = false;  // the left one holds what the right one does
    bool scope = false;  // the head is behind its scope, whose picture the HandScreen is
    HandPad pad = HandPad::None;  // held, the HandScreen is its screen
    bool padEdge = false;  // held, with the right hand at its free edge: closed there, that hand asks for the scanner
    bool padMenu = false;  // held, with the backpack and the GamePad's other applications on its screen
    bool points = false;  // the right hand is a finger at that screen
    bool touches = false;  // on it, and not on the tab
    f32 touchX = 0, touchY = 0;  // where, from its top left, 0 to 1
    Gear::Mat4 aim;  // the aim of what they hold, in the axes of the right one's
};

// The scanner in that hand, the scope on its weapon or the pad in the left one, in the world: the screen, and the camera
// whose picture it shows (none for the pad: the minimap has its own). The matrices' axes are the game's: the screen is seen
// looking ahead
struct HandScreen {
    Gear::Mat4 screen;  // at its middle
    f32 width = 0, height = 0;
    Gear::Mat4 view;
    f32 fovY = 0;
    // The pad's: how far down the backpack's sheet is over the map, 0 to 1, and the middle of the tab on its edge
    f32 slide = 0;
    std::optional<f32> tab;
    bool tabBack = false;  // the one that closes it, inside the edge
};
#endif

class Interface {
public:
    // vt+0x18 (0xBA0A00 on PC: -1): the GamePad's (DRC's) pad index; the PC build has none. The
    // views manager (0x102DF840, 0x102E0040) and the rumble (0x102BE490) test it.
    virtual i32 drcPadIndex() const = 0;

    // 0x10196F80 asks vt+0x20 for the Xbox pad's index (0xBA09D0: 0 if pad 0 exists, -1 if not).
    virtual i32 xboxPadIndex() const = 0;

    // vt+0x24, 0xBB3EF0: the interface threshold (+4), initialised to 0.1 by 0xBA0790.
    virtual f32 padDeadZone() const = 0;

    // vt+0x28, 0xBB4D00: the same threshold (+4) set. The universe's reset (0x1018F7E0) sets it from its
    // m_ControlTweaks_DeadZonesPercentage (0.015 in the shipped data, not the 0.1 of the constructor)
    virtual void padDeadZoneSet(f32 zone) = 0;

    // vt+0x2C / +0x30: 0xBB4A00 and 0xBB4260 -> 0xBB7940.
    virtual bool padExists(i32 pad) const = 0;
    virtual void padStick(Gear::Vec3* out, i32 pad, i32 stick) const = 0;

    // vt+0x64: 0xBB4AB0 -> 0xBB81F0, whether the pad has its player-slot registration.
    virtual bool padInUse(i32 pad) const = 0;

    // [I] Not the exe's (T356): whether the pad is the device the player last used, which decides
    // the movies' glyph set while a pad is connected; true for a connected pad until the keyboard or
    // the mouse is used, and again once the pad is.
    virtual bool padLastUsed(i32 pad) const = 0;

    // vt+0xA0 / +0xA4 / +0xA8: 0xBB4960 / 0xBB4820 / 0xBB48C0, LyN button masks.
    virtual bool padHeld(i32 pad, u32 mask) const = 0;
    virtual bool padJustPressed(i32 pad, u32 mask) const = 0;
    virtual bool padJustReleased(i32 pad, u32 mask) const = 0;

    // 0x10001A80 / 0x10001840 / 0x10001960 only test keys and pads when the game's display is
    // the active window. The host supplies that state in place of GetActiveWindow.
    virtual bool windowActive() const = 0;

    // vt+0xB8, read by the main menu's 0x10009A60/0x10007F70 hit tests and the game flow's touch
    // feed (0x1019EFF0).
    virtual void mousePosition(Gear::Vec3* out) const = 0;

    // vt+0xB0 / +0xB4 (0xBA0B20 -> 0x45EF90, 0xBA0B90 -> 0x45F040): a mouse button mask (1 the left)
    // just pressed / just released, as the IO natives' IO_MouseButtonJustPressed / JustReleased
    virtual bool mouseJustPressed(u32 mask) const = 0;
    virtual bool mouseJustReleased(u32 mask) const = 0;

    // io::Interface vt+0xBC: pad, motor (0/1), force 0..1, duration in seconds.
    virtual void padVibrate(i32 pad, i32 motor, f32 force, f32 duration) = 0;

    // [I] Not the exe's interface: the DLL's own Win32 call. While the keyboard input's +0x428 is set
    // the player controller's update (0x100F4380 -> 0x10004500) puts the system cursor at the centre
    // of the game's window (GetWindowRect, SetCursorPos) when that window is the active one; the host
    // holds the mouse for the frames it was asked to (docs/deviations.md T155).
    virtual void cursorCentre() = 0;

#ifdef ZD_VR
    virtual const Hands& hands() const = 0;
    virtual void handStateSet(const HandState& state) = 0;
    virtual void
    handScreenSet(const HandScreen& screen) = 0;  // while the hand's use is Scanning, with `scope` or with the pad held
#endif

protected:
    ~Interface() = default;
};

}  // namespace io
