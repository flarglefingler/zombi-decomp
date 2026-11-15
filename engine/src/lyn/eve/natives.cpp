#include "eve/natives.h"

#include "eve/event_modifier.h"
#include "obj/object.h"

namespace eve {

namespace {
EventModifier* eventOf(zd_MDF* handle) { return obj::modifierOf<EventModifier>(handle, obj::kComponentEvents); }
}  // namespace

i64 EVE_IsTrackRunning(zd_MDF* event, i64 track) {
    EventModifier* m = eventOf(event);
    return m && track >= 0 && m->isTrackRunning(size_t(track));
}

void EVE_PlayAll(zd_MDF* event) {
    if (EventModifier* m = eventOf(event)) m->playAll();
}

void EVE_PlayTrack(zd_MDF* event, i64 track) {
    if (EventModifier* m = eventOf(event); m && track >= 0) m->playTrack(size_t(track));
}

void EVE_StopAll(zd_MDF* event) {
    if (EventModifier* m = eventOf(event)) m->stopAll();
}

void EVE_ReinitAll(zd_MDF* event) {
    if (EventModifier* m = eventOf(event)) m->reinitAll();
}

i64 EVE_GetCurrentFrameNumber(zd_MDF* event) {
    if (EventModifier* m = eventOf(event)) return m->currentFrameNumber();
    return 0;
}

void EVE_Skip(zd_MDF*) {} // 0x829D80 is empty on PC

}  // namespace eve
