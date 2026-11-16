#pragma once

namespace Host::Tools {

// zd_dump --check-view-pointer: in letterboxed and pillarboxed windows, a cursor on a row (or column) of
// the game's viewport (k3d::displayViewport, 0x48D2D0) reads as that row's fraction through the IO's
// pointer (io::pointerInWindow, 0x45EB30), which is what the menus' hit tests and the STR cursor take,
// to within the pixel their two roundings can differ by (docs/formats/postprocess.md, The game's viewport)
int viewPointerCheck();

}  // namespace Host::Tools
