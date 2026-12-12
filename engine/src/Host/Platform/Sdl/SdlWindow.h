#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <utility>
#include <vector>

#include "Gear/Types.h"
#include "Platform/Platform.h"

// SdlWindow (header): the window and its frame loop on SDL3 alone, for every OS that has no window code of its own, which
// is Windows and Linux (macOS keeps Platform/MacOS/App.mm, whose loop it joins with the CAMetalLayer). The window, the
// events, the keyboard and the pads (Sdl/SdlInput), the mouse capture, the full-screen and the display modes are SDL3's
// and portable; what puts the picture in the window is not, so the loop asks a Presenter for it. The Presenter is the
// renderer backend's side of the window (Vulkan: the surface, the swapchain, the acquire and the present), registered
// once before Platform::run opens the window. With none registered the window still opens, reads its input and updates
// the handler every frame, and draws nothing: that is how the platform layer of a port is tried out before its renderer
// exists, and what a tester runs first (docs/after-finishing/windows-linux-port.md).
// Ours, not the original's. The loop is App.mm's `Loop` with the Metal calls taken out; its order of work, its input
// handling and its comments are the same, and what the Metal one does around the drawable (the wait for one, the pass
// cleared to grey, the command buffer, the present) is the Presenter's.
// Unverified: compiled for Windows (mingw-w64) and Linux (clang, Debian sysroot), never run.

namespace Host::Platform::Sdl {

class Presenter {
public:
    virtual ~Presenter() = default;

    // The graphics device the host's renderer is made over (what Platform::createGraphicsDevice returns: Metal's on macOS),
    // the DeviceHandle the renderer's constructor takes. Made once, before run(); empty when there is none.
    virtual Render::DeviceHandle createDevice() = 0;

    // The SDL window flags the backend needs beyond the portable ones (SDL_WINDOW_VULKAN for Vulkan: the window is made
    // with the flag, or SDL cannot make a surface over it)
    virtual SDL_WindowFlags windowFlags() const { return 0; }

    // The window exists: make the surface and the swapchain over it. `framebufferOnly`: the frames are drawn on the render
    // thread, which asks for a readable image when it reads one back (drawFrame's `outputRead`). False when it cannot
    // (the backend has logged why); run() then closes the window and returns 1.
    virtual bool attach(SDL_Window* window, bool vsync, bool framebufferOnly) = 0;

    // The loop has ended and the handler's render thread is stopped: wait for the GPU and let the swapchain and the
    // surface go, before the window does
    virtual void detach() = 0;

    // The display's vertical sync on or off from the next frame (the swapchain's present mode)
    virtual void resized(u32, u32) {}
    virtual void setVsync(bool vsync) = 0;

    // The swapchain's size in pixels now, 0 x 0 without one
    virtual void surfaceSize(u32& width, u32& height) = 0;

    // The in-line frame (the handler draws on the loop's thread): the first half waits for the next swapchain image, which
    // is the display's pacing, before the input is read; false when none came
    virtual bool acquire() = 0;

    // The second half, after the handler's update: makes the frame's FrameTarget (the command buffer and the acquired image's
    // pass as handles, its format, size and clear colour), calls handler.render(target), then submits and presents
    virtual void renderAndPresent(AppHandler& handler) = 0;

    // One frame drawn from any thread, the render thread's (Platform::drawFrame's contract)
    virtual bool drawFrame(u32 width, u32 height, const std::function<void(const FrameTarget& target)>& encode,
                           bool outputRead) = 0;
};

// The backend's presenter, registered before run(); nullptr (the default) is a window without a picture. Not owned.
void setPresenter(Presenter* presenter);
Presenter* presenter();

// The window and its loop. One at a time (the host opens one window).
class Window {
public:
    // Opens the window and runs the loop until it closes or quit(); 0 when the loop ran, 1 when SDL or the presenter
    // could not make the window
    static int run(const char* title, u32 width, u32 height, bool fullscreen, bool vsync, AppHandler& handler);

    // Ends the loop after the frame it is called in (an SDL quit event, as closing the window sends)
    static void quit();

    static void rumble(i32 pad, u16 low, u16 high, u32 durationMs);

    // The full-screen modes of the window's display, as sorted distinct (width, height) pairs; empty without a window
    static std::vector<std::pair<u32, u32>> displayModes();

    static void presentationSet(u32 width, u32 height, bool fullscreen, bool vsync);

    // The window's pixels per point: SDL's display scale of the live window, 1 without one
    static f32 backingScale();

    // The live window, null outside run()
    static SDL_Window* handle();
};

}  // namespace Host::Platform::Sdl
