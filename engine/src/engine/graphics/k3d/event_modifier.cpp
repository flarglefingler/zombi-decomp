#include "k3d/event_modifier.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "obj/object.h"

namespace k3d {

EventModifier::EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file)
    : obj::Modifier(obj::kComponentEvents, fileKey, objectKey), file_(std::move(file)), transport_(file_->timeline) {}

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

std::unique_ptr<EventModifier> EventModifier::load(const big::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: event component not in archives", key));
    const res::Resource event(std::move(*bytes));
    event.expectTag("EVE");
    if (event.version() != 4 || event.data().size() < 0x16)
        throw core::LoadError("EVE: unsupported version or short component");
    // 0x6C9C50 registers EVE as the class-13 modifier. The common MDF header
    // occupies 0x12 bytes (0x6ECC80); the next reference resolves to TRE_.
    const u32 stored = core::readU32(event.data().data() + 0x12);
    const u32 trackListKey = event.keyAt(0x12, stored);
    auto trackBytes = library.read(trackListKey);
    if (!trackBytes) throw core::LoadError(core::format("EVE: TRE_ %08X is absent", trackListKey));
    res::Resource trackList(std::move(*trackBytes));
    trackList.expectTag("TRE_");
    auto timeline = parseEventTimeline(trackList);
    if (!timeline) throw core::LoadError(core::format("EVE: TRE_ %08X has an unsupported serializer", trackListKey));
    auto file = std::make_shared<EventComponent>(EventComponent{trackListKey, std::move(*timeline), std::move(trackList)});
    return std::make_unique<EventModifier>(key, objectKey, std::move(file));
}

std::unique_ptr<obj::Modifier> EventModifier::copy() const {
    auto result = std::make_unique<EventModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    return result;
}

}  // namespace k3d
