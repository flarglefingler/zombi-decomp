#pragma once

namespace scr {
class Registry;
}

// CAM's script natives, which 0x657520 registers beside the SCR keywords: their stack wrappers
// over the viewports (Camera/view.h)
namespace cam {

void scrRegister(scr::Registry& registry);

}  // namespace cam
