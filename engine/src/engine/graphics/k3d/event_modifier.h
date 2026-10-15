#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "big/archive.h"
#include "k3d/events.h"
#include "mth/trmatrix.h"
#include "obj/modifier.h"

namespace bink { class Player; struct Frame; }
namespace snd { class System; }
namespace anim { class TrackList; struct Signal; }

// The PC's class-13 Events component (0x6C9C50). Every shipped .eve has its
// TRE_ reference at data offset 0x12; the referenced list is loaded by 0x70C570.
namespace k3d {

struct EventComponent {
    u32 trackListKey = 0;
    EventTimeline timeline;
    res::Resource trackList;
    std::vector<EventSoundTrack> sounds;
    std::vector<EventVideoTrack> videos;
    std::vector<EventScriptTrack> scripts;
    struct Binding { u32 id = 0, type = 0, key = 0; };
    std::vector<Binding> bindings;
    u32 modifierFlags = 5;
};

// A decoded EVE video cue handed to the render pass in the same frame. The
// frame belongs to the modifier's Bink player and remains valid until its next
// apply. A zero texture key is the full-screen video target (0x796900).
struct EventVideoFrame {
    u32 textureKey = 0;
    u32 display = 0;
    bool fullScreen = false;
    const bink::Frame* frame = nullptr;
};

class EventModifier final : public obj::Modifier {
public:
    EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file);
    ~EventModifier() override;
    static std::unique_ptr<EventModifier> load(const big::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<obj::Modifier> copy() const override;
    void apply(f32 dt) override;
    void enterWorld() override;
    void zd_Reinit() override;

    const EventComponent& component() const { return *file_; }
    void playAll() { transport_.playAll(); }
    void playTrack(size_t track) { transport_.playTrack(track); }
    void stopAll() { transport_.stopAll(stopTrack_); }
    void reinitAll() { stopAll(); transport_.reset(); }
    bool isTrackRunning(size_t track) const { return transport_.running(track); }
    u32 currentFrameNumber() const;
    EventTransport& transport() { return transport_; }
    void callbacksSet(EventTransport::ApplyCue apply, EventTransport::StopTrack stop) {
        applyCue_ = std::move(apply);
        stopTrack_ = std::move(stop);
    }
    // 0x770770's walk of the tracks, with DAT_00DAD3B8 set while it runs (zd_eventCueScale)
    void advance(f32 dt);
    std::vector<EventVideoFrame> videoFrames() const;

private:
    struct NestedCina;
    std::shared_ptr<const EventComponent> file_;
    EventTransport transport_;
    EventTransport::ApplyCue applyCue_;
    EventTransport::StopTrack stopTrack_;
    std::vector<u32> soundInstances_;
    std::vector<std::unique_ptr<bink::Player>> videoPlayers_;
    std::vector<f32> videoCueTimes_;
    std::vector<std::unique_ptr<NestedCina>> nestedCina_;
    std::vector<u32> animationKeys_;
    std::vector<std::shared_ptr<const anim::TrackList>> animationLists_;
    std::vector<u32> previousAnimationKeys_;
    std::vector<std::shared_ptr<const anim::TrackList>> previousAnimationLists_;
    std::vector<f32> animationTimes_;
    std::vector<std::unordered_map<const anim::Signal*, u32>> animationSounds_;
    void applyCue(size_t track, size_t cue, f32 fraction);
    void applyCinaCue(NestedCina& nested, obj::GameObject& target, size_t track, size_t cue, f32 fraction);
    void stopTrack(size_t track);
    // 0x842CB0: a snapshot track's (type 20) transform for its cue, null when its source or bone
    // doesn't resolve; `interpolate` is 0x843DF0's flag-0x20 test
    std::optional<mth::TrMatrix> snapshot(const EventTrackRef& ref, size_t cue, obj::GameObject& target,
                                          bool interpolate) const;
    size_t trackOf(const EventTrackRef& ref) const;
    obj::GameObject* targetObject(size_t track) const;
};

}  // namespace k3d
