#pragma once

#include <string>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Resource {
class Resource;
}

// FIRe's manager file (.fir, tag FIR, version 8; docs/formats/fire.md 2.3): the movies FIRe loads
// and its players, the running movie instances the gamecode addresses by index (the interface's
// player argument, 0x6E5580). One in the game, FireGlobalMng.fir (44D02AB8), a component of
// FireGlobalMng.obj in the kit world _kit_fixe; the manager at run time is FIRe/manager.h. Reader:
// tools/zombi/fir.py.
namespace LyN::FIRe {

struct ManagerFile {
    struct MovieEntry {
        u32 key = 0;    // the .feu
        u32 flags = 0;  // [I] 0x20: a value follows (HUD_MENU 8, HUD_VIDEO 256)
        u32 value = 0;
    };

    struct PlayerEntry {
        std::string name;
        u32 a = 0, b = 0;  // [I] 0x137 and 1 in every player: a the player's flags (+0x18)
        u32 movieKey = 0;

        // [I] the display it draws on (the player's +0x16, 0x628900; the DLL's vt+0x4C sets it): 0
        // the TV, 2 the GamePad, 1 HUD_MENU_COMMANDER
        u16 screen = 0;
    };

    std::vector<MovieEntry> movies;
    std::vector<PlayerEntry> players;
};

// [I] The layout is read off the data (the loader isn't traced): the modifier header (18 bytes),
// u8 1, u32 movie count, u32 0, u32 player count, the movies, the players, u32 0. Throws
// core::LoadError.
ManagerFile parseManager(const LyN::Resource::Resource& resource);

}  // namespace LyN::FIRe
