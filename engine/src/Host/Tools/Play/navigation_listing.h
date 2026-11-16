#pragma once

#include "Gear/types.h"

namespace navigation {
class Implementation;
}

namespace tools {
void navigationListing(navigation::Implementation& navigation, u32 frame, f32 dt);
}
