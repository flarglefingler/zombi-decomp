#pragma once

#include "Gear/Core/Types.h"

namespace navigation {
class Implementation;
}

namespace tools {
void navigationListing(navigation::Implementation& navigation, u32 frame, f32 dt);
}
