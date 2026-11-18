#pragma once

#include "Gear/Types.h"

namespace LyN::Navigation {
class Implementation;
}

namespace Host::Tools {

// ZOMBI --headless --nav-actors: prints, for the frame `frameNumber` (`dt` seconds a frame), the navigation meshes of
// the actors: their frames, the projection of their first triangle's centre and a short path across it
void navigationListing(LyN::Navigation::Implementation& navigation, u32 frameNumber, f32 dt);

}  // namespace Host::Tools
