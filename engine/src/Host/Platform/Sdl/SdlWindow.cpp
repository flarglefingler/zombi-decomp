// SdlWindow (source): the window and its frame loop on SDL3 alone (SdlWindow.h). It is Platform/MacOS/App.mm's `Loop` and
// run() with the Metal layer's work moved behind the Presenter: SDL's events into Input (the keys and the pads are in
// Platform/Sdl/SdlInput), the mouse capture, the text input, and a frame per display refresh (the presenter's wait for an
// image, the update, the presenter's render and present).
// Ours, not the original's. Unverified: compiled for Windows (mingw-w64) and Linux (clang, Debian sysroot, no X11 or Wayland headers), never run.

#include "Platform/Sdl/SdlWindow.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"
#include "Input/Input.h"
#include "Platform/Sdl/SdlInput.h"

namespace Host::Platform::Sdl {

namespace {

Presenter* gPresenter = nullptr;
bool gRunning = false;  // run() is in its loop (quit() ends it)
SDL_Window* gWindow = nullptr;

// The mouse's buttons in Input::mouseButtons (bit 0 left, 1 right, 2 middle, 3 and 4 the side
// buttons, as the engine's IO counts them)
constexpr u32 kMouseLeftBit = 1;
constexpr u32 kMouseRightBit = 2;
constexpr u32 kMouseMiddleBit = 4;
constexpr u32 kMouseSide1Bit = 8;
constexpr u32 kMouseSide2Bit = 16;
constexpr u32 kMouseLeftOrRightBits = kMouseLeftBit | kMouseRightBit;  // the buttons Input::mouseDown follows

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

// What the window is in, for the log's lines: "full screen WxH" or "windowed WxH" in points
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
    Loop(SDL_Window* window, Presenter* presenter, AppHandler& handler)
        : window_(window), presenter_(presenter), handler_(handler) {}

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

            // No frames while the window can't be seen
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

        // The render thread's last frame is submitted before the loop lets go (the handler stops it); the presenter then
        // waits for the GPU in detach(), before the window goes
        handler_.stop();

        // Never leave the cursor hidden and detached
        if (captured_) SDL_SetWindowRelativeMouseMode(window_, false);
        SDL_ShowCursor();
    }

private:
    // One SDL event into Input, the handler or the pads
    void event(const SDL_Event& sdlEvent) {
        Input& input = input_;
        switch (sdlEvent.type) {
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                if (presenter_) presenter_->resized(sdlEvent.window.data1, sdlEvent.window.data2);
                break;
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

                setKey(input, sdlEvent.key, true);
                break;
            }
            case SDL_EVENT_KEY_UP:
                setKey(input, sdlEvent.key, false);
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

        // A button held as the focus goes (Alt-Tab, a click elsewhere) is let go somewhere else, so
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

    // One frame: wait for the image, read the input, update the handler, render and present.
    void frame() {
        // The display paces the frames (vsync): the swapchain's image comes once one is free, so the next frame is encoded
        // while the GPU draws the last; the input is read after the wait, just before it's used (a handler that draws on a
        // thread leaves the image to it: the thread's draw waits for it)
        const bool onThread = handler_.drawsOnThread();
        bool acquired = false;
        if (!onThread && presenter_) {
            Gear::perf::Scope scope(Gear::perf::kDrawableWait);
            acquired = presenter_->acquire();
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
            LyN::Input::pointerInWindow(mouseX, mouseY, windowWidth, windowHeight, input_.pointerX, input_.pointerY);

            // A click that came and went between two frames (a long frame, a quick tap) is shown down for
            // one frame, as DirectInput's "pressed since the last poll" (0x45EF90, 0x45F040) reports it
            // to the exe; the frame-to-frame edges the game's IO takes would otherwise never see it
            input_.mouseButtons = realButtons_ | (pressedSinceFrame_ & ~realButtons_ & ~deliveredButtons_);
            if (MouseDiag::enabled()) {  // ZD_MOUSE_LOG
                MouseSample sample;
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
            const auto elapsed = SDL_GetTicksNS() - now;
            if (elapsed >= 250000000) LOG_INFO("slow window update: %.1f ms", double(elapsed) / 1e6);
        }

        deliveredButtons_ = input_.mouseButtons;
        pressedSinceFrame_ = 0;
        input_.mouseDX = input_.mouseDY = input_.scroll = 0;
        input_.rawMouseX = input_.rawMouseY = 0;
        input_.text.clear();
        if (onThread || !acquired) return;

        {
            Gear::perf::Scope scope(Gear::perf::kRenderEncode);
            presenter_->renderAndPresent(handler_);
        }
    }

    // SDL's text input (the characters of the keyboard layout, for the developer console) on while the handler wants it:
    // off otherwise, so no key press is held back for an input method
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
    // mode: the cursor parked in the window's centre)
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
    Presenter* presenter_;
    AppHandler& handler_;
    Input input_;
    Gamepads pads_;
    bool captured_ = false;
    bool textInput_ = false;  // SDL's text input is on (syncTextInput)

    // The mouse buttons: as the events left them, the ones pressed since the last frame, and the ones the last
    // frame showed (see the button events and frame())
    u32 realButtons_ = 0;
    u32 pressedSinceFrame_ = 0;
    u32 deliveredButtons_ = 0;
    bool buttonEvent_ = false;  // a button press or release came since the last frame (ZD_MOUSE_LOG)
    MouseDiag diag_;
    Uint64 last_ = 0;  // the ticks of the last frame (nanoseconds), 0 before the first
};

Loop* gLiveLoop = nullptr;

}  // namespace

void setPresenter(Presenter* presenter) { gPresenter = presenter; }

Presenter* presenter() { return gPresenter; }

SDL_Window* Window::handle() { return gWindow; }

int Window::run(const char* title, u32 width, u32 height, bool fullscreen, bool vsync, AppHandler& handler) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        return 1;
    }

    // A window of that size in points, centred; its drawable in pixels (the backing scale: 2 on a
    // Retina screen, the display's scale on Windows and Linux)
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
    const SDL_WindowFlags backendFlags = gPresenter ? gPresenter->windowFlags() : 0;
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                          backendFlags | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);

    // Full screen from the first frame, as the exe's window is when the saved profile says so (0x45B590, 0x45B710)
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
    SDL_Window* window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);

    if (!window) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
        return 1;
    }

    if (gPresenter && !gPresenter->attach(window, vsync, handler.drawsOnThread())) {
        LOG_ERROR("window: the renderer could not attach to the window");
        SDL_DestroyWindow(window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
        return 1;
    }

    gWindow = window;
    if (Gear::perf::enabled()) {
        int pointsW = 0;
        int pointsH = 0;
        int pixelsW = 0;
        int pixelsH = 0;
        SDL_GetWindowSize(window, &pointsW, &pointsH);
        SDL_GetWindowSizeInPixels(window, &pixelsW, &pixelsH);
        Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE window %dx%d points, %dx%d pixels, sync %d\n", pointsW,
                    pointsH, pixelsW, pixelsH, int(vsync));
    }

    LOG_INFO("window: opened %ux%u points, asked for %s (%s)", width, height, fullscreen ? "full screen" : "windowed",
             windowMode(window));
    SDL_RaiseWindow(window);
    {
        Loop loop(window, gPresenter, handler);
        gLiveLoop = &loop;
        loop.run();
        gLiveLoop = nullptr;
    }  // (the gamepads closed before SDL goes)

    if (gPresenter) gPresenter->detach();
    gWindow = nullptr;
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);

    return 0;
}

void Window::quit() {
    if (!gRunning) return;

    SDL_Event quitEvent{};
    quitEvent.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quitEvent);
}

void Window::rumble(i32 pad, u16 low, u16 high, u32 durationMs) {
    if (gLiveLoop) gLiveLoop->rumble(pad, low, high, durationMs);
}

std::vector<std::pair<u32, u32>> Window::displayModes() {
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

void Window::presentationSet(u32 width, u32 height, bool fullscreen, bool vsync) {
    if (!gWindow) return;

    LOG_INFO("window: presentation %ux%u %s, vsync %s (was %s)", width, height, fullscreen ? "full screen" : "windowed",
             vsync ? "on" : "off", windowMode(gWindow));
    if (gPresenter) gPresenter->setVsync(vsync);
    if (fullscreen) {
        SDL_SetWindowSize(gWindow, int(width), int(height));
        SDL_SetWindowFullscreen(gWindow, true);
    } else {
        SDL_SetWindowFullscreen(gWindow, false);
        SDL_SetWindowSize(gWindow, int(width), int(height));
    }
}

f32 Window::backingScale() {
    if (!gWindow) return 1.0f;

    const float scale = SDL_GetWindowDisplayScale(gWindow);
    return scale > 0 ? f32(scale) : 1.0f;
}

}  // namespace Host::Platform::Sdl
