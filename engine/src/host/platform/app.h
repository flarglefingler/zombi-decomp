#pragma once

#include "abi/io.h"
#include <utility>
#include <vector>

// Window + main loop. The implementation (platform/sdl/) is SDL3's window, events and gamepads
// with a Metal layer from SDL's Metal view; everything above this layer is plain C++.
namespace platform {

// A pad as XInput reports it: XInputGetState's XINPUT_GAMEPAD, which ZOMBI.exe's pad device reads
// (0x5677A0) and turns into LyN's pad state (0x567340; docs/player.md, The pad). The platform
// fills it from SDL's gamepad API.
using XInputPad = io::XInputPad;

struct Input {
    bool keys[128] = {};  // indexed by lowercase ASCII ('w', 'a', ...); shift is separate
    bool shift = false;
    bool mouseDown = false;
    f32 mouseDX = 0;      // pixels moved since last frame while the button is held
    f32 mouseDY = 0;
    f32 scroll = 0;       // wheel delta since last frame

    // For the game, which reads keys by Windows virtual key (the platform maps its key codes;
    // left and right modifiers set both their own code and the generic one).
    bool vk[256] = {};
    u32 mouseButtons = 0;  // bit 0 left, 1 right, 2 middle, 3 and 4 the side buttons
    // The mouse's movement since the last frame while it's captured (or dragged), unscaled by
    // the window (x right, y down, like the game's IO_MouseMove).
    f32 rawMouseX = 0, rawMouseY = 0;
    // Window-relative pointer for the PC menu's io::Interface vt+0xB8.
    f32 pointerX = 0, pointerY = 0;
    // XInput's four user indices, read every frame by io::PadInterface.
    XInputPad pads[4];
    bool windowActive = true;  // the game's key tests require the display to be the active window

    bool key(char c) const { return keys[u8(c) & 127]; }
};

// A key pressed (or repeating), before it reaches Input: what a text field needs for its keys
// (the viewer's developer console, host/devconsole). vk: the Windows virtual key (Input::vk's
// index, 0 for none); text: the character the key gives with Shift and the other modifiers held
// (UTF-8, empty for keys that give none); plain: its character without them. The text a key
// types, dead keys and input methods included, comes through AppHandler::textInput.
struct KeyPress {
    u8 vk = 0;
    char text[16] = {};
    char plain[8] = {};
    bool shift = false, control = false, option = false, command = false;
    bool repeat = false;
};

class AppHandler {
public:
    virtual ~AppHandler() = default;
    virtual void update(f32 dt, const Input& input) = 0;
    // commandBuffer: id<MTLCommandBuffer>; pass: MTLRenderPassDescriptor* for the drawable.
    virtual void render(void* commandBuffer, void* pass, u32 width, u32 height) = 0;
    // Text shown in the window title (e.g. stats); empty keeps the title.
    virtual const char* status() { return ""; }
    // Esc: true when the app used it (e.g. to leave play mode); otherwise the window closes.
    virtual bool escape() { return false; }
    // Polled every frame: while true the mouse is captured (the cursor hidden and held still,
    // Input::rawMouseX/Y report its movement). Released while the window hasn't the focus.
    virtual bool wantsMouseCapture() { return false; }
    // Every key press first (Esc included): true when the app took it, and then Input doesn't see
    // it (its release still clears Input's key).
    virtual bool keyPress(const KeyPress&) { return false; }
    // Polled every frame and after every key press: while true the platform's text input is on
    // and textInput gets what's typed.
    virtual bool wantsTextInput() { return false; }
    // Text typed (UTF-8): a key's character, or what a dead key or an input method composed
    virtual void textInput(const char* utf8) {}
    // What an input method is composing, not yet typed (UTF-8; empty when it's done)
    virtual void textComposition(const char* utf8) {}
};

void* createMetalDevice();  // id<MTLDevice>, retained for the process lifetime

// Runs until the window closes (or quit()).
int run(const char* title, u32 width, u32 height, void* device, AppHandler& handler);

// Ends run() after the frame it's called in, as closing the window does.
void quit();

// The live XInput pad's two motors (0x567910). Called from the engine's io::Interface output.
void rumble(i32 pad, u16 low, u16 high, u32 durationMs);

// The PC display interface's adapter modes and window reset, implemented by
// the live SDL window. Headless callers receive an empty mode list.
std::vector<std::pair<u32, u32>> displayModes();
void displayPresentationSet(u32 width, u32 height, bool fullscreen, bool vsync);

}  // namespace platform
