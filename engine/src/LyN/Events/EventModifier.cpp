#include "Events/EventModifier.h"

#include <algorithm>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Events/Tracks/Track.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Objects/Object.h"
#include "World/Objects.h"

// EventModifier (source): the event modifier's life (load a .eve, copy, apply, reinit), its tracks' targets and the
// EVE_* natives.
//   EventModifier::load            reads the EVE component and its TRE_ list into an EventComponent
//   EventModifier::targetObject    the object a track is bound to; linkedModifier: the modifier it is linked to
//   EventModifier::apply, advance  the class-13 apply: the transport's update with the cue callbacks
//   EVE_*                          the AI function table's natives on an event modifier
// Was: EventModifier.cpp (the modifier) and EventNatives.cpp (the EVE_* natives, the last block).

namespace LyN::Events {

namespace {

// The .eve component's layout (0x6C9C50). The common MDF header occupies 0x12 bytes (0x6ECC80); the next
// reference resolves to the TRE_ list, and the bindings follow it.
constexpr u32 kEveVersion = 4;               // the only version the shipped files have
constexpr size_t kTrackListRefOffset = 0x12;  // the TRE_ reference: right after the common MDF header
constexpr size_t kTrackListRefEnd = 0x16;     // the TRE_ reference's end (0x12 + 4): the shortest component
constexpr size_t kLabelCountOffset = 0x16;  // "numLabels" (0x774E…): the u32 right after the TRE_ reference
constexpr size_t kLabelCountSize = 4;

// One label (0x774F6F…): f32_Time, u32_ID, 0x20 bytes (the name), u32_Color
constexpr size_t kLabelTimeOffset = 0;
constexpr size_t kLabelIdOffset = 4;
constexpr size_t kLabelNameOffset = 8;
constexpr size_t kLabelNameSize = 32;
constexpr size_t kLabelColorOffset = 40;
constexpr size_t kLabelSize = 44;

// The aliases (the bindings) of a version 4 file (0x774BD0): "numAliases", then per alias u32 id, u32 type and the
// key, then "exNumSnapshots" (0x775119): the snapshots, none in the shipped files
constexpr size_t kBindingCountSize = 4;  // the count word
constexpr u32 kMaxBindings = 1024;  // [I] a bound the loader puts on the count (shipped files have far fewer)
constexpr size_t kBindingRecordSize = 12;  // id, type, key
constexpr size_t kBindingTypeOffset = 4;  // in a record: the type
constexpr size_t kBindingKeyOffset = 8;  // in a record: the reference that resolves to the object's key
constexpr size_t kBindingFooterSize = 4;  // after the last record: exNumSnapshots, 0 in the shipped files

// A binding's type (0x6FE970 -> 0x6FFBF0)
constexpr u32 kBindingLevelObject = 1;  // a direct OBJ pointer
constexpr u32 kBindingLoadedObject = 2;  // resolved through OBJRef (0x606D50)

// A track's object index that stands for the event's own object (0x6FE970)
constexpr u32 kOwnObjectIndex = 0xffff;

// A track's u32_Modifier link (0x6FE970's +0xC): bit 0 says it links, bits 1 to 15 are the rank or the ID, bits 17
// up the class
constexpr u32 kLinkedBit = 1;
constexpr u32 kLinkClassShift = 17;
constexpr u32 kLinkRankMask = 0xFFFF;
constexpr u32 kLinkRankShift = 1;

// A track's flags 0x40 and 0x20 select which modifier its link finds (see linkedModifier)
constexpr u32 kTrackLinkMask = 0x60;
constexpr u32 kTrackLinkBoundRank = 0x00;  // the bound object's modifier of that rank (0x6339A0)
constexpr u32 kTrackLinkMainWorld = 0x40;  // the main world's modifier of that rank (0x6A2980)
constexpr u32 kTrackLinkBoundId = 0x20;  // the bound object's modifier of that ID (0x633930)

EventModifier* eventOf(MDF* handle) {
    return LyN::Objects::modifierOf<EventModifier>(handle, LyN::Objects::kComponentEvents);
}

}  // namespace

EventModifier::EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file)
    : LyN::Objects::Modifier(LyN::Objects::kComponentEvents, fileKey, objectKey), file_(std::move(file)),
      transport_(file_->timeline) {
    // 0x791590: each track's object, of its type's class
    for (const EventTrackRef& ref : file_->timeline.tracks) tracks_.push_back(makeEventTrack(ref));

    appliedSet((file_->modifierFlags & EventComponent::kFlagApplied) != 0);
    renderedSet((file_->modifierFlags & EventComponent::kFlagRendered) != 0);
}

EventModifier::~EventModifier() { stopAll(); }

void EventModifier::reinit() {
    // 0x6DFF10 -> 0x6FF5E0 -> 0x6FFA40 / 0x6FF6B0: each retained
    // event rewinds its cue indices and clocks at WOR_Reinit. In particular,
    // the next loading cinematic must start at frame zero after a skip.
    // The base MDF init (0x63EBC0) restores its apply/render bits first.
    appliedSet((file_->modifierFlags & EventComponent::kFlagApplied) != 0);
    renderedSet((file_->modifierFlags & EventComponent::kFlagRendered) != 0);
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
    if (id == kOwnObjectIndex || file_->bindings.empty()) return owner();

    const auto found = std::find_if(file_->bindings.begin(), file_->bindings.end(),
                                    [id](const EventComponent::Binding& binding) { return binding.id == id; });
    if (found == file_->bindings.end()) return nullptr;

    // 0x6FE970 -> 0x6FFBF0: type 1 is a direct OBJ pointer; type 2 is
    // resolved through OBJRef (0x606D50), which may have gone null.
    if (found->type == kBindingLevelObject) return owner()->world().levelObject(found->key, false);
    if (found->type == kBindingLoadedObject) return owner()->world().loadedObject(found->key);

    return nullptr;
}

LyN::Objects::Modifier* EventModifier::linkedModifier(size_t track) const {
    // 0x6FE970: the track state's +0xC
    LyN::Objects::GameObject* target = targetObject(track);
    if (!target || track >= file_->timeline.tracks.size()) return nullptr;

    const EventTrackRef& ref = file_->timeline.tracks[track];
    if (!(ref.modifier & kLinkedBit)) return nullptr;

    const u32 type = u16(ref.modifier >> kLinkClassShift);
    const i32 rankOrId = i32((ref.modifier & kLinkRankMask) >> kLinkRankShift);
    LyN::World::Objects& world = owner()->world();

    switch (ref.flags & kTrackLinkMask) {
        case kTrackLinkBoundRank:
            return target->modifier(type, size_t(rankOrId));  // 0x6339A0: its rank of the class

        // 0x6A2980 on the main world (PTR_DAT_00D32724 +0xC). [I] The host's combined list of the
        // worlds' own modifiers stands in for the main world's, as for SCR's packed references (T108)
        case kTrackLinkMainWorld:
            return world.worldModifierByGlobalIndex(type, rankOrId);
        case kTrackLinkBoundId:
            return target->modifierById(type, rankOrId);  // 0x633930
        default:
            return world.worldModifierById(type, rankOrId);  // 0x6CC350: the loaded worlds', the last first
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
        const size_t index = track.trackIndex;
        if (index >= tracks_.size()) continue;

        if (const LyN::Bink::Frame* frame = tracks_[index]->videoFrame()) {
            out.push_back({track.targetKey, track.videoTarget, track.fullScreen, frame});
        }
    }
}

void EventModifier::advance(f32 dt) {
    eventCueScale().applying = true;  // 0x770770: DAT_00DAD3B8 = 1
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
        frame = std::max(frame, u32(u16((time / delay + 0.5f) - 0.0001f)));  // 0x6FF0D0
    }

    return frame;
}

std::unique_ptr<EventModifier> EventModifier::load(const LyN::BigFile::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: event component not in archives", key));

    const LyN::Resource::Resource event(std::move(*bytes));
    event.expectTag("EVE");
    if (event.version() != kEveVersion || event.data().size() < kTrackListRefEnd)
        throw Gear::LoadError("EVE: unsupported version or short component");

    // 0x6C9C50 registers EVE as the class-13 modifier. The common MDF header
    // occupies 0x12 bytes (0x6ECC80); the next reference resolves to TRE_.
    const u32 storedTrackListRef = Gear::readU32(event.data().data() + kTrackListRefOffset);
    const u32 trackListKey = event.keyAt(kTrackListRefOffset, storedTrackListRef);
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

    if (data.size() < kLabelCountOffset + kLabelCountSize) throw Gear::LoadError("EVE: short label count");

    // 0x774DB0: after the TRE_ reference, "numLabels" and that many labels of 44 bytes (what the old reading took for
    // flags whose bits 0 to 2 added 44, 88 and 176 bytes: the same sizes up to 7 labels)
    const u32 labelCount = Gear::readU32(data.data() + kLabelCountOffset);
    const size_t countOffset = kLabelCountOffset + kLabelCountSize + size_t(labelCount) * kLabelSize;
    if (labelCount > data.size() || countOffset + kBindingCountSize > data.size())
        throw Gear::LoadError("EVE: short binding count");

    std::vector<EventComponent::Label> labels;
    for (u32 i = 0; i < labelCount; ++i) {
        const u8* label = data.data() + kLabelCountOffset + kLabelCountSize + size_t(i) * kLabelSize;
        EventComponent::Label entry;
        entry.time = Gear::readF32(label + kLabelTimeOffset);
        entry.id = Gear::readU32(label + kLabelIdOffset);
        std::memcpy(entry.name.data(), label + kLabelNameOffset, kLabelNameSize);
        entry.color = Gear::readU32(label + kLabelColorOffset);
        labels.push_back(entry);
    }

    const u32 bindingCount = Gear::readU32(data.data() + countOffset);
    if (bindingCount > kMaxBindings ||
        data.size() != countOffset + kBindingCountSize + size_t(bindingCount) * kBindingRecordSize + kBindingFooterSize)
        throw Gear::LoadError("EVE: binding list does not reach its footer");

    // exNumSnapshots (0x775119): the exe reads that many snapshot records after it; the shipped files have none
    const size_t snapshotCountOffset = countOffset + kBindingCountSize + size_t(bindingCount) * kBindingRecordSize;
    if (Gear::readU32(data.data() + snapshotCountOffset) != 0) throw Gear::LoadError("EVE: snapshots are not read");

    for (u32 i = 0; i < bindingCount; ++i) {
        const size_t at = countOffset + kBindingCountSize + size_t(i) * kBindingRecordSize;
        const u32 type = Gear::readU32(data.data() + at + kBindingTypeOffset);
        if (type != kBindingLevelObject && type != kBindingLoadedObject)
            throw Gear::LoadError("EVE: unknown binding type");

        const u32 storedKey = Gear::readU32(data.data() + at + kBindingKeyOffset);
        bindings.push_back({Gear::readU32(data.data() + at), type, event.keyAt(at + kBindingKeyOffset, storedKey)});
    }

    auto file = std::make_shared<EventComponent>(EventComponent{
        trackListKey, std::move(*timeline), std::move(trackList), std::move(sounds), std::move(videos),
        std::move(scripts), std::move(bindings), std::move(labels), LyN::Objects::readModifierHeader(event).flags});

    return std::make_unique<EventModifier>(key, objectKey, std::move(file));
}

std::unique_ptr<LyN::Objects::Modifier> EventModifier::copy() const {
    auto result = std::make_unique<EventModifier>(fileKey(), objectKey(), file_);
    result->setId(id());

    return result;
}

i64 EVE_IsTrackRunning(MDF* event, i64 track) {
    EventModifier* modifier = eventOf(event);

    return modifier && track >= 0 && modifier->isTrackRunning(size_t(track));
}

void EVE_PlayAll(MDF* event) {
    if (EventModifier* modifier = eventOf(event)) modifier->playAll();
}

void EVE_PlayTrack(MDF* event, i64 track) {
    if (EventModifier* modifier = eventOf(event); modifier && track >= 0) modifier->playTrack(size_t(track));
}

void EVE_StopAll(MDF* event) {
    if (EventModifier* modifier = eventOf(event)) modifier->stopAll();
}

void EVE_ReinitAll(MDF* event) {
    if (EventModifier* modifier = eventOf(event)) modifier->reinitAll();
}

i64 EVE_GetCurrentFrameNumber(MDF* event) {
    if (EventModifier* modifier = eventOf(event)) return modifier->currentFrameNumber();

    return 0;
}

void EVE_Skip(MDF*) {}  // 0x829D80 is empty on PC

}  // namespace LyN::Events
