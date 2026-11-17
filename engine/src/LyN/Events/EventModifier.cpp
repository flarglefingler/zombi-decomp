#include "Events/EventModifier.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Events/Tracks/Track.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "Objects/Object.h"
#include "World/Objects.h"

// EventModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EventModifier.cpp                  (no class of its own)
//   EventNatives.cpp                   (no class of its own)

namespace LyN::Events {

EventModifier::EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file)
    : LyN::Objects::Modifier(LyN::Objects::kComponentEvents, fileKey, objectKey), file_(std::move(file)),
      transport_(file_->timeline) {
    // 0x791590: each track's object, of its type's class
    for (const EventTrackRef& ref : file_->timeline.tracks) tracks_.push_back(makeEventTrack(ref));
    appliedSet((file_->modifierFlags & 1) != 0);
    renderedSet((file_->modifierFlags & 4) != 0);
}

EventModifier::~EventModifier() { stopAll(); }

void EventModifier::reinit() {
    // 0x6DFF10 -> 0x6FF5E0 -> 0x6FFA40 / 0x6FF6B0: each retained
    // event rewinds its cue indices and clocks at WOR_Reinit. In particular,
    // the next loading cinematic must start at frame zero after a skip.
    // The base MDF init (0x63EBC0) restores its apply/render bits first.
    appliedSet((file_->modifierFlags & 1) != 0);
    renderedSet((file_->modifierFlags & 4) != 0);
    reinitAll();
}

void EventModifier::enterWorld() {
    callbacksSet([this](size_t track, size_t cue, f32 fraction) { applyCue(track, cue, fraction); },
                 [this](size_t track) { stopTrack(track); });
}

void EventModifier::stopTrack(size_t track) {
    // The track's vt+0x54
    if (track < tracks_.size()) tracks_[track]->stop(*this);
}

LyN::Objects::GameObject* EventModifier::targetObject(size_t track) const {
    if (!owner() || track >= file_->timeline.tracks.size()) return nullptr;
    const u32 id = file_->timeline.tracks[track].objectIndex;
    if (id == 0xffff || file_->bindings.empty()) return owner();
    const auto it = std::find_if(file_->bindings.begin(), file_->bindings.end(),
                                 [id](const EventComponent::Binding& b) { return b.id == id; });
    if (it == file_->bindings.end()) return nullptr;

    // 0x6FE970 -> 0x6FFBF0: type 1 is a direct OBJ pointer; type 2 is
    // resolved through OBJRef (0x606D50), which may have gone null.
    if (it->type == 1) return owner()->world().levelObject(it->key, false);
    if (it->type == 2) return owner()->world().loadedObject(it->key);

    return nullptr;
}

LyN::Objects::Modifier* EventModifier::linkedModifier(size_t track) const {
    // 0x6FE970: the track state's +0xC
    LyN::Objects::GameObject* target = targetObject(track);
    if (!target || track >= file_->timeline.tracks.size()) return nullptr;
    const EventTrackRef& ref = file_->timeline.tracks[track];
    if (!(ref.modifier & 1)) return nullptr;
    const u32 type = u16(ref.modifier >> 17);
    const i32 v = i32((ref.modifier & 0xFFFF) >> 1);
    LyN::World::Objects& world = owner()->world();

    switch (ref.flags & 0x60) {
        case 0x00:
            return target->modifier(type, size_t(v));  // 0x6339A0: its rank of the class

        // 0x6A2980 on the main world (PTR_DAT_00D32724 +0xC). [I] The host's combined list of the
        // worlds' own modifiers stands in for the main world's, as for SCR's packed references (T108)
        case 0x40:
            return world.worldModifierByGlobalIndex(type, v);
        case 0x20:
            return target->modifierById(type, v);  // 0x633930
        default:
            return world.worldModifierById(type, v);  // 0x6CC350: the loaded worlds', the last first
    }
}

void EventModifier::applyCue(size_t track, size_t cue, f32 fraction) {
    // The track's vt+0x38
    if (!owner()) return;
    tracks_[track]->apply(*this, track, cue, fraction);
}

std::vector<EventVideoFrame> EventModifier::videoFrames() const {
    std::vector<EventVideoFrame> out;
    videoFramesAppend(out);
    return out;
}

void EventModifier::videoFramesAppend(std::vector<EventVideoFrame>& out) const {
    for (const auto& track : file_->videos) {
        const size_t i = track.trackIndex;
        if (i < tracks_.size())
            if (const LyN::Bink::Frame* frame = tracks_[i]->videoFrame())
                out.push_back({track.targetKey, track.videoTarget, track.fullScreen, frame});
    }
}

void EventModifier::advance(f32 dt) {
    eventCueScale().applying = true;   // 0x770770: DAT_00DAD3B8 = 1
    frameDt_ = dt;
    transport_.update(dt, applyCue_, stopTrack_);
    eventCueScale().applying = false;  // and 0 at its end
}

void EventModifier::apply(f32 dt) {
    // 0x770770 is the class-13 per-object apply. The world attaches the
    // family consumers before it advances a track, so no cue is lost.
    if (applyCue_) advance(dt);
}

u32 EventModifier::currentFrameNumber() const {
    // EVE_GetCurrentFrameNumber (0x772320) takes the greatest current
    // frame among tracks whose running bit is set.
    u32 frame = 0;
    const f32 delay = file_->timeline.frameDelay;
    if (!(delay > 0)) return 0;
    for (size_t i = 0; i < transport_.size(); ++i) {
        if (!transport_.running(i)) continue;
        const auto& state = transport_.state(i);
        const auto& track = file_->timeline.tracks[i];
        if (track.cues.empty()) continue;
        const f32 time = f32(track.cues[state.cueIndex].frame) * delay + state.cueTime;
        frame = std::max(frame, u32(u16((time / delay + 0.5f) - 0.0001f))); // 0x6FF0D0
    }

    return frame;
}

std::unique_ptr<EventModifier> EventModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: event component not in archives", key));
    const LyN::Resource::Resource event(std::move(*bytes));
    event.expectTag("EVE");
    if (event.version() != 4 || event.data().size() < 0x16)
        throw Gear::LoadError("EVE: unsupported version or short component");

    // 0x6C9C50 registers EVE as the class-13 modifier. The common MDF header
    // occupies 0x12 bytes (0x6ECC80); the next reference resolves to TRE_.
    const u32 stored = Gear::readU32(event.data().data() + 0x12);
    const u32 trackListKey = event.keyAt(0x12, stored);
    auto trackBytes = library.read(trackListKey);

    if (!trackBytes) throw Gear::LoadError(Gear::format("EVE: TRE_ %08X is absent", trackListKey));
    LyN::Resource::Resource trackList(std::move(*trackBytes));
    trackList.expectTag("TRE_");
    auto timeline = parseEventTimeline(trackList);
    if (!timeline) throw Gear::LoadError(Gear::format("EVE: TRE_ %08X has an unsupported serializer", trackListKey));
    auto sounds = parseEventSoundTracks(trackList, library);
    auto videos = parseEventVideoTracks(trackList, library);
    auto scripts = parseEventScriptTracks(trackList);
    std::vector<EventComponent::Binding> bindings;
    const auto data = event.data();

    if (data.size() < 0x1e) throw Gear::LoadError("EVE: short binding header");
    const u32 flags = Gear::readU32(data.data() + 0x16);
    if (flags & ~7u) throw Gear::LoadError("EVE: unknown binding header flags");

    // [I, T112] The optional prefixes' sizes are fitted to the 250 shipped files; their own
    // serializer isn't traced.
    const size_t countOffset = 0x1a + ((flags & 1) ? 44 : 0) + ((flags & 2) ? 88 : 0) + ((flags & 4) ? 176 : 0);
    if (countOffset + 4 > data.size()) throw Gear::LoadError("EVE: short binding count");
    const u32 count = Gear::readU32(data.data() + countOffset);
    if (count > 1024 || data.size() != countOffset + 4 + size_t(count) * 12 + 4)
        throw Gear::LoadError("EVE: binding list does not reach its footer");
    for (u32 i = 0; i < count; ++i) {
        const size_t at = countOffset + 4 + size_t(i) * 12;
        const u32 type = Gear::readU32(data.data() + at + 4);
        if (type != 1 && type != 2) throw Gear::LoadError("EVE: unknown binding type");
        const u32 stored = Gear::readU32(data.data() + at + 8);
        bindings.push_back({Gear::readU32(data.data() + at), type, event.keyAt(at + 8, stored)});
    }

    auto file = std::make_shared<EventComponent>(
        EventComponent{trackListKey, std::move(*timeline), std::move(trackList), std::move(sounds), std::move(videos),
                       std::move(scripts), std::move(bindings), LyN::Objects::readModifierHeader(event).flags});

    return std::make_unique<EventModifier>(key, objectKey, std::move(file));
}

std::unique_ptr<LyN::Objects::Modifier> EventModifier::copy() const {
    auto result = std::make_unique<EventModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    return result;
}

namespace {
EventModifier* eventOf(MDF* handle) {
    return LyN::Objects::modifierOf<EventModifier>(handle, LyN::Objects::kComponentEvents);
}
}  // namespace

i64 EVE_IsTrackRunning(MDF* event, i64 track) {
    EventModifier* m = eventOf(event);
    return m && track >= 0 && m->isTrackRunning(size_t(track));
}

void EVE_PlayAll(MDF* event) {
    if (EventModifier* m = eventOf(event)) m->playAll();
}

void EVE_PlayTrack(MDF* event, i64 track) {
    if (EventModifier* m = eventOf(event); m && track >= 0) m->playTrack(size_t(track));
}

void EVE_StopAll(MDF* event) {
    if (EventModifier* m = eventOf(event)) m->stopAll();
}

void EVE_ReinitAll(MDF* event) {
    if (EventModifier* m = eventOf(event)) m->reinitAll();
}

i64 EVE_GetCurrentFrameNumber(MDF* event) {
    if (EventModifier* m = eventOf(event)) return m->currentFrameNumber();
    return 0;
}

void EVE_Skip(MDF*) {} // 0x829D80 is empty on PC

}  // namespace LyN::Events
