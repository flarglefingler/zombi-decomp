#pragma once

// A player's display list drawn through a render device: each object depth by depth, its matrix
// and colour transform concatenated down from the root, masks around the depths they clip, shapes
// as their tessellated fills, text fields as glyph quads from the font atlases.
#include "FIRe/Swf/Records.h"

namespace LyN::FIRe {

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

// The stage (twips) to the display (0xADF8F0): scaled to fit, centred (showAll), the translation
// floored to a whole pixel; in quarter pixels, 16.16 (docs/formats/fire.md 8.13)
Matrix stageMatrix(const Rect& stage, u32 width, u32 height);

// the same as the device's float matrix of twips to pixels
Affine stageFit(const Rect& stage, u32 width, u32 height);

// 0x4C1620: the render device's display size by the screen ratio it was set to (K3D_RatioSet, +4): 0 the
// viewport's width and height, 1 800 x 600, 3 800 x 450, 4 800 x 500, 6 the view's target size, any
// other 512 x 512. The game's ratio is 3 (the gamecode sets it, 0x102E09A0), so FIRe lays its stage out
// on 800 x 450 display pixels whatever the window; 0x4C0800 then stretches that display over the view's
// rectangle (Host/Render/Metal/fire.mm).
void fireDisplaySize(u32 ratio, u32 viewportWidth, u32 viewportHeight, u32 targetWidth, u32 targetHeight, u32& width,
                     u32& height);

}  // namespace LyN::FIRe
