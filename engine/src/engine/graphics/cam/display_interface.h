#pragma once

#include "abi/display.h"
#include "core/types.h"

// The engine's lynutils::DisplayInterface (abi/display.h): the views' display fields (cam/view.h).
// [I] What the renderer then does with them (the exe's render loop over its displays, 0x480830,
// the GamePad's buffer 0x4772B0, the PC window) is the renderer's trace; windowView() stands in for
// it (docs/deviations.md T82).
namespace cam {

class DisplayInterface final : public lynutils::DisplayInterface {
public:
    void zd_ViewDisplaySet(u32 view, u32 value, u32 mask) override;   // 0x6D8FE0
    void zd_ViewDisplay2Set(u32 view, u32 value, u32 mask) override;  // 0x6D9030
    void zd_ViewDisplayOnSet(u32 view, bool on) override;             // 0x6D8F80
};

// [I] The view the PC window shows: the first view (by index) the views manager sends to the TV
// (+0x16C's 0x100, the unassigned views' every display, −1, excepted) with a camera; view 0 when
// there's none (before the manager's first layout). A stand-in until the renderer's trace of the
// exe's PC composition (docs/deviations.md T82)
size_t windowView();

}  // namespace cam
