#pragma once

#include "Gear/Types.h"

namespace LyN::Navigation {
class Implementation;
}

namespace Host::Tools {
void navigationListing(LyN::Navigation::Implementation& navigation, u32 frame, f32 dt);
}
