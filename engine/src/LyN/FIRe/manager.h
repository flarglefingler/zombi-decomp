#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"
#include "FIRe/DPSRegistry.h"
#include "FIRe/manager_file.h"

namespace LyN::BigFile {
class Library;
}

// FIRe's manager at run time (the exe's 0x628000-0x62C000; 0x62A360 returns the one, made by
// 0x6298F0): the .fir's movies and its players, each a movie instance with its scripts that the
// gamecode addresses by index through the interface (FIRe/Interface.h), advanced and drawn over
// the frame after the post chain (0x4C1050: 0x62A9A0 then 0x62A6D0; docs/formats/fire.md 2.4,
// 8). One in the game, from FireGlobalMng.fir.
namespace LyN::FIRe {

class Movie;
class Player;

class Manager {
public:
    // A player of the .fir (the manager's +0x224 array).
    struct PlayerSlot {
        u16 index = 0;                   // +0x14: its index, which fscommand2's listeners get
        i16 display = -1;                // +0x16: the display it draws on (−1 any)
        u32 flags = 0;                   // +0x18
        u32 movie = 0;                   // its movie (+0x30): the manager's movie index
        std::unique_ptr<Player> player;  // +0x28: the movie's running instance

        // +0x54 / +0x58: the movie elements (0x10 bytes each, 0x70D110), each an entry of the
        // movie's registry (none for an empty name); a removed one leaves a free slot
        struct Element {
            bool used = false;
            std::string name;
            DpsRegistry::Entry* entry = nullptr;
        };

        std::vector<Element> elements;
    };

    // A movie of the .fir (the manager's +0x1E4 array): the .feu and its flags word (the movie's
    // +8): the file's, then bit 2 (4, it runs and draws; the interface's vt+0x30) and 8 (loaded)
    struct MovieSlot {
        u32 key = 0;
        u32 flags = 0;
        std::shared_ptr<const Movie> movie;
    };

    // The .fir's movies loaded and each player's instance made with its scripts, flags (the
    // .fir's word, 0x137), display (its screen) and index [I: the FIR modifier's load isn't
    // traced]; `language` picks the fonts (tag 251). Movies that fail are logged and their players
    // left without an instance. `engineClock`: the players' getTimer from the engine's clock from
    // their first frame, which the constructor runs (Player).
    Manager(const LyN::BigFile::Library& library, const ManagerFile& file, const std::string& language = "English",
            bool engineClock = false);
    ~Manager();
    Manager(const Manager&) = delete;
    Manager& operator=(const Manager&) = delete;

    size_t playerCount() const { return players_.size(); }
    PlayerSlot* player(u32 i) { return i < players_.size() ? &players_[i] : nullptr; }
    MovieSlot* movieOf(const PlayerSlot& p) { return p.movie < movies_.size() ? &movies_[p.movie] : nullptr; }

    // 0x62A9A0 -> 0x628990: each player with flag 0x10 whose movie's flags have 4 and 8 runs dt
    // (its flag 1, screen space, takes every update's dt)
    void advance(f32 dt);

    // 0x62A6D0 -> 0x628900: the players with flags 0x10, 0x100 and 1 whose movie's flag 4 is set,
    // whose instance is loaded and whose display is −1 or `display`, in order
    std::vector<Player*> drawn(i16 display);

    // FIRe's own mouse feed (0x70EB90, once a frame before the players advance; docs/formats/fire.md
    // 8.12): the IO's pointer (fractions of the 16:9 view), whether the mouse moved and whether the
    // left button went down or up this frame
    struct PointerInput {
        f32 x = 0, y = 0;
        bool moved = false, pressed = false, released = false;
    };

    void feedPointer(const PointerInput& in);

    // 0x628A90: the element of that name, made in a free slot (or at the end) with its entry when
    // there's none (0x628CD0 finds an element by its entry's name); −1 without an instance
    i32 elementCreate(PlayerSlot& p, const std::string& name);

    // 0x628C00: the slot freed (the element's destructor's hide, 0x70D150 -> 0xAB4E80, is the
    // interface's: it has the runtime's property setter)
    bool elementRemove(PlayerSlot& p, i32 element);

    // The element's display object: null when it isn't valid (no entry, or no object in it,
    // 0xAB41E0)
    DisplayObject* elementObject(PlayerSlot& p, i32 element);

    // The movies' fscommand2 to the host (0x70F460): the player's index and the arguments after
    // the command [I: that every command reaches it]
    using FsCommandSink = std::function<void(u16 player, const std::vector<std::string>& args)>;
    void setFsCommandSink(FsCommandSink sink) { fsCommandSink_ = std::move(sink); }

    // Localizer.getText's texts for every player (FIRe/FIRePlayer.h)
    void setLocalizeHandler(std::function<std::optional<std::string>(const std::vector<std::string>&)> h);

    // getTimer from the engine's clock (a repeatable run: the tools' offline renders and
    // the headless mode) instead of FIRe's wall clock (docs/deviations.md T33)
    void useEngineClock(bool on);

private:
    std::vector<MovieSlot> movies_;
    std::vector<PlayerSlot> players_;
    FsCommandSink fsCommandSink_;
};

}  // namespace LyN::FIRe
