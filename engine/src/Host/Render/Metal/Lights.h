#pragma once

// The light culling's types, used by Lights.mm and the passes that read what it makes: a light's bounding volume (what
// the forward pick tests a draw against), the constant block of the tiled culling compute pass (it must match
// shaders/zd/lighting/lightCulling.metal) and that pass's tile size and per-frame light limit.

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/VolumeTest.h"

namespace Host::Render {
namespace detail {

// A light's bounding volume (0x506800), which the forward pick (0x4CF280) tests against a draw's
// bounding sphere: an omni light's is a sphere of its far radius (0x50A650, the raw t_Far, not
// the shader's max(near + 0.0001, far)); a spot's is a cone of its far radius and outer
// half-angle along its direction (class 0xD0E3E0, set by 0xB781C0), tested as the cone's world
// box (0xB797B0): the apex, a disc of radius far·sin(a) at far·cos(a) along the axis and a disc
// of radius far·sin(a) − (far − far·cos(a)) / tan(a) at far, each disc spanning radius ×
// |axis × e_i| along world axis i.
struct LightBounds {
    bool box = false;  // spot: the cone's world box; omni: a sphere
    Gear::Vec3 min;    // sphere: min is the centre
    Gear::Vec3 max;
    f32 radius = 0;  // sphere

    // A spot's volume class as the view's collection tests it (0xB79080: the apex and the two discs against the
    // volume's planes, the far distance and the plane groups; K3D/VolumeTest.h), under the matrix its object's axis and
    // position make. The scene's lights keep only the object's normalized Y axis, so the matrix's scale is taken as 1 [I].
    LyN::K3D::CullVolume volume;
};

// zd/lighting/lightCulling.metal
struct LightCullUniforms {
    f32 proj[4];
    f32 viewport[4];
    u32 counts[4];
};

constexpr u32 kLightTileSize = 16;  // the culling's screen tiles: this many pixels square

constexpr u32 kMaxCulledLights = 1024;  // the lights of a frame that the culling and the deferred pass keep

}  // namespace detail
}  // namespace Host::Render
