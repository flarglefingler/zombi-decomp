// The live window (docs/engine.md, Build and run): SDL3's window, events and gamepads, with the
// frame drawn into the CAMetalLayer of SDL's Metal view. It stands in for the exe's window and
// input layer; the game reads what it gathers through the engine's IO (engine/base/io).

#include "platform/app.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

#include <algorithm>

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "core/log.h"
#include "core/perf.h"
#include "io/input.h"
#include "platform/sdl/gamepad.h"
#include "platform/sdl/keyboard.h"
#include "platform/sdl/mouse_diag.h"
#include "render/renderer.h"

namespace {

id<MTLDevice> gDevice;
bool gRunning = false;  // run() is in its loop (quit() ends it)
SDL_Window* gWindow = nullptr;
CAMetalLayer* gLayer = nullptr;

// The mouse's buttons in Input::mouseButtons (bit 0 left, 1 right, 2 middle, 3 and 4 the side
// buttons, as the engine's IO counts them)
u32 buttonBit(Uint8 button) {
    switch (button) {
        case SDL_BUTTON_LEFT: return 1;
        case SDL_BUTTON_RIGHT: return 2;
        case SDL_BUTTON_MIDDLE: return 4;
        case SDL_BUTTON_X1: return 8;
        case SDL_BUTTON_X2: return 16;
        default: return 0;
    }
}

// The drawable as MTKView made it before SDL: the renderer's colour format, readable (the capture
// key, P, copies it out), sRGB-tagged as MTKView's layer was, three drawables, vsync
CAMetalLayer* setUpLayer(SDL_MetalView view, id<MTLDevice> device) {
    CAMetalLayer* layer = (__bridge CAMetalLayer*)SDL_Metal_GetLayer(view);
    layer.device = device;
    layer.pixelFormat = MTLPixelFormat(render::Renderer::kColorFormat);
    layer.framebufferOnly = NO;
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    layer.colorspace = srgb;
    CGColorSpaceRelease(srgb);
    layer.maximumDrawableCount = 3;
    layer.displaySyncEnabled = YES;
    return layer;
}

// The window's frame loop: the events into Input and the handler, then a frame per display refresh
class Loop {
public:
    Loop(SDL_Window* window, CAMetalLayer* layer, id<MTLCommandQueue> queue, platform::AppHandler& handler)
        : window_(window), layer_(layer), queue_(queue), handler_(handler) {}

    void rumble(i32 pad, u16 low, u16 high, u32 durationMs) { pads_.rumble(pad, low, high, durationMs); }

    void run() {
        gRunning = true;
        while (gRunning) {
            core::perf::frameBegin();
            const auto frameStart = core::perf::Clock::now();
            { core::perf::Scope scope(core::perf::Events); pollEvents(); }
            if (!gRunning) break;
            // No frames while the window can't be seen (MTKView drew none either)
            if (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) {
                syncCapture();
                SDL_WaitEventTimeout(nullptr, 100);
                continue;
            }
            frame();
            core::perf::frameEnd(std::chrono::duration<double, std::milli>(core::perf::Clock::now() - frameStart).count());
        }
        gRunning = false;
        // The last frame done (and so presented) before its layer goes with the window (a present to
        // a layer that's gone crashes, under the Metal HUD at least)
        [lastFrame_ waitUntilCompleted];
        // Never leave the cursor hidden and detached
        if (captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        SDL_ShowCursor();
        if (typing_) SDL_StopTextInput(window_);
    }

private:
    void event(const SDL_Event& e) {
        platform::Input& in = input_;
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: gRunning = false; break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                syncCapture();  // the mouse released at once
                // A button held as the focus goes (Cmd-Tab, a click elsewhere) is let go somewhere else, so
                // its release never comes here: it would stay down, and the next real press (no edge) and
                // the GamePad applications' touch with it. The game pauses on a focus loss, which is
                // where the release is seen
                realButtons_ = 0;
                pressedSinceFrame_ = 0;
                in.mouseDown = false;
                break;
            case SDL_EVENT_KEY_DOWN: {
                // The handler first (the console's keys), then Esc, then the game's keys
                if (handler_.keyPress(platform::sdl::keyPress(e.key))) {
                    syncTextInput();
                    break;
                }
                if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                    if (!e.key.repeat && !handler_.escape()) gRunning = false;
                    break;
                }
                platform::sdl::setKey(in, e.key, true);
                syncTextInput();
                break;
            }
            case SDL_EVENT_KEY_UP: platform::sdl::setKey(in, e.key, false); break;
            case SDL_EVENT_TEXT_INPUT: handler_.textInput(e.text.text); break;
            case SDL_EVENT_TEXT_EDITING: handler_.textComposition(e.edit.text ? e.edit.text : ""); break;
            case SDL_EVENT_MOUSE_MOTION:
                // 0x10009A60 uses IO_MouseMove even while the PC menu owns the
                // cursor, so preserve motion without a held button too.
                in.rawMouseX += e.motion.xrel;
                in.rawMouseY += e.motion.yrel;
                if (e.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) {
                    in.mouseDX += e.motion.xrel;
                    in.mouseDY += e.motion.yrel;
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                // The buttons as the events left them; a frame's Input::mouseButtons is these, plus a
                // click that came and went between two frames (frame())
                if (e.button.down) {
                    realButtons_ |= buttonBit(e.button.button);
                    pressedSinceFrame_ |= buttonBit(e.button.button);
                } else {
                    realButtons_ &= ~buttonBit(e.button.button);
                }
                in.mouseDown = (realButtons_ & 3) != 0;
                buttonEvent_ = true;
                break;
            case SDL_EVENT_MOUSE_WHEEL: in.scroll += e.wheel.y; break;
            case SDL_EVENT_GAMEPAD_ADDED: pads_.added(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: pads_.removed(e.gdevice.which); break;
            default: break;
        }
    }

    void pollEvents() {
        SDL_Event e;
        while (gRunning && SDL_PollEvent(&e)) event(e);
    }

    void frame() {
        @autoreleasepool {
            // The display paces the frames (vsync): the drawable comes once one of the layer's three
            // is free, so the next frame is encoded while the GPU draws the last (MTKView's overlapped
            // too); the input is read after the wait, just before it's used
            id<CAMetalDrawable> drawable;
            { core::perf::Scope scope(core::perf::DrawableWait); drawable = [layer_ nextDrawable]; }
            { core::perf::Scope scope(core::perf::Events); pollEvents(); }
            if (!gRunning) return;
            { core::perf::Scope scope(core::perf::Input);
            syncCapture();
            syncTextInput();
            pads_.read(input_.pads);
            input_.windowActive = (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
            float px = 0, py = 0;
            SDL_GetMouseState(&px, &py);
            int ww = 0, wh = 0;
            SDL_GetWindowSize(window_, &ww, &wh);
            // The pointer is normalised to the 16:9 rectangle centred in the window, as the exe's is
            // (io::zd_PointerInWindow: 0x45EB30 with 0x45EE70's sizes, in the window's own units)
            io::zd_PointerInWindow(px, py, ww, wh, input_.pointerX, input_.pointerY);
            // A click that came and went between two frames (a long frame, a quick tap) is shown down for
            // one frame, as DirectInput's "pressed since the last poll" (0x45EF90, 0x45F040) reports it
            // to the exe; the frame-to-frame edges the game's IO takes would otherwise never see it
            input_.mouseButtons = realButtons_ | (pressedSinceFrame_ & ~realButtons_ & ~deliveredButtons_);
            if (platform::sdl::MouseDiag::enabled()) {  // ZD_MOUSE_LOG
                platform::sdl::MouseSample s;
                s.focus = input_.windowActive;
                s.captured = captured_;
                s.sdlRelative = SDL_GetWindowRelativeMouseMode(window_);
                s.wanted = handler_.wantsMouseCapture();
                s.buttons = input_.mouseButtons;
                s.pointerX = input_.pointerX;
                s.pointerY = input_.pointerY;
                s.rawX = input_.rawMouseX;
                s.rawY = input_.rawMouseY;
                s.seconds = double(SDL_GetTicksNS()) * 1e-9;
                diag_.frame(s, buttonEvent_);
                buttonEvent_ = false;
            }
            }
            // The frame time: since the last frame, 0 on the first (the app clamps and scales it)
            const Uint64 now = SDL_GetTicksNS();
            const f32 dt = last_ ? f32(double(now - last_) * 1e-9) : 0.0f;
            last_ = now;
            { core::perf::Scope scope(core::perf::Update); handler_.update(dt, input_); }
            deliveredButtons_ = input_.mouseButtons;
            pressedSinceFrame_ = 0;
            input_.mouseDX = input_.mouseDY = input_.scroll = 0;
            input_.rawMouseX = input_.rawMouseY = 0;
            if (!drawable) return;
            // The pass MTKView's currentRenderPassDescriptor gave: the drawable, cleared to grey
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = drawable.texture;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.10, 0.10, 1);
            id<MTLCommandBuffer> cb = [queue_ commandBuffer];
            { core::perf::Scope scope(core::perf::RenderEncode);
              handler_.render((__bridge void*)cb, (__bridge void*)pass, u32(drawable.texture.width), u32(drawable.texture.height)); }
            { core::perf::Scope scope(core::perf::PresentCommit);
            [cb presentDrawable:drawable];
            [cb commit];
            }
            lastFrame_ = cb;
        }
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
        if (mouseFocus) SDL_HideCursor();
        else SDL_ShowCursor();
        const bool want = handler_.wantsMouseCapture() && focus;
        // 0x10004500 centres the absolute pointer each held frame. Relative
        // mode alone lets SDL's absolute coordinates drift to an edge; those
        // coordinates become the DRC cursor when an interaction releases it.
        // Warp while relative mode is on (no synthetic look motion), including
        // the final held position before disabling it. SDL restores that
        // position on release (SDL_SetRelativeMouseMode).
        if (want && !captured_) SDL_SetWindowRelativeMouseMode(window_, true);
        if (focus && (want || captured_)) {
            int width = 0, height = 0;
            SDL_GetWindowSize(window_, &width, &height);
            SDL_WarpMouseInWindow(window_, float(width / 2), float(height / 2));
        }
        if (!want && captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        if (want != captured_) input_.rawMouseX = input_.rawMouseY = 0;
        captured_ = want;
    }

    // The text input (SDL's text events: dead keys, input methods) while the handler wants it
    void syncTextInput() {
        const bool want = handler_.wantsTextInput();
        if (want == typing_) return;
        if (want)
            SDL_StartTextInput(window_);
        else
            SDL_StopTextInput(window_);
        typing_ = want;
        if (!want) handler_.textComposition("");
    }

    SDL_Window* window_;
    CAMetalLayer* layer_;
    id<MTLCommandQueue> queue_;
    platform::AppHandler& handler_;
    platform::Input input_;
    platform::sdl::Gamepads pads_;
    id<MTLCommandBuffer> lastFrame_;
    bool captured_ = false, typing_ = false;
    u32 realButtons_ = 0, pressedSinceFrame_ = 0, deliveredButtons_ = 0;  // see the button events and frame()
    bool buttonEvent_ = false;  // a button press or release came since the last frame (ZD_MOUSE_LOG)
    platform::sdl::MouseDiag diag_;
    Uint64 last_ = 0;
};

Loop* gLiveLoop = nullptr;

}  // namespace

namespace platform {

std::vector<std::pair<u32, u32>> displayModes() {
    std::vector<std::pair<u32, u32>> out;
    if (!gWindow) return out;
    int count = 0;
    const SDL_DisplayMode* const* modes = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(gWindow), &count);
    for (int i = 0; modes && i < count; ++i)
        if (modes[i] && modes[i]->w > 0 && modes[i]->h > 0)
            out.emplace_back(u32(modes[i]->w), u32(modes[i]->h));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void displayPresentationSet(u32 width, u32 height, bool fullscreen, bool vsync) {
    if (!gWindow) return;
    if (gLayer) gLayer.displaySyncEnabled = vsync ? YES : NO;
    if (fullscreen) {
        SDL_SetWindowSize(gWindow, int(width), int(height));
        SDL_SetWindowFullscreen(gWindow, true);
    } else {
        SDL_SetWindowFullscreen(gWindow, false);
        SDL_SetWindowSize(gWindow, int(width), int(height));
    }
}

void* createMetalDevice() {
    gDevice = MTLCreateSystemDefaultDevice();
    return (__bridge void*)gDevice;
}

void quit() {
    if (!gRunning) return;
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

void rumble(i32 pad, u16 low, u16 high, u32 durationMs) {
    if (gLiveLoop) gLiveLoop->rumble(pad, low, high, durationMs);
}

int run(const char* title, u32 width, u32 height, void* device, AppHandler& handler) {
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
        id<MTLDevice> mtl = (__bridge id<MTLDevice>)device;
        CAMetalLayer* layer = setUpLayer(view, mtl);
        gWindow = window;
        gLayer = layer;
        if (core::perf::enabled()) {
            int pointsW = 0, pointsH = 0, pixelsW = 0, pixelsH = 0;
            SDL_GetWindowSize(window, &pointsW, &pointsH);
            SDL_GetWindowSizeInPixels(window, &pixelsW, &pixelsH);
            std::fprintf(stderr, "ZD_CPU_PROFILE window %dx%d points, %dx%d pixels, layer %.0fx%.0f, "
                         "drawables %lu, sync %d, transaction %d\n", pointsW, pointsH, pixelsW, pixelsH,
                         layer.drawableSize.width, layer.drawableSize.height,
                         static_cast<unsigned long>(layer.maximumDrawableCount), int(layer.displaySyncEnabled),
                         int(layer.presentsWithTransaction));
        }
        SDL_RaiseWindow(window);
        Loop loop(window, layer, [mtl newCommandQueue], handler);
        gLiveLoop = &loop;
        loop.run();
        gLiveLoop = nullptr;
        gWindow = nullptr;
        gLayer = nullptr;
    }  // (the gamepads closed before SDL goes)
    SDL_Metal_DestroyView(view);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

}  // namespace platform
