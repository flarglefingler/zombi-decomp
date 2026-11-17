#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Abi/AiModel.h"
#include "BigFile/Archive.h"

// Manager (header): FIRe's manager and what it is made of, in the order of use: DpsRegistry (a movie's display
// objects by name), ManagerFile (the .fir the manager is read from, with parseManager), Manager (the movies and the
// players at run time, which the gamecode addresses by index) and Localizer (the FIR modifier's text localizer, which
// answers Localizer.getText).
// Was: DPSRegistry.h (DpsRegistry) / manager_file.h (ManagerFile) / manager.h (Manager) / localizer.h (Localizer).
// Specs: docs/formats/fire.md 2.3 (the manager file), 2.4 (the manager), 3 and 8.5 (the registry).

namespace LyN::FIRe {

class DisplayObject;

}  // namespace LyN::FIRe

namespace LyN::FIRe {

// FIRe's registry of display objects by their _fireDPSId (docs/formats/fire.md 3, 8.5): a movie
// instance's entries (its +0x10C count, +0x110 pairs of the name's hash and the entry, 0xAC3610).
// A script setting a clip's _fireDPSId (0xAFDFB0 case 0x18 -> 0xC3A150) finds or makes the
// name's entry and puts the clip in it (0xAC3470: the entry's previous object unlinked, the clip
// linked back to it); the interface's movie elements are entries found or made by name
// (vt+0x58 -> 0x628A90 -> 0x70D110 -> 0xAB3B00 -> 0xAC3610 with "create"), so the gamecode can
// make an element before the movie's script registers its clip. An element is valid while its
// entry holds a clip (0xAB41E0).
class DpsRegistry {
public:
    struct Entry {
        std::string name;
        DisplayObject* object = nullptr;  // +0x18
    };

    DpsRegistry() = default;
    ~DpsRegistry();
    DpsRegistry(const DpsRegistry&) = delete;
    DpsRegistry& operator=(const DpsRegistry&) = delete;

    // 0xAC3610: the name's entry; made when there's none and `create` (else null). [I] Entries
    // are found by the name itself where FIRe compares the name's hash (0xAB7530).
    Entry* entry(const std::string& name, bool create);

    // 0xC3A150 -> 0xAC3470: `object` registered under `name`
    void registerObject(const std::string& name, DisplayObject& object);

    // The object is gone (its destructor): out of its entry. [I] FIRe's unlink on destruction
    // isn't traced (the object's +0xA0 back link, 0xAD4E00).
    void forget(DisplayObject& object);

private:
    std::vector<std::unique_ptr<Entry>> entries_;  // stable: the movie elements point at them
};

}  // namespace LyN::FIRe

namespace LyN::Resource {
class Resource;
}

// FIRe's manager file (.fir, tag FIR, version 8; docs/formats/fire.md 2.3): the movies FIRe loads
// and its players, the running movie instances the gamecode addresses by index (the interface's
// player argument, 0x6E5580). One in the game, FireGlobalMng.fir (44D02AB8), a component of
// FireGlobalMng.obj in the kit world _kit_fixe; the manager at run time is FIRe/Manager.h. Reader:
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
        // [I] 0x137 and 1 in every player: a the player's flags (+0x18)
        u32 a = 0;
        u32 b = 0;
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
    MovieSlot* movieOf(const PlayerSlot& playerSlot) {
        return playerSlot.movie < movies_.size() ? &movies_[playerSlot.movie] : nullptr;
    }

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
        f32 x = 0;
        f32 y = 0;
        bool moved = false;
        bool pressed = false;
        bool released = false;
    };

    void feedPointer(const PointerInput& input);

    // 0x628A90: the element of that name, made in a free slot (or at the end) with its entry when
    // there's none (0x628CD0 finds an element by its entry's name); −1 without an instance
    i32 elementCreate(PlayerSlot& playerSlot, const std::string& name);

    // 0x628C00: the slot freed (the element's destructor's hide, 0x70D150 -> 0xAB4E80, is the
    // interface's: it has the runtime's property setter)
    bool elementRemove(PlayerSlot& playerSlot, i32 element);

    // The element's display object: null when it isn't valid (no entry, or no object in it,
    // 0xAB41E0)
    DisplayObject* elementObject(PlayerSlot& playerSlot, i32 element);

    // The movies' fscommand2 to the host (0x70F460): the player's index and the arguments after
    // the command [I: that every command reaches it]
    using FsCommandSink = std::function<void(u16 player, const std::vector<std::string>& args)>;
    void setFsCommandSink(FsCommandSink sink) { fsCommandSink_ = std::move(sink); }

    // Localizer.getText's texts for every player (FIRe/FIRePlayer.h)
    void setLocalizeHandler(std::function<std::optional<std::string>(const std::vector<std::string>&)> handler);

    // getTimer from the engine's clock (a repeatable run: the tools' offline renders and
    // the headless mode) instead of FIRe's wall clock (docs/deviations.md T33)
    void useEngineClock(bool enabled);

private:
    std::vector<MovieSlot> movies_;
    std::vector<PlayerSlot> players_;
    FsCommandSink fsCommandSink_;
};

}  // namespace LyN::FIRe

namespace LyN::AiNative {
class ClassRegistrator;
}

// The FIR modifier's text localizer (its +0x20, 0x710380 / 0x7103D0): what FIRe's Localizer.getText
// gets (fire::Manager::setLocalizeHandler). With the gamecode's FireLocalizer made on its AI
// modifier (+0x18), that instance's localizer answers (0x708280: its vt+0x3C, then vt+4, Abi/FIRe.h);
// else the exe looks the id's hash up in its own text lists (0x7101B0's other branch: [I] not
// mirrored, no text) and logs "%s NOT FOUND".
namespace LyN::FIRe {

class Localizer {
public:
    Localizer();
    ~Localizer();

    // 0x710380 -> 0x61DEC0 (at the FIR modifier's init, 0x71B250, its type 1): the class
    // "<AI_LibrariesList's first>::FireLocalizer" (0x61E310) made on an AI modifier (0x708130,
    // 0x7081F0) with its class's defaults. [I] The engine makes the FIRe manager by name at the
    // session's start (T35); this follows the gamecode's start. Logs and keeps none on failure.
    void create(const LyN::AiNative::ClassRegistrator& classes, const LyN::BigFile::Library& library);

    // 0x7103D0's lookup: the text of the reference (the first argument), none without one
    std::optional<std::string> localize(const std::vector<std::string>& args) const;

private:
    std::unique_ptr<ai::Model> model_;
};

}  // namespace LyN::FIRe
