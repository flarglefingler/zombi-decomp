// Platform's clipboard on macOS (Platform.h, clipboardSet): SDL3's clipboard text (the general pasteboard), which any OS
// SDL supports can reuse. It needs SDL's video, so a run without a window (the headless mode) copies nothing. Ours: the
// co-op lobby's COPY ADDRESS (docs/after-finishing/coop.md 12.25).

#include "Platform/Platform.h"

#include <SDL3/SDL.h>

namespace Host::Platform {

bool clipboardSet(const std::string& text) {
    return SDL_WasInit(SDL_INIT_VIDEO) != 0 && SDL_SetClipboardText(text.c_str());
}

std::string clipboardGet() {
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) return {};
    char* text = SDL_GetClipboardText();  // ("" when there is none; freed by the caller)
    std::string out = text ? text : "";
    SDL_free(text);
    return out;
}

}  // namespace Host::Platform
