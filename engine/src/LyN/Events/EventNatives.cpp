#include "Events/EventNatives.h"

#include "Events/EventModifier.h"
#include "Objects/Object.h"

namespace LyN::Events {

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
