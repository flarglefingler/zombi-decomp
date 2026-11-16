#include "FIRe/manager.h"

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "FIRe/Movie.h"
#include "FIRe/FIRePlayer.h"
#include "Resource/ResourceContainer.h"

namespace LyN::FIRe {

namespace {
// The movies' flags word: 4 the movie runs and draws (the interface's vt+0x30), 8 [I] loaded
constexpr u32 kMovieRuns = 4, kMovieLoaded = 8;

// The players' flags (+0x18): 1 screen space, 0x10 active, 0x100 drawn
constexpr u32 kScreenSpace = 1, kActive = 0x10, kDrawn = 0x100;
}  // namespace

Manager::Manager(const LyN::BigFile::Library& library, const ManagerFile& file, const std::string& language,
                 bool engineClock) {
    for (const ManagerFile::MovieEntry& e : file.movies) {
        MovieSlot m;
        m.key = e.key;
        m.flags = e.flags;
        try {
            auto bytes = library.read(e.key);
            if (!bytes) throw Gear::LoadError("not in the archives");
            m.movie = Movie::fromResource(LyN::Resource::Resource(std::move(*bytes)));
            m.flags |= kMovieLoaded;
        } catch (const std::exception& ex) {
            Gear::logCoded("FIRe", Gear::Severity::Warning, 9006, "movie $k%08X (%s): %s", e.key,
                           library.nameOf(e.key).c_str(), ex.what());
        }

        movies_.push_back(std::move(m));
    }

    players_.resize(file.players.size());
    for (size_t i = 0; i < file.players.size(); i++) {
        const ManagerFile::PlayerEntry& e = file.players[i];
        PlayerSlot& p = players_[i];
        p.index = u16(i);
        p.flags = e.a;
        p.display = i16(e.screen);

        // 0x62B900: the movie's index from its key
        for (size_t m = 0; m < movies_.size(); m++)
            if (movies_[m].key == e.movieKey) p.movie = u32(m);
        const MovieSlot& m = movies_[p.movie];
        if (!m.movie || m.key != e.movieKey) continue;
        const u16 index = p.index;
        p.player = std::make_unique<Player>(m.movie, library, language, true,
                                            std::function<void(ActionScript::Runtime&)>{}, engineClock);
        p.player->setFlags(e.a);
        p.player->setFsCommand2Handler([this, index](const std::string&, const std::vector<std::string>& args) {
            if (fsCommandSink_) fsCommandSink_(index, args);
        });
    }
}

Manager::~Manager() = default;

void Manager::advance(f32 dt) {
    // 0x62A9A0 (unless the manager's +0x1B0 is set [I: never here])
    for (PlayerSlot& p : players_) {
        const MovieSlot* m = movieOf(p);
        if (!p.player || !(p.flags & kActive) || !m ||
            (m->flags & (kMovieRuns | kMovieLoaded)) != (kMovieRuns | kMovieLoaded))
            continue;

        // 0x628990: a screen-space player takes the dt of every update ([I] a world one, which
        // sums it until its viewport's turn, isn't in the .fir)
        p.player->advance(dt);
    }
}

// 0x70EB90, for each player whose flags have bit 0 (screen space): the cursor's client pixels times the
// movie's pointer area over the viewport (x = trunc(client x * area width / view width), so a cursor
// in the 16:9 view is its fraction of the area; the exe never takes the bars' offset off, which a
// letterboxed window would show [I: not mirrored, the IO gives the pointer in the view's fractions]);
// strictly inside the area (not its first row or column) a move is posted when the mouse moved, then a
// press (0x45EF90) or else a release (0x45F040) of the left button. Mouse event kinds 0xABF450.
void Manager::feedPointer(const PointerInput& in) {
    for (PlayerSlot& p : players_) {
        if (!p.player || !(p.flags & kScreenSpace)) continue;
        i32 w = 0, h = 0;
        p.player->pointerArea(w, h);
        const i32 x = i32(in.x * f32(w)), y = i32(in.y * f32(h));
        if (!(x < w && y < h && x > 0 && y > 0)) continue;
        if (in.moved) p.player->pointerEvent(Player::PointerEvent::Move, x, y);
        if (in.pressed)
            p.player->pointerEvent(Player::PointerEvent::Press, x, y);
        else if (in.released)
            p.player->pointerEvent(Player::PointerEvent::Release, x, y);
    }
}

std::vector<Player*> Manager::drawn(i16 display) {
    std::vector<Player*> out;
    for (PlayerSlot& p : players_) {
        const MovieSlot* m = movieOf(p);
        if (!(p.flags & kActive) || !(p.flags & kDrawn) || !m || !(m->flags & kMovieRuns) || !(p.flags & kScreenSpace))
            continue;

        // 0x628900: the instance loaded, and the display's (0x480620: the render view's +0xC)
        if (!p.player) continue;
        if (p.display != -1 && p.display != display) continue;
        out.push_back(p.player.get());
    }

    return out;
}

i32 Manager::elementCreate(PlayerSlot& p, const std::string& name) {
    if (!p.player) return -1;

    // 0x628CD0: an element of that name already
    for (size_t i = 0; i < p.elements.size(); i++)
        if (p.elements[i].used && p.elements[i].name == name) return i32(i);

    // 0x70D110 -> 0xAB3B00: its entry (none for an empty name)
    PlayerSlot::Element e;
    e.used = true;
    e.name = name;
    e.entry = name.empty() ? nullptr : p.player->dps().entry(name, true);

    // 0x628DD0: a free slot, else a new one
    for (size_t i = 0; i < p.elements.size(); i++)
        if (!p.elements[i].used) {
            p.elements[i] = std::move(e);
            return i32(i);
        }
    p.elements.push_back(std::move(e));

    return i32(p.elements.size() - 1);
}

bool Manager::elementRemove(PlayerSlot& p, i32 element) {
    if (element < 0 || size_t(element) >= p.elements.size() || !p.elements[size_t(element)].used) return false;
    p.elements[size_t(element)] = PlayerSlot::Element{};
    return true;
}

DisplayObject* Manager::elementObject(PlayerSlot& p, i32 element) {
    if (!p.player || element < 0 || size_t(element) >= p.elements.size()) return nullptr;
    const PlayerSlot::Element& e = p.elements[size_t(element)];
    return e.used && e.entry ? e.entry->object : nullptr;
}

void Manager::setLocalizeHandler(std::function<std::optional<std::string>(const std::vector<std::string>&)> h) {
    for (PlayerSlot& p : players_)
        if (p.player) p.player->setLocalizeHandler(h);
}

void Manager::useEngineClock(bool on) {
    for (PlayerSlot& p : players_)
        if (p.player) p.player->useEngineClock(on);
}

}  // namespace LyN::FIRe
