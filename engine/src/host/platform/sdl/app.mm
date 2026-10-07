// The live window (docs/engine.md, Build and run): SDL3's window, events and gamepads, with the
// frame drawn into the CAMetalLayer of SDL's Metal view. It stands in for the exe's window and
// input layer; the game reads what it gathers through the engine's IO (engine/base/io).

#include "platform/app.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "core/log.h"
#include "platform/sdl/gamepad.h"
#include "platform/sdl/keyboard.h"
#include "render/renderer.h"

namespace {

id<MTLDevice> gDevice;
bool gRunning = false;  // run() is in its loop (quit() ends it)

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
        : window_(window), layer_(layer), queue_(queue), handler_(handler), presented_(dispatch_semaphore_create(0)) {}

    void run() {
        gRunning = true;
        while (gRunning) {
            // The frames are paced by the display: the next starts once the last is on screen (as
            // MTKView's display link drew them), so the input is read right after a refresh
            if (inFlight_) dispatch_semaphore_wait(presented_, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC));
            inFlight_ = false;
            SDL_Event e;
            while (gRunning && SDL_PollEvent(&e)) event(e);
            if (!gRunning) break;
            // No frames while the window can't be seen (MTKView drew none either)
            if (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) {
                syncCapture();
                SDL_WaitEventTimeout(nullptr, 100);
                continue;
            }
            frame();
        }
        gRunning = false;
        // The last frame done and presented before its layer goes with the window (a present to a
        // layer that's gone crashes, under the Metal HUD at least)
        [lastFrame_ waitUntilCompleted];
        if (inFlight_) dispatch_semaphore_wait(presented_, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC));
        // Never leave the cursor hidden and detached
        if (captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        if (typing_) SDL_StopTextInput(window_);
    }

private:
    void event(const SDL_Event& e) {
        platform::Input& in = input_;
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: gRunning = false; break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: syncCapture(); break;  // the mouse released at once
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
                // Captured, every move; otherwise the drags (a held left or right button turns the
                // free camera)
                if (captured_ || e.motion.state) {
                    in.rawMouseX += e.motion.xrel;
                    in.rawMouseY += e.motion.yrel;
                }
                if (e.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) {
                    in.mouseDX += e.motion.xrel;
                    in.mouseDY += e.motion.yrel;
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (e.button.down)
                    in.mouseButtons |= buttonBit(e.button.button);
                else
                    in.mouseButtons &= ~buttonBit(e.button.button);
                in.mouseDown = (in.mouseButtons & 3) != 0;
                break;
            case SDL_EVENT_MOUSE_WHEEL: in.scroll += e.wheel.y; break;
            case SDL_EVENT_GAMEPAD_ADDED: pads_.added(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: pads_.removed(e.gdevice.which); break;
            default: break;
        }
    }

    void frame() {
        syncCapture();
        syncTextInput();
        pads_.read(input_.pads);
        // The frame time: since the last frame, 0 on the first (the app clamps and scales it)
        const Uint64 now = SDL_GetTicksNS();
        const f32 dt = last_ ? f32(double(now - last_) * 1e-9) : 0.0f;
        last_ = now;
        handler_.update(dt, input_);
        input_.mouseDX = input_.mouseDY = input_.scroll = 0;
        input_.rawMouseX = input_.rawMouseY = 0;

        @autoreleasepool {
            id<CAMetalDrawable> drawable = [layer_ nextDrawable];
            if (drawable) {
                // The pass MTKView's currentRenderPassDescriptor gave: the drawable, cleared to grey
                MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
                pass.colorAttachments[0].texture = drawable.texture;
                pass.colorAttachments[0].loadAction = MTLLoadActionClear;
                pass.colorAttachments[0].storeAction = MTLStoreActionStore;
                pass.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.10, 0.10, 1);
                id<MTLCommandBuffer> cb = [queue_ commandBuffer];
                handler_.render((__bridge void*)cb, (__bridge void*)pass, u32(drawable.texture.width),
                                u32(drawable.texture.height));
                dispatch_semaphore_t presented = presented_;
                [drawable addPresentedHandler:^(id<MTLDrawable>) { dispatch_semaphore_signal(presented); }];
                [cb presentDrawable:drawable];
                [cb commit];
                lastFrame_ = cb;
                inFlight_ = true;
            }
        }
    }

    // The capture: the cursor hidden and held still while the handler wants it and the window has
    // the keyboard's focus; Input::rawMouseX/Y then report the mouse's movement (SDL's relative
    // mode: the cursor parked in the window's centre, NSEvent's deltas as before SDL)
    void syncCapture() {
        const bool focus = (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
        const bool want = handler_.wantsMouseCapture() && focus;
        if (want == captured_) return;
        SDL_SetWindowRelativeMouseMode(window_, want);
        captured_ = want;
        input_.rawMouseX = input_.rawMouseY = 0;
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
    dispatch_semaphore_t presented_;
    id<MTLCommandBuffer> lastFrame_;
    bool inFlight_ = false;  // a frame waits to be presented
    bool captured_ = false, typing_ = false;
    Uint64 last_ = 0;
};

}  // namespace

namespace platform {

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
        SDL_RaiseWindow(window);
        Loop loop(window, layer, [mtl newCommandQueue], handler);
        loop.run();
    }  // (the gamepads closed before SDL goes)
    SDL_Metal_DestroyView(view);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

}  // namespace platform
