#pragma once

#include <vector>

#include "Gear/Math/Math.h"

// A view's draw lists and the order the exe sorts them in (docs/formats/render_order.md, 3): the
// G-buffer list (view +0x10, front to back), the transparency list (+0xEB0, back to front) and the
// others of 0x4A9C40 all go through one sort, 0x4A9F40, which keys each item (0x4D10D0) and sorts the
// keys with 0x4A6BA0. The functions here are those two steps; the lists' contents (an item is a
// render instance: all its draw records are drawn together, 0x480EF0) are the renderer's.
namespace LyN::K3D {

// 0x4D10D0 (the render instance's vt+0x2C) after the item's depth is known: the depth's float bits
// shifted right three, with the item's ZList (+0x92) in the top three bits. A depth behind the
// camera is negative, its sign bit lands in bit 28, so such an item sorts after every item of its
// ZList in front of the camera, whatever the list's direction.
u32 renderListKey(f32 depth, u8 zList);

// The depth 0x4D10D0 keys: the item's centre along the view axis, `x * m02 + y * m12 + z * m22 + m32`
// in the exe's order of operations (the view matrix's third column: the camera's forward axis and the
// translation -dot(position, forward)); for a back-to-front list (the list's sign field +0x14 below
// zero) `2 * far - depth` (0x4A9F40: `far` is the camera's +0x11C times 2.0, DAT_00D250D8).
f32 renderListDepth(Gear::Vec3 centre, Gear::Vec3 forward, f32 translation, bool backToFront, f32 farTwice);

// 0x4A6BA0 over keys in collection order: the entries' order after the sort, as indices into
// `keys`. Fewer than 60 entries go through the exchange sort 0x4A6C30 (each entry in turn against
// every later one, swapped when the later key is smaller: the later of two equal keys can end up
// first); 60 or more through the four-pass byte radix sort 0x4A7860 / 0x4A7790 / 0x4A7930 /
// 0x4A7A00 (stable: equal keys keep their order).
std::vector<u32> renderListSort(const std::vector<u32>& keys);

}  // namespace LyN::K3D
