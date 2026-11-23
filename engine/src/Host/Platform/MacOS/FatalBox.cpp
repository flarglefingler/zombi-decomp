// Platform's fatal-error box on macOS (Platform.h, fatalBox): SDL3's simple message box (an NSAlert with one button), the
// counterpart of the exe's MessageBoxA(NULL, text, title, MB_ICONERROR) (0x45BED0, 0x45BCB6). Blocks until the click.
// SDL lets it run before SDL_Init, so a boot failure that comes before the window opens can show it.

#include "Platform/Platform.h"

#include <SDL3/SDL.h>

namespace Host::Platform {

void fatalBox(const char* title, const char* text) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, nullptr);
}

}  // namespace Host::Platform
