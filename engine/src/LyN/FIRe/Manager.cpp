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

// Manager (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   manager.cpp                       (no class of its own)
//   manager_file.cpp                  (no class of its own)
//   localizer.cpp                     (no class of its own)
//   DPSRegistry.cpp                   (no class of its own)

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

ManagerFile parseManager(const LyN::Resource::Resource& resource) {
    resource.expectTag("FIR");
    const auto data = resource.data();
    LyN::Resource::Reader r(data);
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".fir: no modifier header");
    r.skip(14);
    r.readU8();  // 1
    const u32 movieCount = r.readU32();
    r.readU32();  // 0
    const u32 playerCount = r.readU32();
    ManagerFile m;
    for (u32 i = 0; i < movieCount; i++) {
        ManagerFile::MovieEntry e;
        const size_t at = r.pos();
        e.key = resource.keyAt(at, r.readU32());
        e.flags = r.readU32();
        if (e.flags & 0x20) e.value = r.readU32();
        m.movies.push_back(e);
    }

    for (u32 i = 0; i < playerCount; i++) {
        ManagerFile::PlayerEntry p;
        p.name = r.readString();
        p.a = r.readU32();
        p.b = r.readU32();
        const size_t at = r.pos();
        p.movieKey = resource.keyAt(at, r.readU32());
        p.screen = r.readU16();
        m.players.push_back(std::move(p));
    }

    if (r.readU32() != 0 || r.remaining() != 0) throw Gear::LoadError(".fir: doesn't end where expected");
    return m;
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
    } catch (const std::exception& e) {
        Gear::logCoded("FIRe", Gear::Severity::Warning, 9005, "localizer: %s", e.what());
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
    for (const auto& e : entries_)
        if (e->object) e->object->dpsUnlink();
}

DpsRegistry::Entry* DpsRegistry::entry(const std::string& name, bool create) {
    for (const auto& e : entries_)
        if (e->name == name) return e.get();
    if (!create) return nullptr;
    entries_.push_back(std::make_unique<Entry>());
    entries_.back()->name = name;

    return entries_.back().get();
}

void DpsRegistry::registerObject(const std::string& name, DisplayObject& object) {
    Entry* e = entry(name, true);
    if (e->object == &object) return;
    if (e->object) e->object->dpsUnlink();  // 0xAD4E00(previous, 0)

    // [I] An object registered under another name before leaves that entry (FIRe's 0xAD4E00
    // only relinks the object, the old entry's +0x18 isn't traced)
    forget(object);
    e->object = &object;
    object.dpsLink(this);
}

void DpsRegistry::forget(DisplayObject& object) {
    for (const auto& e : entries_)
        if (e->object == &object) e->object = nullptr;
}

}  // namespace LyN::FIRe
