#include "FIRe/Manager.h"

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "FIRe/Movie.h"
#include "FIRe/FIRePlayer.h"
#include "Resource/ResourceContainer.h"
#include "Abi/FIRe.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/config.h"
#include "AiNative/reflection_files.h"
#include "FIRe/DisplayList/DisplayObject.h"

// Manager (source): FIRe's manager at run time (Manager: loads the .fir's movies, makes each player's instance,
// advances and draws them, makes the interface's movie elements), the .fir reader (parseManager), the FIR modifier's
// text localizer (Localizer) and the registry of a movie's display objects by name (DpsRegistry).
// Was: manager.cpp (Manager) / manager_file.cpp (parseManager) / localizer.cpp (Localizer) / DPSRegistry.cpp
// (DpsRegistry); the parts keep that order.
// Specs: docs/formats/fire.md 2.3 (the manager file), 2.4 (the manager), 3 and 8.5 (the registry).

namespace LyN::FIRe {

namespace {

// The movies' flags word: 4 the movie runs and draws (the interface's vt+0x30), 8 [I] loaded
constexpr u32 kMovieRuns = 4;
constexpr u32 kMovieLoaded = 8;

// Both flags a movie that runs has
constexpr u32 kMovieReady = kMovieRuns | kMovieLoaded;

// The players' flags (+0x18): 1 screen space, 0x10 active, 0x100 drawn
constexpr u32 kScreenSpace = 1;
constexpr u32 kActive = 0x10;
constexpr u32 kDrawn = 0x100;

// The codes of the warnings the manager logs
constexpr int kLogLocalizerFailed = 9005;
constexpr int kLogMovieFailed = 9006;

// The manager file's modifier header starts with this word and 14 more bytes follow it (18 bytes in all)
constexpr u32 kModifierHeaderMagic = 0xC0DEC0DE;
constexpr size_t kModifierHeaderRestBytes = 14;

// A movie entry's flag: a value follows the flags [I] (HUD_MENU 8, HUD_VIDEO 256)
constexpr u32 kMovieEntryHasValue = 0x20;

}  // namespace

Manager::Manager(const LyN::BigFile::Library& library, const ManagerFile& file, const std::string& language,
                 bool engineClock) {
    for (const ManagerFile::MovieEntry& movieEntry : file.movies) {
        MovieSlot slot;
        slot.key = movieEntry.key;
        slot.flags = movieEntry.flags;
        try {
            auto bytes = library.read(movieEntry.key);
            if (!bytes) throw Gear::LoadError("not in the archives");
            slot.movie = Movie::fromResource(LyN::Resource::Resource(std::move(*bytes)));
            slot.flags |= kMovieLoaded;
        } catch (const std::exception& ex) {
            Gear::logCoded("FIRe", Gear::Severity::Warning, kLogMovieFailed, "movie $k%08X (%s): %s", movieEntry.key,
                           library.nameOf(movieEntry.key).c_str(), ex.what());
        }

        movies_.push_back(std::move(slot));
    }

    players_.resize(file.players.size());
    for (size_t i = 0; i < file.players.size(); i++) {
        const ManagerFile::PlayerEntry& playerEntry = file.players[i];
        PlayerSlot& playerSlot = players_[i];
        playerSlot.index = u16(i);
        playerSlot.flags = playerEntry.a;
        playerSlot.display = i16(playerEntry.screen);

        // 0x62B900: the movie's index from its key
        for (size_t movieIndex = 0; movieIndex < movies_.size(); movieIndex++)
            if (movies_[movieIndex].key == playerEntry.movieKey) playerSlot.movie = u32(movieIndex);
        const MovieSlot& movieSlot = movies_[playerSlot.movie];
        if (!movieSlot.movie || movieSlot.key != playerEntry.movieKey) continue;
        const u16 index = playerSlot.index;
        playerSlot.player = std::make_unique<Player>(movieSlot.movie, library, language, true,
                                                     std::function<void(ActionScript::Runtime&)>{}, engineClock);
        playerSlot.player->setFlags(playerEntry.a);
        playerSlot.player->setFsCommand2Handler(
            [this, index](const std::string&, const std::vector<std::string>& args) {
                if (fsCommandSink_) fsCommandSink_(index, args);
            });
    }
}

Manager::~Manager() = default;

void Manager::advance(f32 dt) {
    // 0x62A9A0 (unless the manager's +0x1B0 is set [I: never here])
    for (PlayerSlot& playerSlot : players_) {
        const MovieSlot* movieSlot = movieOf(playerSlot);
        if (!playerSlot.player || !(playerSlot.flags & kActive) || !movieSlot ||
            (movieSlot->flags & kMovieReady) != kMovieReady)
            continue;

        // 0x628990: a screen-space player takes the dt of every update ([I] a world one, which
        // sums it until its viewport's turn, isn't in the .fir)
        playerSlot.player->advance(dt);
    }
}

// 0x70EB90, for each player whose flags have bit 0 (screen space): the cursor's client pixels times the
// movie's pointer area over the viewport (x = trunc(client x * area width / view width), so a cursor
// in the 16:9 view is its fraction of the area; the exe never takes the bars' offset off, which a
// letterboxed window would show [I: not mirrored, the IO gives the pointer in the view's fractions]);
// strictly inside the area (not its first row or column) a move is posted when the mouse moved, then a
// press (0x45EF90) or else a release (0x45F040) of the left button. Mouse event kinds 0xABF450.
void Manager::feedPointer(const PointerInput& input) {
    for (PlayerSlot& playerSlot : players_) {
        if (!playerSlot.player || !(playerSlot.flags & kScreenSpace)) continue;

        i32 areaWidth = 0;
        i32 areaHeight = 0;
        playerSlot.player->pointerArea(areaWidth, areaHeight);
        const i32 x = i32(input.x * f32(areaWidth));
        const i32 y = i32(input.y * f32(areaHeight));
        if (!(x < areaWidth && y < areaHeight && x > 0 && y > 0)) continue;

        if (input.moved) playerSlot.player->pointerEvent(Player::PointerEvent::Move, x, y);
        if (input.pressed)
            playerSlot.player->pointerEvent(Player::PointerEvent::Press, x, y);
        else if (input.released)
            playerSlot.player->pointerEvent(Player::PointerEvent::Release, x, y);
    }
}

std::vector<Player*> Manager::drawn(i16 display) {
    std::vector<Player*> out;
    for (PlayerSlot& playerSlot : players_) {
        const MovieSlot* movieSlot = movieOf(playerSlot);
        if (!(playerSlot.flags & kActive) || !(playerSlot.flags & kDrawn) || !movieSlot ||
            !(movieSlot->flags & kMovieRuns) || !(playerSlot.flags & kScreenSpace))
            continue;

        // 0x628900: the instance loaded, and the display's (0x480620: the render view's +0xC)
        if (!playerSlot.player) continue;
        if (playerSlot.display != -1 && playerSlot.display != display) continue;
        out.push_back(playerSlot.player.get());
    }

    return out;
}

i32 Manager::elementCreate(PlayerSlot& playerSlot, const std::string& name) {
    if (!playerSlot.player) return -1;

    // 0x628CD0: an element of that name already
    for (size_t i = 0; i < playerSlot.elements.size(); i++)
        if (playerSlot.elements[i].used && playerSlot.elements[i].name == name) return i32(i);

    // 0x70D110 -> 0xAB3B00: its entry (none for an empty name)
    PlayerSlot::Element element;
    element.used = true;
    element.name = name;
    element.entry = name.empty() ? nullptr : playerSlot.player->dps().entry(name, true);

    // 0x628DD0: a free slot, else a new one
    for (size_t i = 0; i < playerSlot.elements.size(); i++)
        if (!playerSlot.elements[i].used) {
            playerSlot.elements[i] = std::move(element);
            return i32(i);
        }
    playerSlot.elements.push_back(std::move(element));

    return i32(playerSlot.elements.size() - 1);
}

bool Manager::elementRemove(PlayerSlot& playerSlot, i32 element) {
    if (element < 0 || size_t(element) >= playerSlot.elements.size() || !playerSlot.elements[size_t(element)].used)
        return false;
    playerSlot.elements[size_t(element)] = PlayerSlot::Element{};
    return true;
}

DisplayObject* Manager::elementObject(PlayerSlot& playerSlot, i32 element) {
    if (!playerSlot.player || element < 0 || size_t(element) >= playerSlot.elements.size()) return nullptr;
    const PlayerSlot::Element& slotElement = playerSlot.elements[size_t(element)];
    return slotElement.used && slotElement.entry ? slotElement.entry->object : nullptr;
}

void Manager::setLocalizeHandler(std::function<std::optional<std::string>(const std::vector<std::string>&)> handler) {
    for (PlayerSlot& playerSlot : players_)
        if (playerSlot.player) playerSlot.player->setLocalizeHandler(handler);
}

void Manager::useEngineClock(bool enabled) {
    for (PlayerSlot& playerSlot : players_)
        if (playerSlot.player) playerSlot.player->useEngineClock(enabled);
}

ManagerFile parseManager(const LyN::Resource::Resource& resource) {
    resource.expectTag("FIR");
    const auto data = resource.data();
    LyN::Resource::Reader reader(data);
    if (reader.readU32() != kModifierHeaderMagic) throw Gear::LoadError(".fir: no modifier header");
    reader.skip(kModifierHeaderRestBytes);
    reader.readU8();  // 1
    const u32 movieCount = reader.readU32();
    reader.readU32();  // 0
    const u32 playerCount = reader.readU32();
    ManagerFile file;
    for (u32 i = 0; i < movieCount; i++) {
        ManagerFile::MovieEntry movieEntry;
        const size_t keyOffset = reader.pos();
        movieEntry.key = resource.keyAt(keyOffset, reader.readU32());
        movieEntry.flags = reader.readU32();
        if (movieEntry.flags & kMovieEntryHasValue) movieEntry.value = reader.readU32();
        file.movies.push_back(movieEntry);
    }

    for (u32 i = 0; i < playerCount; i++) {
        ManagerFile::PlayerEntry playerEntry;
        playerEntry.name = reader.readString();
        playerEntry.a = reader.readU32();
        playerEntry.b = reader.readU32();
        const size_t keyOffset = reader.pos();
        playerEntry.movieKey = resource.keyAt(keyOffset, reader.readU32());
        playerEntry.screen = reader.readU16();
        file.players.push_back(std::move(playerEntry));
    }

    if (reader.readU32() != 0 || reader.remaining() != 0) throw Gear::LoadError(".fir: doesn't end where expected");
    return file;
}

Localizer::Localizer() = default;
Localizer::~Localizer() = default;

void Localizer::create(const LyN::AiNative::ClassRegistrator& classes, const LyN::BigFile::Library& library) {
    try {
        const std::string name = LyN::AiNative::configRead(library).library + "::FireLocalizer";  // 0x61E310
        const reflx::CreateFn create = classes.find(name);
        if (!create) throw Gear::LoadError(Gear::format("no class %s", name.c_str()));
        const LyN::AiNative::ReflectionFiles files(library, name);
        model_.reset(create(&files.instance(), files.defaults()));
    } catch (const std::exception& error) {
        Gear::logCoded("FIRe", Gear::Severity::Warning, kLogLocalizerFailed, "localizer: %s", error.what());
    }
}

std::optional<std::string> Localizer::localize(const std::vector<std::string>& args) const {
    // 0x7101B0 -> 0x708280: the instance's vt+0x3C, then its vt+4
    ::FIRe::Localizer* localizer = model_ ? model_->fireLocalizerGet() : nullptr;
    if (!localizer || args.empty()) return std::nullopt;
    const char* text = localizer->localize(args.front().c_str());

    return text ? std::optional<std::string>(text) : std::nullopt;
}

DpsRegistry::~DpsRegistry() {
    for (const auto& registered : entries_)
        if (registered->object) registered->object->dpsUnlink();
}

DpsRegistry::Entry* DpsRegistry::entry(const std::string& name, bool create) {
    for (const auto& registered : entries_)
        if (registered->name == name) return registered.get();
    if (!create) return nullptr;
    entries_.push_back(std::make_unique<Entry>());
    entries_.back()->name = name;

    return entries_.back().get();
}

void DpsRegistry::registerObject(const std::string& name, DisplayObject& object) {
    Entry* nameEntry = entry(name, true);
    if (nameEntry->object == &object) return;
    if (nameEntry->object) nameEntry->object->dpsUnlink();  // 0xAD4E00(previous, 0)

    // [I] An object registered under another name before leaves that entry (FIRe's 0xAD4E00
    // only relinks the object, the old entry's +0x18 isn't traced)
    forget(object);
    nameEntry->object = &object;
    object.dpsLink(this);
}

void DpsRegistry::forget(DisplayObject& object) {
    for (const auto& registered : entries_)
        if (registered->object == &object) registered->object = nullptr;
}

}  // namespace LyN::FIRe
