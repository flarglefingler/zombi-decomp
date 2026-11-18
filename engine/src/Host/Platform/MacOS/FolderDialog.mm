#include "Platform/FolderDialog.h"

#import <AppKit/AppKit.h>
#include <SDL3/SDL.h>

#include "Gear/Logging/Log.h"

namespace Host::Platform {

std::string chooseFolder(const char* message) {
    // SDL's NSApplication, as run()'s SDL_Init makes it (its menus and event handling): a plain
    // NSApplication made here first would stand in for it. run() initialises SDL again (counted)
    // and its SDL_Quit ends both.
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        LOG_ERROR("SDL: %s", SDL_GetError());
        return "";
    }

    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseDirectories = YES;
        panel.canChooseFiles = NO;
        panel.allowsMultipleSelection = NO;
        panel.canCreateDirectories = NO;
        panel.message = @(message);
        panel.prompt = @"Choose";

        [NSApp activate];
        if ([panel runModal] != NSModalResponseOK) return "";

        NSURL* folder = panel.URLs.firstObject;
        return folder ? std::string(folder.fileSystemRepresentation) : "";
    }
}

}  // namespace Host::Platform
