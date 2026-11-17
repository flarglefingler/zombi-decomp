#pragma once

#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "K3D/ObjectVolume.h"

// The particle system's volume (component class 10, the PAR modifier's vt+0x4C, 0x7E9BE0: the
// modifier's +0xD0, the volume object its render item, the modifier's +0x40, shares with the object,
// docs/formats/world.md, Placing objects; docs/formats/vfx.md, The volume).
//
// The item keeps a box (at its +0x184: centre, min, max; the modifier's +0x1C4) which 0x538730 makes
// from its emitters, the union of their .pam boxes carried by the elements' transforms, and the
// preparation pass (vt+0x3C, 0x7E9B60: 0x7596F0 -> 0x538730, then 0x538C70) hands it to the
// volume object (vt+4, 0xB6FCC0 -> 0xB6FBC0). The volume object is made at the item's creation
// (0xB6EF90) as a box of no size at the origin, so until the first preparation an object that gives
// it is placed by its position.
//
// Was: ParticleVolume.h / ParticleVolume.cpp (the files keep their names). Not merged with ParticleModifier:
// ParticleSystem.h includes this header and ParticleModifier.h includes ParticleSystem.h (an include cycle). Built
// with -ffp-contract=off: its functions stay whole.
namespace LyN::Particles {

// What 0x538730 reads of one emitter: the sub-system's +0x28 (0x7598A0: its list's entry, null for an
// empty slot or one whose .pam isn't loaded), the element's transform block at its +0x184 (0x7EA170
// reads it into the sub-system's +0x1AC: the first matrix's three rows, +0x184 / +0x194 / +0x1A4,
// and the translation at +0x204) and the .pam's box (+0x24 and +0x30).
struct VolumeEmitter {
    f32 rows[3][3] = {};
    Gear::Vec3 translation;
    Gear::Vec3 lo, hi;
};

// The item's box, object space (the item's +0x190 min and +0x19C max)
struct ParticleBox {
    Gear::Vec3 lo, hi;
};

// 0x538730 for an item with `slotCount` slots (the list +0x160 of that many pointers, +0x158) and
// the emitters of the non-null ones in slot order. No list (no slot): the item's own unit box
// (0xB770C0, -1 to 1; no shipped .par has no slot: tools/data_census.py particles). Otherwise the
// box starts at 0x7F7FFFF8 / 0xFF7FFFF8 and takes each emitter's eight corners (their sums
// accumulated in the order x, y, z of the rows, then the translation), a comparison of the
// difference with 0 each (so an emitter's corners are kept as the exe's SSE code compares them).
ParticleBox itemBox(size_t slotCount, const std::vector<VolumeEmitter>& emitters);

// The volume object's content once the item has handed it its box (0x538C70: vt+4 with the item's box,
// 0xB6FCC0 -> 0xB6FBC0: centre = (min + max) * 0.5, half = max - centre, both in single precision)
LyN::K3D::ObjectVolume boxVolume(const ParticleBox& box);

// The volume object as 0xB6EF90 makes it, before any preparation: a box of no size at the origin
// (centre (0, 0, 0, 1), half (0, 0, 0, 1) as the exe's vec4s hold them)
LyN::K3D::ObjectVolume initialVolume();

// A .par's item box and its header flags, as the preparation pass would hand the volume (the file's
// elements with a loadable .pam: the slots' list, 0x7598A0). The header's bit 0 is the modifier's
// apply flag, with which (the modifier flags having 0x2002, 0x63D8B0) the pass calls vt+0x3C.
struct ParticleVolumeData {
    ParticleBox box;
    u32 modifierFlags = 0;
    size_t slots = 0;       // the .par's sub-system slots
    size_t emitters = 0;    // those with a loaded .pam
};

// Reads the .par and its .pam files. Throws core::LoadError for a .par that can't be read; a .pam
// that can't be read is a null slot, as a sub-system whose .pam didn't load is (0x7598A0).
ParticleVolumeData particleVolumeData(const LyN::BigFile::Library& library, u32 parKey);

}  // namespace LyN::Particles
