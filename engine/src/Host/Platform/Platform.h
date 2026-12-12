#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Abi/Input.h"
#include "Gear/Types.h"
#include "Render/GpuHandle.h"
#include "Render/PixelFormat.h"

// Platform (header): the list of what the host needs from an operating system, and the one header the rest of the host
// includes for it. Each OS folder (Platform/MacOS/ today; Windows and Linux later) implements these functions, and
// Platform/README.md says which file of the macOS folder implements which: the window and its frame loop
// (createGraphicsDevice, run, quit, rumble, displayModes, displayPresentationSet), the audio output (AudioOutput), the
// folder picker (chooseFolder), the fatal-error box (fatalBox), where the program and the user's files live (executableDir, resourcesDir,
// bundleParentDir, userDataDir, logDir), the frame pool (inFramePool) and the window's backing scale (windowBackingScale).
// The header is portable C++: no Cocoa, no Metal and no Vulkan type (a GPU object crosses it as a Render::GpuHandle: the
// device, the frame's command buffer and pass, the overlay's texture; the frame's target is a FrameTarget).
// Was: app.h (Input, AppHandler), audio.h (AudioOutput), folder_dialog.h (chooseFolder), bundle.h (executableDir,
// resourcesDir, bundleParentDir; Host::App before), frame_pool.h (inFramePool; Host::Render before).

namespace Host::Platform {

// Window + main loop. The implementation (Platform/MacOS/App.mm, with the keyboard and the gamepads of
// Platform/Sdl/) is SDL3's window, events and gamepads with a Metal layer from SDL's Metal view;
// everything above this layer is plain C++.

// XInput's number of user indices (pads): the four every Input carries and every pad reader fills.
constexpr i32 kXInputUserCount = 4;

// A pad as XInput reports it: XInputGetState's XINPUT_GAMEPAD, which ZOMBI.exe's pad device reads
// (0x5677A0) and turns into LyN's pad state (0x567340; docs/player.md, The pad). The platform
// fills it from SDL's gamepad API.
using XInputPad = io::XInputPad;

struct Input {
    static constexpr i32 kKeyCount = 128;           // the ASCII characters Input::keys is indexed by
    static constexpr i32 kVirtualKeyCount = 256;    // the Windows virtual keys (a byte) Input::vk is indexed by

    bool keys[kKeyCount] = {};  // indexed by lowercase ASCII ('w', 'a', ...); shift is separate
    bool shift = false;
    bool mouseDown = false;
    f32 mouseDX = 0;  // pixels moved since last frame while the button is held
    f32 mouseDY = 0;
    f32 scroll = 0;  // wheel delta since last frame

    // For the game, which reads keys by Windows virtual key (the platform maps its key codes;
    // left and right modifiers set both their own code and the generic one).
    bool vk[kVirtualKeyCount] = {};
    u32 mouseButtons = 0;  // bit 0 left, 1 right, 2 middle, 3 and 4 the side buttons

    // The mouse's movement since the last frame while it's captured (or dragged), unscaled by
    // the window (x right, y down, like the game's IO_MouseMove).
    f32 rawMouseX = 0;
    f32 rawMouseY = 0;

    // Window-relative pointer for the PC menu's io::Interface vt+0xB8.
    f32 pointerX = 0;
    f32 pointerY = 0;

    // The characters typed since the last frame (UTF-8, in the keyboard layout's own): SDL's text input, which is on
    // only while the handler wants it (AppHandler::wantsTextInput). `textGiven` says the platform supplies it this
    // frame; the game never reads either (it reads keys), the host's developer console does (Host/Console).
    std::string text;
    bool textGiven = false;

    // XInput's four user indices, read every frame by io::PadInterface.
    XInputPad pads[kXInputUserCount];
    bool windowActive = true;  // the game's key tests require the display to be the active window

    bool key(char c) const { return keys[u8(c) & (kKeyCount - 1)]; }
};

// The colour target of one frame, as the window (or an offscreen frame) hands it to the renderer: what the renderer records
// into and the platform then submits and presents. The handles are the backend's own (Render/GpuHandle.h): Metal's are an
// id<MTLCommandBuffer> and the MTLRenderPassDescriptor of the drawable, cleared to `clearColor`; a Vulkan backend's name its
// command buffer and the acquired swapchain image with its view (docs/after-finishing/vulkan-backend.md 3.9). Nothing in the
// exe: its device is Direct3D 9's one object, which draws into the back buffer it holds.
struct FrameTarget {
    Render::CommandBufferHandle commandBuffer;
    Render::RenderPassHandle pass;  // the colour attachment, `format`, no depth; the final image goes there
    Render::PixelFormat format = Render::PixelFormat::Bgra8Unorm;
    u32 width = 0;  // the target's size in pixels
    u32 height = 0;
    f32 clearColor[4] = {0, 0, 0, 1};  // what `pass` clears the target to (red, green, blue, alpha)
};

class AppHandler {
public:
    virtual ~AppHandler() = default;
    virtual void update(f32 dt, const Input& input) = 0;

    // The frame's drawing into the window's drawable.
    virtual void render(const FrameTarget& target) = 0;

    // Text shown in the window title (e.g. stats); empty keeps the title.
    virtual const char* status() { return ""; }

    // Esc: true when the app used it (e.g. to leave play mode); otherwise the window closes.
    virtual bool escape() { return false; }

    // True when the handler draws on its own thread (Host/Render/RenderThread, the exe's K3D_Render thread): the frame loop
    // then reads the input and calls update() and does not wait for a drawable nor call render(); the render thread calls
    // drawFrame() below. render() is the draw in line of the sync order, the host's default.
    virtual bool drawsOnThread() const { return false; }

    // Called once when the loop has ended and before the window goes: the handler stops its render thread
    virtual void stop() {}

    // Polled every frame: while true the platform delivers the characters typed (Input::text), for the host's own text
    // entry (the developer console); false otherwise, so a long press on a key never opens the OS's accent menu
    virtual bool wantsTextInput() { return false; }

    // Polled every frame: while true the mouse is captured (the cursor hidden and held still,
    // Input::rawMouseX/Y report its movement). Released while the window hasn't the focus.
    virtual bool wantsMouseCapture() { return false; }
};

// The GPU device of the backend this build draws through (Render/Backend.h), retained for the process lifetime: Metal's
// id<MTLDevice> on macOS. Empty when there is no such device.
Render::DeviceHandle createGraphicsDevice();

// Runs until the window closes (or quit()). The window opens at `width` by `height` points, or full screen (at the desktop's
// resolution: the size is the windowed mode's) when `fullscreen`, so the first frame is already full screen,
// and with the display's vertical sync on or off from the first frame (0x45B710).
int run(const char* title, u32 width, u32 height, bool fullscreen, bool vsync, Render::DeviceHandle device,
        AppHandler& handler);

// One frame of the window drawn from the calling thread, which may be the render thread (the one place the window's drawable
// is acquired, written and presented): waits for a drawable (the display's pacing: the layer's three), makes the pass
// (the drawable cleared to grey) and the command buffer as one FrameTarget, calls `encode(target)` and presents and commits it. It
// draws nothing, and returns false, when no drawable comes or its size is not `width` x `height`, the size the caller's
// frame was made for (surfaceSize() at its hand-over: a resize between them drops the frame). `outputRead`: the frame
// reads its drawable back after drawing it (the capture's copy, the TV view's image): the drawable is then readable;
// otherwise it is a render target only (the layer's framebufferOnly, which lets the system keep the drawable's compressed
// layout and put it on the screen without a conversion pass).
bool drawFrame(u32 width, u32 height, const std::function<void(const FrameTarget& target)>& encode,
               bool outputRead = false);

// The window's drawable size in pixels now (the layer's), 0 x 0 without a window
void surfaceSize(u32& width, u32& height);

// Ends run() after the frame it's called in, as closing the window does.
void quit();

// The live XInput pad's two motors (0x567910). Called from the engine's io::Interface output.
void rumble(i32 pad, u16 low, u16 high, u32 durationMs);

// The PC display interface's adapter modes and window reset, implemented by
// the live SDL window. Headless callers receive an empty mode list.
std::vector<std::pair<u32, u32>> displayModes();
void displayPresentationSet(u32 width, u32 height, bool fullscreen, bool vsync);

// Audio output. The macOS implementation (Platform/MacOS/Audio.cpp) is a CoreAudio output unit
// with a render callback; everything above this layer is plain C++.
class AudioOutput {
public:
    // Called on the audio thread: fill `frames` interleaved stereo float32 frames.
    using Render = std::function<void(f32* out, u32 frames)>;

    // Opens the default output device and starts pulling from `render` at `sampleRate`
    // (the system converts to the device's own rate). nullptr if there's no device.
    // On failure `failureCode`, when given, gets the exe's XAudio2 error code the failure plays the part of (6000 the
    // engine, 6001 the mastering voice, 6002 the device's details, 6017 no device: 0x5C1940), which the boot's audio box
    // shows (App/StartupError.h).
    static std::unique_ptr<AudioOutput> open(u32 sampleRate, Render render, i32* failureCode = nullptr);
    virtual ~AudioOutput() = default;
};

// A native folder picker, for the plain boot's first launch without a Data folder (App/DataFolder.h).
// Shows macOS's open panel for one folder, with `message` above its list, before the window
// opens (SDL's application is made first, so the window that follows belongs to the same one).
// The chosen folder, or empty when the user cancels.
std::string chooseFolder(const char* message);

// A message box with a title, a text and one button, shown until it is clicked: the counterpart of the exe's
// MessageBoxA(NULL, text, title, MB_ICONERROR) (0x45BED0, 0x45BCB6). The windowed game's start-up failures, uncaught
// exceptions and failed asserts show it (Gear/Logging/FatalBox.h: Host/App/Main.cpp hands this function to Gear). Callable
// before the window or SDL is up, and from the main thread only. Platform/Sdl/SdlFatalBox.cpp is SDL3's simple message box,
// which every OS SDL supports shares (macOS, Windows and Linux).
void fatalBox(const char* title, const char* text);

// The clipboard's text set (the co-op lobby's COPY ADDRESS): false when it could not be (no window). Platform/Sdl/SdlClipboard.cpp
// is SDL3's clipboard, which any OS SDL supports can reuse. Ours.
bool clipboardSet(const std::string& text);
// ... and its text read (a typed line's paste): empty when there is none or no window. Ours
std::string clipboardGet();

// Where ZOMBI.app keeps its parts (docs/engine.md, The ZOMBI app): the executable in
// Contents/MacOS, the shader libraries and the cloned game Data in Contents/Resources, the
// gamecode and FFmpeg libraries in Contents/Frameworks.
// The folder of the running executable: ZOMBI.app/Contents/MacOS.
std::filesystem::path executableDir();

// The bundle's Contents/Resources.
std::filesystem::path resourcesDir();

// The folder ZOMBI.app sits in.
std::filesystem::path bundleParentDir();

// The user's folder for the game's own files, one lookup for the OS: on macOS ~/Library/Application
// Support/zdecomp (the saves are in its saves/ folder, the config files in it). Empty when the
// user has no home. The environment's ZD_CONFIG_DIR and ZD_SAVE_DIR override it where the files are
// used (App/DataFolder.cpp; LyN/SaveGame).
std::filesystem::path userDataDir();

// The user's folder for log files, one lookup for the OS: on macOS ~/Library/Logs/ZOMBI (the place Console.app shows). Empty
// when the user has no home. The windowed game's log file is made in it (Gear/Logging/LogFile.h; Host/App/Main.cpp hands
// it to Gear::useWindowedLog); ZD_LOG_FILE names another file.
std::filesystem::path logDir();

// The window's pixels to a point of text: the backing scale of the live window (2 on a Retina screen), 1
// without one (an offscreen render).
f32 windowBackingScale();

// Runs `body` as the window's frame runs its update and its render: inside an autorelease pool
// (Platform/MacOS/App.mm, frame()). What Metal's calls make and drop (a load's texture descriptors) goes at the
// end of the body. The loop of ZOMBI's offscreen runs (--front-end-play, the benchmark, the regression renders)
// has no window around it, so it asks for the pool here.
void inFramePool(const std::function<void()>& body);

}  // namespace Host::Platform
