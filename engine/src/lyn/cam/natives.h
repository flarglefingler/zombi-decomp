#pragma once

namespace scr {
class Registry;
}

// CAM's script natives, which 0x657520 registers beside the SCR keywords: their stack wrappers
// over the viewports (cam/view.h)
namespace cam {

void zd_ScrRegister(scr::Registry& registry);

}  // namespace cam
