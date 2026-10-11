#pragma once

#include <memory>

#include "big/archive.h"
#include "k3d/events.h"
#include "obj/modifier.h"

// The PC's class-13 Events component (0x6C9C50). Every shipped .eve has its
// TRE_ reference at data offset 0x12; the referenced list is loaded by 0x70C570.
namespace k3d {

struct EventComponent {
    u32 trackListKey = 0;
    EventTimeline timeline;
    res::Resource trackList;
};

class EventModifier final : public obj::Modifier {
public:
    EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file);
    static std::unique_ptr<EventModifier> load(const big::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<obj::Modifier> copy() const override;

    const EventComponent& component() const { return *file_; }

private:
    std::shared_ptr<const EventComponent> file_;
};

}  // namespace k3d
