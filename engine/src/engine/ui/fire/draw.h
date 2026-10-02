#pragma once

// A player's display list drawn through a render device: each object depth by depth, its matrix
// and colour transform concatenated down from the root, masks around the depths they clip, shapes
// as their tessellated fills, text fields as glyph quads from the font atlases.
#include "fire/swf/records.h"

namespace fire {

class Player;
class RenderDevice;

void drawPlayer(Player& player, RenderDevice& device);

// The stage (twips) to the display's pixels (0xADF8F0): scaled to fit, centred (showAll), the
// translation floored to a whole pixel
Matrix stageMatrix(const Rect& stage, u32 width, u32 height);

}  // namespace fire
