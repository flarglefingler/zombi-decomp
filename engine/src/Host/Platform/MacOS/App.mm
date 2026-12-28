// The live window (docs/engine.md, Build and run): SDL3's window, events and gamepads, with the frame drawn into the
// CAMetalLayer of SDL's Metal view. It stands in for the exe's window and input layer; the game reads what it gathers
// through the engine's IO (LyN/Input).
// The file holds the macOS side of Platform.h's window functions (createGraphicsDevice, run, quit, rumble, displayModes,
// displayPresentationSet) and `Loop`, the window's frame loop: SDL's events into Input (the keys and the pads are in
// Platform/Sdl/SdlInput), the mouse capture, and a frame per display refresh (update, then the handler's encode into
// the drawable's command buffer, then present).
// Was: Platform/Sdl/app.mm.

#include "Platform/Platform.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"
#include "Input/Input.h"
#include "Platform/Sdl/SdlInput.h"
#ifdef ZD_VR
#include "Platform/MacOS/WindowQueue.h"
#endif
#include "Render/Metal/PixelFormatMetal.h"
#include "Render/Renderer.h"

namespace {

id<MTLDevice> gDevice;
bool gRunning = false;  // run() is in its loop (quit() ends it)
SDL_Window* gWindow = nullptr;
CAMetalLayer* gLayer = nullptr;
id<MTLCommandQueue> gQueue = nil;  // the window's command queue (drawFrame's)
std::mutex gLastFrameMutex;
id<MTLCommandBuffer> gLastFrame = nil;  // the last frame drawFrame committed

// The mouse's buttons in Input::mouseButtons (bit 0 left, 1 right, 2 middle, 3 and 4 the side
// buttons, as the engine's IO counts them)
constexpr u32 kMouseLeftBit = 1;
constexpr u32 kMouseRightBit = 2;
constexpr u32 kMouseMiddleBit = 4;
constexpr u32 kMouseSide1Bit = 8;
constexpr u32 kMouseSide2Bit = 16;
constexpr u32 kMouseLeftOrRightBits = kMouseLeftBit | kMouseRightBit;  // the buttons Input::mouseDown follows

// The layer MTKView made before SDL: three drawables
constexpr NSUInteger kLayerDrawableCount = 3;

// The pass MTKView's currentRenderPassDescriptor gave: the drawable cleared to this grey (alpha 1)
constexpr double kClearGrey = 0.10;

// The longest wait for an event while the window can't be seen (milliseconds)
constexpr i32 kHiddenWindowWaitMilliseconds = 100;

constexpr double kSecondsPerNanosecond = 1e-9;  // SDL's ticks (nanoseconds) to seconds

u32 buttonBit(Uint8 button) {
    switch (button) {
        case SDL_BUTTON_LEFT:
            return kMouseLeftBit;
        case SDL_BUTTON_RIGHT:
            return kMouseRightBit;
        case SDL_BUTTON_MIDDLE:
            return kMouseMiddleBit;
        case SDL_BUTTON_X1:
            return kMouseSide1Bit;
        case SDL_BUTTON_X2:
            return kMouseSide2Bit;
        default:
            return 0;
    }
}

// The frame's target as the renderer takes it: the command buffer and the pass over the drawable (cleared to kClearGrey)
Host::Platform::FrameTarget frameTargetOf(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* pass, u32 width,
                                          u32 height) {
    Host::Platform::FrameTarget target;
    target.commandBuffer = {(__bridge void*)commandBuffer};
    target.pass = {(__bridge void*)pass};
    target.format = Host::Render::Renderer::kColorFormat;
    target.width = width;
    target.height = height;
    target.clearColor[0] = target.clearColor[1] = target.clearColor[2] = float(kClearGrey);

    return target;
}

// The drawable as MTKView made it before SDL: the renderer's colour format, readable (the capture
// key, P, copies it out) unless the frame is drawn on the render thread, which asks for a readable drawable
// when it reads one (drawFrame's `outputRead`), sRGB-tagged as MTKView's layer was, three drawables, vsync
CAMetalLayer* setUpLayer(SDL_MetalView view, id<MTLDevice> device, bool vsync, bool framebufferOnly) {
    CAMetalLayer* layer = (__bridge CAMetalLayer*)SDL_Metal_GetLayer(view);
    layer.device = device;
    layer.pixelFormat = Host::Render::metalPixelFormat(Host::Render::Renderer::kColorFormat);
    layer.framebufferOnly = framebufferOnly ? YES : NO;

    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    layer.colorspace = srgb;
    CGColorSpaceRelease(srgb);

    layer.maximumDrawableCount = kLayerDrawableCount;
    layer.displaySyncEnabled = vsync ? YES : NO;

    return layer;
}

// What the window is in, for the log's lines (docs/engine.md, the window's start): "full screen WxH" or "windowed WxH" in points
const char* windowMode(SDL_Window* window) {
    static char text[48];
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    std::snprintf(text, sizeof(text), "%s %dx%d",
                  (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) ? "full screen" : "windowed", width, height);
    return text;
}

// The window's frame loop: the events into Input and the handler, then a frame per display refresh
class Loop {
public:
    Loop(SDL_Window* window, CAMetalLayer* layer, id<MTLCommandQueue> queue, Host::Platform::AppHandler& handler)
        : window_(window), layer_(layer), queue_(queue), handler_(handler) {}

    void rumble(i32 pad, u16 low, u16 high, u32 durationMs) { pads_.rumble(pad, low, high, durationMs); }

    void run() {
        gRunning = true;
        while (gRunning) {
            Gear::perf::frameBegin();
            const auto frameStart = Gear::perf::Clock::now();
            {
                Gear::perf::Scope scope(Gear::perf::kEvents);
                pollEvents();
            }

            if (!gRunning) break;

            // No frames while the window can't be seen (MTKView drew none either)
#ifdef ZD_VR
            if (!handler_.drawsWithoutWindow())
#endif
                if (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) {
                    syncCapture();
                    SDL_WaitEventTimeout(nullptr, kHiddenWindowWaitMilliseconds);
                    continue;
                }

            frame();
            Gear::perf::frameEnd(
                std::chrono::duration<double, std::milli>(Gear::perf::Clock::now() - frameStart).count());
        }

        gRunning = false;

        // The render thread's last frame is committed before the loop lets go (the handler stops it), then done (and so
        // presented) before its layer goes with the window (a present to a layer that's gone crashes, under the Metal HUD
        // at least)
        handler_.stop();
        [lastFrame_ waitUntilCompleted];
        {
            std::lock_guard<std::mutex> lock(gLastFrameMutex);
            [gLastFrame waitUntilCompleted];
            gLastFrame = nil;
        }

        // Never leave the cursor hidden and detached
        if (captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        SDL_ShowCursor();
    }

private:
    // One SDL event into Input, the handler or the pads
    void event(const SDL_Event& sdlEvent) {
        Host::Platform::Input& input = input_;
        switch (sdlEvent.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                gRunning = false;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                focusLost();
                break;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                LOG_INFO("window: %s (%s)",
                         sdlEvent.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN ? "entered full screen"
                                                                            : "left full screen",
                         windowMode(window_));
                break;
            case SDL_EVENT_KEY_DOWN: {
                // Esc first, then the game's keys
                if (sdlEvent.key.scancode == SDL_SCANCODE_ESCAPE) {
                    if (!sdlEvent.key.repeat && !handler_.escape()) gRunning = false;
                    break;
                }

                Host::Platform::Sdl::setKey(input, sdlEvent.key, true);
                break;
            }
            case SDL_EVENT_KEY_UP:
                Host::Platform::Sdl::setKey(input, sdlEvent.key, false);
                break;
            case SDL_EVENT_TEXT_INPUT:
                // (only while the handler asked for text: syncTextInput)
                input.text += sdlEvent.text.text;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                // 0x10009A60 uses IO_MouseMove even while the PC menu owns the
                // cursor, so preserve motion without a held button too.
                input.rawMouseX += sdlEvent.motion.xrel;
                input.rawMouseY += sdlEvent.motion.yrel;
                if (sdlEvent.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) {
                    input.mouseDX += sdlEvent.motion.xrel;
                    input.mouseDY += sdlEvent.motion.yrel;
                }

                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                // The buttons as the events left them; a frame's Input::mouseButtons is these, plus a
                // click that came and went between two frames (frame())
                if (sdlEvent.button.down) {
                    realButtons_ |= buttonBit(sdlEvent.button.button);
                    pressedSinceFrame_ |= buttonBit(sdlEvent.button.button);
                } else {
                    realButtons_ &= ~buttonBit(sdlEvent.button.button);
                }

                input.mouseDown = (realButtons_ & kMouseLeftOrRightBits) != 0;
                buttonEvent_ = true;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                input.scroll += sdlEvent.wheel.y;
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                pads_.added(sdlEvent.gdevice.which);
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                pads_.removed(sdlEvent.gdevice.which);
                break;
            default:
                break;
        }
    }

    // The window lost the keyboard focus
    void focusLost() {
        syncCapture();  // the mouse released at once

        // A button held as the focus goes (Cmd-Tab, a click elsewhere) is let go somewhere else, so
        // its release never comes here: it would stay down, and the next real press (no edge) and
        // the GamePad applications' touch with it. The game pauses on a focus loss, which is
        // where the release is seen
        realButtons_ = 0;
        pressedSinceFrame_ = 0;
        input_.mouseDown = false;
    }

    void pollEvents() {
        SDL_Event sdlEvent;
        while (gRunning && SDL_PollEvent(&sdlEvent)) event(sdlEvent);
    }

    // One frame: wait for the drawable, read the input, update the handler, encode its render and present.
    // Kept whole: cut into steps (the drawable wait, the input, the frame time, the pass) the compiler lays the
    // stack and the registers of run() out differently (2000 differing instructions).
    void frame() {
        @autoreleasepool {
            // The display paces the frames (vsync): the drawable comes once one of the layer's three
            // is free, so the next frame is encoded while the GPU draws the last (MTKView's overlapped
            // too); the input is read after the wait, just before it's used
            // (a handler that draws on a thread leaves the drawable to it: the thread's draw waits for it)
            const bool onThread = handler_.drawsOnThread();
            id<CAMetalDrawable> drawable = nil;
            if (!onThread) {
                Gear::perf::Scope scope(Gear::perf::kDrawableWait);
                drawable = [layer_ nextDrawable];
            }
            {
                Gear::perf::Scope scope(Gear::perf::kEvents);
                pollEvents();
            }

            if (!gRunning) return;

            {
                Gear::perf::Scope scope(Gear::perf::kInput);
                syncCapture();
                syncTextInput();
                pads_.read(input_.pads);
                input_.windowActive = (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;

                float mouseX = 0;
                float mouseY = 0;
                SDL_GetMouseState(&mouseX, &mouseY);
                int windowWidth = 0;
                int windowHeight = 0;
                SDL_GetWindowSize(window_, &windowWidth, &windowHeight);

                // The pointer is normalised to the 16:9 rectangle centred in the window, as the exe's is
                // (io::pointerInWindow: 0x45EB30 with 0x45EE70's sizes, in the window's own units)
                LyN::Input::pointerInWindow(mouseX, mouseY, windowWidth, windowHeight, input_.pointerX,
                                            input_.pointerY);

                // A click that came and went between two frames (a long frame, a quick tap) is shown down for
                // one frame, as DirectInput's "pressed since the last poll" (0x45EF90, 0x45F040) reports it
                // to the exe; the frame-to-frame edges the game's IO takes would otherwise never see it
                input_.mouseButtons = realButtons_ | (pressedSinceFrame_ & ~realButtons_ & ~deliveredButtons_);
                if (Host::Platform::Sdl::MouseDiag::enabled()) {  // ZD_MOUSE_LOG
                    Host::Platform::Sdl::MouseSample sample;
                    sample.focus = input_.windowActive;
                    sample.captured = captured_;
                    sample.sdlRelative = SDL_GetWindowRelativeMouseMode(window_);
                    sample.wanted = handler_.wantsMouseCapture();
                    sample.buttons = input_.mouseButtons;
                    sample.pointerX = input_.pointerX;
                    sample.pointerY = input_.pointerY;
                    sample.rawX = input_.rawMouseX;
                    sample.rawY = input_.rawMouseY;
                    sample.seconds = double(SDL_GetTicksNS()) * kSecondsPerNanosecond;
                    diag_.frame(sample, buttonEvent_);
                    buttonEvent_ = false;
                }
            }

            // The frame time: since the last frame, 0 on the first (the app clamps and scales it)
            const Uint64 now = SDL_GetTicksNS();
            const f32 dt = last_ ? f32(double(now - last_) * kSecondsPerNanosecond) : 0.0f;
            last_ = now;
            {
                Gear::perf::Scope scope(Gear::perf::kUpdate);
                handler_.update(dt, input_);
            }

            deliveredButtons_ = input_.mouseButtons;
            pressedSinceFrame_ = 0;
            input_.mouseDX = input_.mouseDY = input_.scroll = 0;
            input_.rawMouseX = input_.rawMouseY = 0;
            input_.text.clear();
            if (onThread || !drawable) return;

            // The pass MTKView's currentRenderPassDescriptor gave: the drawable, cleared to grey
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = drawable.texture;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(kClearGrey, kClearGrey, kClearGrey, 1);

            id<MTLCommandBuffer> commandBuffer = [queue_ commandBuffer];
            {
                Gear::perf::Scope scope(Gear::perf::kRenderEncode);
                handler_.render(
                    frameTargetOf(commandBuffer, pass, u32(drawable.texture.width), u32(drawable.texture.height)));
            }
            {
                Gear::perf::Scope scope(Gear::perf::kPresentCommit);
                [commandBuffer presentDrawable:drawable];
                [commandBuffer commit];
            }

            lastFrame_ = commandBuffer;
        }
    }

    // SDL's text input (the characters of the keyboard layout, for the developer console) on while the handler wants it:
    // off otherwise, so no key press is held back for an input method and a long press opens no accent menu
    void syncTextInput() {
        const bool want = handler_.wantsTextInput();
        if (want && !textInput_) SDL_StartTextInput(window_);
        if (!want && textInput_) SDL_StopTextInput(window_);
        textInput_ = want;
        input_.textGiven = want;
        if (!want) input_.text.clear();
    }

    // The capture: the cursor hidden and held still while the handler wants it and the window has
    // the keyboard's focus; Input::rawMouseX/Y then report the mouse's movement (SDL's relative
    // mode: the cursor parked in the window's centre, NSEvent's deltas as before SDL)
    void syncCapture() {
        const bool focus = (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;

        // LyN creates its window with no class cursor (0x45B590) and hides
        // the system pointer over HTCLIENT (WM_SETCURSOR, 0x45BDB0). The
        // game's own STR glyph supplies the menu/inventory pointer.
        const bool mouseFocus = (SDL_GetWindowFlags(window_) & SDL_WINDOW_MOUSE_FOCUS) != 0;
        if (mouseFocus)
            SDL_HideCursor();
        else
            SDL_ShowCursor();
        const bool want = handler_.wantsMouseCapture() && focus;

        // 0x10004500 centres the absolute pointer each held frame. Relative
        // mode alone lets SDL's absolute coordinates drift to an edge; those
        // coordinates become the DRC cursor when an interaction releases it.
        // Warp while relative mode is on (no synthetic look motion), including
        // the final held position before disabling it. SDL restores that
        // position on release (SDL_SetRelativeMouseMode).
        if (want && !captured_) SDL_SetWindowRelativeMouseMode(window_, true);
        if (focus && (want || captured_)) {
            int width = 0;
            int height = 0;
            SDL_GetWindowSize(window_, &width, &height);
            SDL_WarpMouseInWindow(window_, float(width / 2), float(height / 2));
        }

        if (!want && captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        if (want != captured_) input_.rawMouseX = input_.rawMouseY = 0;
        captured_ = want;
    }

    SDL_Window* window_;
    CAMetalLayer* layer_;
    id<MTLCommandQueue> queue_;
    Host::Platform::AppHandler& handler_;
    Host::Platform::Input input_;
    Host::Platform::Sdl::Gamepads pads_;
    id<MTLCommandBuffer> lastFrame_;
    bool captured_ = false;
    bool textInput_ = false;  // SDL's text input is on (syncTextInput)

    // The mouse buttons: as the events left them, the ones pressed since the last frame, and the ones the last
    // frame showed (see the button events and frame())
    u32 realButtons_ = 0;
    u32 pressedSinceFrame_ = 0;
    u32 deliveredButtons_ = 0;
    bool buttonEvent_ = false;  // a button press or release came since the last frame (ZD_MOUSE_LOG)
    Host::Platform::Sdl::MouseDiag diag_;
    Uint64 last_ = 0;  // the ticks of the last frame (nanoseconds), 0 before the first
};

Loop* gLiveLoop = nullptr;

}  // namespace

namespace Host::Platform {

std::vector<std::pair<u32, u32>> displayModes() {
    std::vector<std::pair<u32, u32>> out;
    if (!gWindow) return out;

    int count = 0;
    const SDL_DisplayMode* const* modes = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(gWindow), &count);
    for (int i = 0; modes && i < count; ++i)
        if (modes[i] && modes[i]->w > 0 && modes[i]->h > 0) out.emplace_back(u32(modes[i]->w), u32(modes[i]->h));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());

    return out;
}

void displayPresentationSet(u32 width, u32 height, bool fullscreen, bool vsync) {
    if (!gWindow) return;

    LOG_INFO("window: presentation %ux%u %s, vsync %s (was %s)", width, height, fullscreen ? "full screen" : "windowed",
             vsync ? "on" : "off", windowMode(gWindow));
    if (gLayer) gLayer.displaySyncEnabled = vsync ? YES : NO;
    if (fullscreen) {
        SDL_SetWindowSize(gWindow, int(width), int(height));
        SDL_SetWindowFullscreen(gWindow, true);
    } else {
        SDL_SetWindowFullscreen(gWindow, false);
        SDL_SetWindowSize(gWindow, int(width), int(height));
    }
}

bool drawFrame(u32 width, u32 height, const std::function<void(const FrameTarget& target)>& encode, bool outputRead) {
    if (!gLayer || !gQueue) return false;
    @autoreleasepool {
        // (the property is set only when it changes: the layer makes its drawables again for the new use)
        if (gLayer.framebufferOnly == outputRead) gLayer.framebufferOnly = outputRead ? NO : YES;
        id<CAMetalDrawable> drawable = [gLayer nextDrawable];
        if (!drawable || u32(drawable.texture.width) != width || u32(drawable.texture.height) != height) return false;

        // The pass MTKView's currentRenderPassDescriptor gave: the drawable, cleared to grey
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable.texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(kClearGrey, kClearGrey, kClearGrey, 1);

        id<MTLCommandBuffer> commandBuffer = [gQueue commandBuffer];
        encode(frameTargetOf(commandBuffer, pass, width, height));
        [commandBuffer presentDrawable:drawable];
        [commandBuffer commit];
        std::lock_guard<std::mutex> lock(gLastFrameMutex);
        gLastFrame = commandBuffer;
    }

    return true;
}

#ifdef ZD_VR
id<MTLCommandQueue> windowQueue() { return gQueue; }
#endif

void surfaceSize(u32& width, u32& height) {
    width = gLayer ? u32(gLayer.drawableSize.width) : 0;
    height = gLayer ? u32(gLayer.drawableSize.height) : 0;
}

Render::DeviceHandle createGraphicsDevice() {
    gDevice = MTLCreateSystemDefaultDevice();
    return {(__bridge void*)gDevice};
}

void quit() {
    if (!gRunning) return;

    SDL_Event quitEvent{};
    quitEvent.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quitEvent);
}

void rumble(i32 pad, u16 low, u16 high, u32 durationMs) {
    if (gLiveLoop) gLiveLoop->rumble(pad, low, high, durationMs);
}

int run(const char* title, u32 width, u32 height, bool fullscreen, bool vsync, Render::DeviceHandle device,
        AppHandler& handler) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        return 1;
    }

    // A window of that size in points, centred; its drawable in pixels (the backing scale: 2 on a
    // Retina screen)
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                          SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);

    // Full screen from the first frame, as the exe's window is when the saved profile says so (0x45B590, 0x45B710)
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
    SDL_Window* window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);

    SDL_MetalView view = window ? SDL_Metal_CreateView(window) : nullptr;
    if (!view) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    @autoreleasepool {
        id<MTLDevice> metalDevice = (__bridge id<MTLDevice>)device.native;
        CAMetalLayer* layer = setUpLayer(view, metalDevice, vsync, handler.drawsOnThread());
        gWindow = window;
        gLayer = layer;
        if (Gear::perf::enabled()) {
            int pointsW = 0;
            int pointsH = 0;
            int pixelsW = 0;
            int pixelsH = 0;
            SDL_GetWindowSize(window, &pointsW, &pointsH);
            SDL_GetWindowSizeInPixels(window, &pixelsW, &pixelsH);
            Gear::trace(Gear::Channel::Profile,
                        "ZD_CPU_PROFILE window %dx%d points, %dx%d pixels, layer %.0fx%.0f, "
                        "drawables %lu, sync %d, transaction %d\n",
                        pointsW, pointsH, pixelsW, pixelsH, layer.drawableSize.width, layer.drawableSize.height,
                        static_cast<unsigned long>(layer.maximumDrawableCount), int(layer.displaySyncEnabled),
                        int(layer.presentsWithTransaction));
        }

        LOG_INFO("window: opened %ux%u points, asked for %s (%s)", width, height,
                 fullscreen ? "full screen" : "windowed", windowMode(window));
        SDL_RaiseWindow(window);
        gQueue = [metalDevice newCommandQueue];
        Loop loop(window, layer, gQueue, handler);
        gLiveLoop = &loop;
        loop.run();
        gLiveLoop = nullptr;
        gWindow = nullptr;
        gLayer = nullptr;
        gQueue = nil;
    }  // (the gamepads closed before SDL goes)

    SDL_Metal_DestroyView(view);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}

}  // namespace Host::Platform
