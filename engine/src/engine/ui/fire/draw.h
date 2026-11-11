#pragma once

// A player's display list drawn through a render device: each object depth by depth, its matrix
// and colour transform concatenated down from the root, masks around the depths they clip, shapes
// as their tessellated fills, text fields as glyph quads from the font atlases.
#include "fire/swf/records.h"

namespace fire {

class Player;
class RenderDevice;

void drawPlayer(Player& player, RenderDevice& device);

// How many masks the draws met by what they put in the stencil (docs/formats/fire.md 8.8): no
// record (a clip without children), an empty record (children, nothing to draw), or shapes; the
// regression's coverage counts (zd_fire --masks)
struct MaskCoverage {
    u64 count[3] = {};
};
MaskCoverage& maskCoverage();

// The stage (twips) to the display's pixels (0xADF8F0): scaled to fit, centred (showAll), the
// translation floored to a whole pixel
Matrix stageMatrix(const Rect& stage, u32 width, u32 height);

}  // namespace fire
