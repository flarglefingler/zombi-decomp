#pragma once

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::FadeParams (hash 0x64711F29, 0x10 bytes, registration 0x1028EF50, an empty constructor
// 0x101FFEF0 over zeroed memory): a fade of the screen (and the world's sound) to or from black or
// white, which the SFX manager runs (SFXManager::fade, 0x1028E960): Exec_StartFade's parameters,
// rabbids::ActivatorEvent's m_Start_Fade / m_Stop_Fade. docs/formats/postprocess.md, Timed cross-fades.
namespace Rabbids {

struct FadeParams {
    i32 way = 0;        // m_Way (+0): 0 none, 1 from the colour (its block off), 2 to it (its block on)
    f32 duration = 0;   // m_Duration (+4): seconds, the block's fade in (way 2) or fade out (way 1)
    i32 color = 0;      // m_Color (+8): 0 black (render parameters 10, FadeBlack), 1 white (11, FadeWhite)
    i32 smx = 0;        // m_SMX_ID (+0xC): the SFX manager's kit item to play, -1 its own fade sounds

    // The fields of a reflected FadeParams, 0 where the file has none
    static FadeParams read(const reflx::View& v) {
        return {v.i32Field("m_Way").value_or(0), v.f32Field("m_Duration").value_or(0.0f),
                v.i32Field("m_Color").value_or(0), v.i32Field("m_SMX_ID").value_or(0)};
    }
};

}  // namespace Rabbids
