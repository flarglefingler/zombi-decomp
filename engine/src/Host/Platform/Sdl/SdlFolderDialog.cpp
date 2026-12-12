// Platform's folder picker on SDL3 (Platform.h, chooseFolder), for Windows and Linux: SDL's native folder dialog (the
// shell's on Windows; the desktop portal over D-Bus, else zenity or kdialog, on Linux), for the plain boot's first launch
// without a Data folder (App/DataFolder.h). SDL's dialog is asynchronous and answers in a callback, from any thread; this
// function waits for it, pumping events so a dialog that needs the main thread's loop is served, and returns the chosen
// folder, or empty when the user cancels or no dialog could be shown.
// Ours, not the original's. Unverified: compiled for Windows (mingw-w64) and Linux (clang, Debian sysroot, no X11 or Wayland headers), never run.

#include <SDL3/SDL.h>

#include <atomic>

#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"

namespace Host::Platform {

namespace {

// How long the wait sleeps between event pumps (milliseconds)
constexpr u32 kPumpMilliseconds = 10;

struct Answer {
    std::atomic<bool> done{false};
    std::string folder;
};

// SDL's dialog callback: `list` is the chosen paths, null on an error, and a list holding only the terminator for none
void SDLCALL answered(void* userData, const char* const* list, int) {
    auto* answer = static_cast<Answer*>(userData);
    if (list && list[0]) answer->folder = list[0];
    answer->done.store(true, std::memory_order_release);
}

}  // namespace

std::string chooseFolder(const char* message) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        return "";
    }

    // SDL has no message line over its folder dialog; the text goes in the dialog's title where the system has one
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, message);
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);

    Answer answer;
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, &answered, &answer, props);
    SDL_DestroyProperties(props);

    while (!answer.done.load(std::memory_order_acquire)) {
        SDL_PumpEvents();
        SDL_Delay(kPumpMilliseconds);
    }

    return answer.folder;
}

}  // namespace Host::Platform
