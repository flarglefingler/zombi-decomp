#pragma once

namespace scr {
class Registry;
}

// CAM's script natives, which 0x657520 registers beside the SCR keywords: their stack wrappers
// over the viewports (Camera/View.h)
namespace LyN::Camera {

void scrRegister(scr::Registry& registry);

}  // namespace LyN::Camera
