#pragma once

#include "abi/handles.h"
#include "core/types.h"

// The EVE_* natives of the AI function table (abi/ai_function_table.h), on an object's event
// modifier (eve/event_modifier.h). A handle that isn't one does nothing.
namespace eve {

i64 EVE_IsTrackRunning(zd_MDF* event, i64 track);   // 451, 0x7725C0
void EVE_PlayAll(zd_MDF* event);                    // 452, 0x772760
void EVE_PlayTrack(zd_MDF* event, i64 track);       // 453, 0x772920
void EVE_StopAll(zd_MDF* event);                    // 463, 0x773DA0
void EVE_ReinitAll(zd_MDF* event);                  // 454, 0x772A80
i64 EVE_GetCurrentFrameNumber(zd_MDF* event);       // 2196, 0x772320
void EVE_Skip(zd_MDF* event);                       // 2719, 0x829D80: empty on PC

}  // namespace eve
