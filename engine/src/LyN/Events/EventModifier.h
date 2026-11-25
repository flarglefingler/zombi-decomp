#pragma once

#include <array>
#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Events/TrackList.h"
#include "Events/Transport.h"
#include "Objects/ObjectModifier.h"
#include "Abi/Handles.h"
#include "Gear/Types.h"

// EventModifier (header): the class-13 event modifier of an object and the EVE_* natives that script it.
//   EventComponent    what a loaded .eve file holds: its TRE_ track list, the sound, video and script tracks, the
//                     bindings of its tracks to objects and the modifier's apply / render flags
//   EventVideoFrame   a decoded video cue handed to the render pass
//   EventModifier     the modifier: the list's transport (Events/Transport.h) and one track object per track
//   EVE_*             the natives of the AI function table that start, stop and ask the modifier (last block)
// Was: EventModifier.h (EventComponent, EventVideoFrame, EventModifier) and EventNatives.h (the EVE_* natives).

// The PC's class-13 Events component (0x6C9C50). Every shipped .eve has its
// TRE_ reference at data offset 0x12; the referenced list is loaded by 0x70C570.
namespace LyN::Events {

class EventTrack;

struct EventComponent {
    // The bits of the modifier header's flags (0x6ECC80) that the event modifier reads at construction and reinit
    static constexpr u32 kFlagApplied = 1;   // the modifier starts applied (appliedSet)
    static constexpr u32 kFlagRendered = 4;  // the modifier starts rendered (renderedSet)

    u32 trackListKey = 0;
    EventTimeline timeline;
    LyN::Resource::Resource trackList;
    std::vector<EventSoundTrack> sounds;
    std::vector<EventVideoTrack> videos;
    std::vector<EventScriptTrack> scripts;

    struct Binding {
        u32 id = 0;
        u32 type = 0;
        u32 key = 0;
    };

    std::vector<Binding> bindings;

    // The event list's labels (0x774DB0: "numLabels", then po_New->mo_Labels[i]: f32_Time, u32_ID, 32 bytes of
    // name, u32_Color). Only EVE_SetTimeAllToLabel (0x7736D0) reads them, and the gamecode never calls it
    // (data/abi_map.csv), so they are kept and read by nothing.
    struct Label {
        f32 time = 0;
        u32 id = 0;
        std::array<char, 32> name{};
        u32 color = 0;
    };

    std::vector<Label> labels;
    u32 modifierFlags = kFlagApplied | kFlagRendered;
};

}  // namespace LyN::Events

// Foreign types the declarations below only point to.
namespace LyN::Bink {
struct Frame;
}
namespace LyN::Objects {
class GameObject;
}

namespace LyN::Events {

// A decoded EVE video cue handed to the render pass in the same frame. The
// frame belongs to the modifier's Bink player and remains valid until its next
// apply. A zero texture key is the full-screen video target (0x796900).
struct EventVideoFrame {
    u32 textureKey = 0;
    u32 display = 0;
    bool fullScreen = false;
    const LyN::Bink::Frame* frame = nullptr;
};

// The event modifier: its list's transport and one track object per track (tracks/track.h),
// which apply the cues the transport reaches
class EventModifier final : public LyN::Objects::Modifier {
public:
    EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file);
    ~EventModifier() override;
    static std::unique_ptr<EventModifier> load(const LyN::BigFile::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;
    void apply(f32 dt) override;
    void enterWorld() override;
    void reinit() override;

    // OBJ::reinit's vt+0x1C (0x6DFF10): the same rewind as the world's reinit, its callbacks freed first
    void objectReinit() override {
        callbacksClear();
        reinit();
    }

    const EventComponent& component() const { return *file_; }
    void playAll() { transport_.playAll(); }
    void playTrack(size_t track) { transport_.playTrack(track); }
    void stopAll() { transport_.stopAll(stopTrack_); }

    void reinitAll() {
        stopAll();
        transport_.reset();
    }

    bool isTrackRunning(size_t track) const { return transport_.running(track); }
    u32 currentFrameNumber() const;
    EventTransport& transport() { return transport_; }
    const EventTransport& transport() const { return transport_; }

    void callbacksSet(EventTransport::ApplyCue apply, EventTransport::StopTrack stop) {
        applyCue_ = std::move(apply);
        stopTrack_ = std::move(stop);
    }

    // 0x770770's walk of the tracks, with DAT_00DAD3B8 set while it runs (eventCueScale)
    void advance(f32 dt);

    // The frame time of the advance in progress (DAT_00D93A64, which the sound track's apply tests: Events/Tracks/Track.h)
    f32 frameDt() const { return frameDt_; }
    std::vector<EventVideoFrame> videoFrames() const;

    // Adds the frames videoFrames() gives to `out`; whether its list has video tracks at all (the file's, which never
    // changes: an event without any gives no frames)
    void videoFramesAppend(std::vector<EventVideoFrame>& out) const;
    bool hasVideos() const { return !file_->videos.empty(); }

    // The object a track is bound to (0x6FE970): the event's own for index 0xFFFF or without
    // bindings; null for a binding that's gone
    LyN::Objects::GameObject* targetObject(size_t track) const;

    // The modifier a track is linked to (0x6FE970's +0xC): with the track's u32_Modifier bit 0, of
    // its class (bits 17 up) and, by bits 1–15, the bound object's of that rank (0x6339A0), the
    // main world's of that rank (track flag 0x40, 0x6A2980), the bound object's of that ID (0x20,
    // 0x633930) or the loaded worlds' of that ID (both, 0x6CC350); null for none
    LyN::Objects::Modifier* linkedModifier(size_t track) const;

private:
    std::shared_ptr<const EventComponent> file_;
    EventTransport transport_;
    EventTransport::ApplyCue applyCue_;
    EventTransport::StopTrack stopTrack_;
    std::vector<std::unique_ptr<EventTrack>> tracks_;
    f32 frameDt_ = 0;

    void applyCue(size_t track, size_t cue, f32 fraction);
    void stopTrack(size_t track);
};

// The EVE_* natives of the AI function table (Abi/AiFunctionTable.h), on an object's event
// modifier (Events/EventModifier.h). A handle that isn't one does nothing.
i64 EVE_IsTrackRunning(MDF* event, i64 track);   // 451, 0x7725C0
void EVE_PlayAll(MDF* event);                    // 452, 0x772760
void EVE_PlayTrack(MDF* event, i64 track);       // 453, 0x772920
void EVE_StopAll(MDF* event);                    // 463, 0x773DA0
void EVE_ReinitAll(MDF* event);                  // 454, 0x772A80
i64 EVE_GetCurrentFrameNumber(MDF* event);       // 2196, 0x772320
void EVE_Skip(MDF* event);                       // 2719, 0x829D80: empty on PC

}  // namespace LyN::Events
