#pragma once

#include <memory>

#include "Events/Tracks/Track.h"

namespace LyN::Objects {
class GameObject;
}

// Type 23, a nested CINA (0x83AF50): the cue's CINA list bound to a child event runner, seeked to
// its start frame and advanced at the cue's rate; its position, quaternion and scale tracks (2, 3,
// 4) compose the bound object's transform, its camera orders (12) move the bound camera.
namespace LyN::Events {

class CinaTrack final : public EventTrack {
public:
    CinaTrack();
    ~CinaTrack() override;
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    struct Nested;
    void applyChild(Nested& nested, LyN::Objects::GameObject& target, size_t track, size_t cue, f32 fraction);

    std::unique_ptr<Nested> nested_;
};

}  // namespace LyN::Events
