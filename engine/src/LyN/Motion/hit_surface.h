#pragma once

#include <memory>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::BigFile {
class Library;
}

// A query hit's surface and game material, as the engine's hit reads them from the body and shape
// it hit (docs/formats/motion.md 3.1): the surface (hit vt+0xC 0x7347D0 -> 0x645540) is a mesh
// shape's triangle's element's material in the MOTION component's .mat (the element found by
// walking the .geo's elements' triangle counts, 0x6456A0; its u16 at +4 the .mat's slot, 0x6457C0;
// the slot's .mta +0x20, its sound id: 0 past the list or for an empty slot), the shape's own
// sound material (+0x14) for another shape; the game material (hit vt+0x10 0x7346F0 -> 0x645210)
// is a mesh shape's triangle's layer-0 id in the .geo's per-triangle game materials (+0x8C,
// 0x645280: 0 without them), the shape's own (+0x10) for another.
namespace LyN::Motion {

class PhysicsBody;

// 0x645540: the surface of `body`'s shape entry `entry` at `triangle` (the hit's original triangle
// index, or −1)
u32 hitSurface(PhysicsBody& body, u32 entry, u32 triangle);

// 0x645210 (0x645280 for a mesh)
u32 hitGameMaterial(PhysicsBody& body, u32 entry, u32 triangle);

// A .mat's materials' sound ids by slot (each .mta's +0x20, MAT_SoundTypeIdGet; 0 for an empty
// slot or a material not read), loaded once per key; null when the .mat can't be read
std::shared_ptr<const std::vector<u32>> loadSurfaceSounds(const LyN::BigFile::Library& library, u32 matKey);

}  // namespace LyN::Motion
