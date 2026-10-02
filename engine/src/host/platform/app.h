#pragma once

#include "core/types.h"

// Window + main loop. The macOS implementation (platform/macos/app.mm) uses AppKit and
// MetalKit; everything above this layer is plain C++.
namespace platform {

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
    u32 mouseButtons = 0;  // bit 0 left, 1 right, 2 middle
    // The mouse's movement since the last frame while it's captured (or dragged), unscaled by
    // the window (x right, y down, like the game's IO_MouseMove).
    f32 rawMouseX = 0, rawMouseY = 0;

    bool key(char c) const { return keys[u8(c) & 127]; }
};

// A key pressed (or repeating) as text, before it reaches Input: what a text field needs (the
// viewer's developer console, host/devconsole). vk: the Windows virtual key (Input::vk's index, 0
// for none); text: what it types with its modifiers (UTF-8, empty for keys that type nothing);
// plain: the key's character without them.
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
    // Input::rawMouseX/Y report its movement). Released while the window isn't key.
    virtual bool wantsMouseCapture() { return false; }
    // Every key press first (Esc included): true when the app took it, and then Input doesn't see
    // it (its release still clears Input's key).
    virtual bool keyPress(const KeyPress&) { return false; }
};

void* createMetalDevice();  // id<MTLDevice>, retained for the process lifetime

// Runs until the window closes.
int run(const char* title, u32 width, u32 height, void* device, AppHandler& handler);

}  // namespace platform
