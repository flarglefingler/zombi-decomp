#pragma once

#include "Gear/Core/Types.h"

namespace LyN::Navigation {
class Implementation;
}

namespace tools {
void navigationListing(LyN::Navigation::Implementation& navigation, u32 frame, f32 dt);
}
