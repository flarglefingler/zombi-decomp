#pragma once

namespace Host::Tools {
// zd_physics --motion-ignore-check: the pairs a body ignores while it overlaps (0x726080: a body
// with the .mtn flag 0x800 that leaves keyframed or switches its collision detection on, the
// bodies its box meets kept apart from it; the post-frame's step 12, 0x72A600, letting them go once
// their boxes part) in a MOTION world of the manager's classes.
int motionIgnoreCheck();
}  // namespace Host::Tools
