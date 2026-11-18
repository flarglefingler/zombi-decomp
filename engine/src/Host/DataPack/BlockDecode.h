#pragma once

#include <span>
#include <vector>

#include "Gear/Types.h"

// Decodes one level of a retail texture to RGBA8, the input of the mobile target's ASTC encoder
// (data-optimiser.md 7). BC1 (DXT1, with its 3-colour + transparent mode), BC2 (DXT3), BC3 (DXT5), BC4 (ATI1) and
// BC5 (ATI2) by the block layouts of the Direct3D specification, with the integer interpolation (2a + b) / 3 for BC1
// and (n a + m b) / 7 or / 5 for BC4; GPUs differ from each other in the last bit of these, and the mobile target is a
// lossy re-encode anyway (BC stays the master). A8R8G8B8, L8 and A8L8 are expanded the way the renderer swizzles them.
//   BC4, L8: luminance in R, G and B, alpha 255.  A8L8: luminance in R, G, B, alpha from A.
//   BC5: X in R, Y in G, B 0, alpha 255 (the normal map's two channels).
// Ours.

namespace Host::DataPack {

// The level's pixels as RGBA8, width x height. Throws Gear::LoadError for a format it doesn't decode or short input.
std::vector<u8> decodeTextureLevel(u8 format, u32 width, u32 height, std::span<const u8> pixels);

}  // namespace Host::DataPack
