// SdlApp (source): Platform.h's window functions for the OSes that run the window on SDL3 alone (Windows and Linux, built
// with Platform/Windows.cmake and Linux.cmake): run, quit, rumble, displayModes, displayPresentationSet, the present
// (drawFrame and surfaceSize), the graphics device, the backing scale and the frame pool. All of them are one line each over
// Sdl::Window (the window and its loop) and the Presenter the renderer backend registered (Sdl::setPresenter).
// macOS has none of this: Platform/MacOS/App.mm is its window, joined with the Metal layer.
// Ours, not the original's. createMetalDevice keeps its name because Platform.h does (its seam rename to a graphics
// device is the Vulkan work's first step, vulkan-backend.md 3.9: the call below then follows it). Unverified: compiled
// for Windows (mingw-w64) and Linux (clang, Debian sysroot), never run.

#include "Platform/Platform.h"
#include "Platform/Sdl/SdlWindow.h"

namespace Host::Platform {

void* createMetalDevice() {
    Sdl::Presenter* presenter = Sdl::presenter();
    return presenter ? presenter->createDevice() : nullptr;
}

int run(const char* title, u32 width, u32 height, bool fullscreen, bool vsync, void* device, AppHandler& handler) {
    (void)device;  // (the presenter made the device itself: createDevice)
    return Sdl::Window::run(title, width, height, fullscreen, vsync, handler);
}

void quit() { Sdl::Window::quit(); }

void rumble(i32 pad, u16 low, u16 high, u32 durationMs) { Sdl::Window::rumble(pad, low, high, durationMs); }

std::vector<std::pair<u32, u32>> displayModes() { return Sdl::Window::displayModes(); }

void displayPresentationSet(u32 width, u32 height, bool fullscreen, bool vsync) {
    Sdl::Window::presentationSet(width, height, fullscreen, vsync);
}

bool drawFrame(u32 width, u32 height, const std::function<void(void* commandBuffer, void* pass)>& encode,
               bool outputRead) {
    Sdl::Presenter* presenter = Sdl::presenter();
    return presenter && presenter->drawFrame(width, height, encode, outputRead);
}

void surfaceSize(u32& width, u32& height) {
    Sdl::Presenter* presenter = Sdl::presenter();
    width = 0;
    height = 0;
    if (presenter) presenter->surfaceSize(width, height);
}

f32 windowBackingScale() { return Sdl::Window::backingScale(); }

// Only macOS has an autorelease pool to run a frame in: the body is called as it is
void inFramePool(const std::function<void()>& body) { body(); }

}  // namespace Host::Platform
