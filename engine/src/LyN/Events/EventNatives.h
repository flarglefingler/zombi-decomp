#pragma once

#include "Abi/Handles.h"
#include "Gear/Core/Types.h"

// The EVE_* natives of the AI function table (Abi/AiFunctionTable.h), on an object's event
// modifier (Events/EventModifier.h). A handle that isn't one does nothing.
namespace LyN::Events {

i64 EVE_IsTrackRunning(MDF* event, i64 track);   // 451, 0x7725C0
void EVE_PlayAll(MDF* event);                    // 452, 0x772760
void EVE_PlayTrack(MDF* event, i64 track);       // 453, 0x772920
void EVE_StopAll(MDF* event);                    // 463, 0x773DA0
void EVE_ReinitAll(MDF* event);                  // 454, 0x772A80
i64 EVE_GetCurrentFrameNumber(MDF* event);       // 2196, 0x772320
void EVE_Skip(MDF* event);                       // 2719, 0x829D80: empty on PC

}  // namespace LyN::Events
