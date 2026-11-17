#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"

// An object's bounding volume (ObjectVolume) and its placement in the sectors (placeObject), as the engine makes them
// when it places an object (0x63DB30 with flag 4, 0x63E1E0).
//   ObjectVolume       a sphere, a box, a cone or an infinite volume, in the object's space; the volumes of an
//                      object's components merged by objectVolume() (visuals, lights, lens flares, occluders,
//                      effects, particle systems).
//   coneBox, worldBox, volumeCenter   the volume in the world, as the sector tree's tests take it.
//   SectorPlacement    the sectors an object's volume (or its position) falls in.
// Was: object_volume.h / object_volume.cpp (one class: the file only keeps its name).
// Docs: docs/formats/world.md (Placing objects), docs/formats/vfx.md (the particle systems' volume),
// docs/engine.md (K3D).

namespace LyN::K3D {

class Assets;
struct LensFlare;
struct Light;

}  // namespace LyN::K3D

namespace LyN::Objects {
struct Object;
}

// An object's bounding volume and its placement in the sectors (0x63DB30 with flag 4, 0x63E1E0):
// what the scene's assembly places the level's objects with (K3D/Scene.h), and what the engine's
// world places a level object it runs with when it moves (World/Objects.h), so that both agree.
namespace LyN::K3D {

// An object's bounding volume for placing it in sectors (0x63DB30 with flag 4): its components'
// volumes (vt+0x4C), the first as it is, two or more as one box around their boxes (vt+0x2C,
// 0xB6ECF0). A visual gives its geometry's volume (the visual instance's +0x60, shared with the
// visual's +0x10: the box stored in the .geo for nearly every mesh; RenderMesh::volume), a light
// its volume (0x506800), a lens flare its file's box, an occluder its polygon's box, a particle system the
// box of its emitters (Particles/ParticleVolume.h). The effect's, trail's and FIRe's volumes aren't traced.
struct ObjectVolume {
    enum class Kind { None, Sphere, Box, Cone, Infinite } kind = Kind::None;
    Gear::Vec3 center;  // object space
    Gear::Vec3 half;    // box; a sphere's radius is half.x
    f32 far = 0;        // cone: along the object's Y axis
    f32 angle = 0;
    bool merged = false;

    // The object-space box around the volume (vt+0x2C).
    void box(Gear::Vec3& boxMin, Gear::Vec3& boxMax) const;
    void add(const ObjectVolume& other);
};

// A cone's world box as the forward light pick computes it (0xB797B0; Render/Metal/Lights.mm coneBounds):
// the apex and the discs at far·cos(a) and far along the axis.
WorldBox coneBox(Gear::Vec3 apex, Gear::Vec3 axis, f32 length, f32 angle);

// A volume object as 0xB6EF90 makes it, which the particle item (0x4DC540) and the effect and trail items (0x4DAB10,
// 0x4DCCE0) each make for themselves: a box of no size at the origin (its +0x10 and +0x20 both (0, 0, 0, 1)), until
// the item's update hands it a box (the particle item's, in the preparation pass, 0x7E9B60; the effect's, in the render's
// update, 0x4DB480, after the object's first placement)
ObjectVolume volumeObjectAsMade();

// The volume's centre in the world (vt+0x10: a sphere's or box's centre moved by the matrix,
// 0xB66800; a cone's apex plus half its length along the (scaled) Y axis, 0xB787B0).
Gear::Vec3 volumeCenter(const ObjectVolume& volume, const Gear::Mat4& matrix);

// The world box of an object's volume (sphere: centre moved, radius unscaled, 0xB668D0; box:
// |M| x half-size, 0xB705D0, with its axes for the tree's plane tests).
WorldBox worldBox(const ObjectVolume& volume, const Gear::Mat4& matrix);

// A lens flare's volume (component class 83, vt+0x4C 0x76D370: the modifier's render instance's +0x60, the
// box 0x8342A0 fills from the file's two vec3, object space)
ObjectVolume lensFlareVolume(const LensFlare& flare);

// A light's volume (0x506800) in the object's space: omni and direct lights a sphere of the far
// radius (0x50A650), spots a cone (0xB781C0), box environment lights a box (the far box, taken as
// its half-size), spheric ones a sphere, types 2 and 8 an infinite volume (0x50A3D0). The other
// types aren't drawn.
ObjectVolume lightVolume(const Light& light);

// The object's volume from its components (its visuals', lights', lens flares', occluders' and particle systems'
// volumes, in reference order). `prepared`: the object pass has prepared the object's particle system by the object's
// placement (0x63B9C0 -> 0x63D8B0: its object applied, 0x602FE0, and its .par with the apply bit), so that the
// system's volume is its item's box (Particles/ParticleVolume.h); else it is the volume object as made, a point at the
// origin. Which objects the pass has prepared at their first flush is the scene's (BuildActivity, K3D/Scene.h).
ObjectVolume objectVolume(Assets& assets, const LyN::Objects::Object& object, bool prepared = false);

// 0x63E1E0 for an object at `world`: with its secto mask, the sectors its volume overlaps, or its
// position when the volume gives none; with control flag 0x800000 (obj::kControlSectoByCenter) the
// sectors holding the volume's centre (vt+0x10: a sphere's or box's centre moved by the matrix,
// 0xB66800; a cone's apex plus half its length along the (scaled) Y axis, 0xB787B0). `point` gets
// what was queried (the point, or the box when it's placed by its volume), `outside` whether no
// sector held it. Without sectors and exceptions, sector 0.
struct SectorPlacement {
    SectorList sectors;
    Gear::Vec3 point;
    bool outside = false;
    bool infinite = false;
    bool hasVolume = false;
    bool byCenter = false;
    WorldBox box;
};

SectorPlacement placeObject(const SectorSystem& sectors, const ObjectVolume& volume, u32 controlFlags, u8 sectoMask,
                            const std::vector<u16>& exceptions, const Gear::Mat4& world);

}  // namespace LyN::K3D
