#pragma once

// The light culling's types (Lights.mm): a light's bounding volume and the tiled culling's constants.

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Render/Metal/GpuTypes.h"
#include "K3D/Textures.h"
#include "K3D/Scene.h"
#include "Particles/ParticleSystem.h"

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
    Gear::Vec3 min, max;  // sphere: min is the centre
    f32 radius = 0;  // sphere
};

// zd/lighting/lightCulling.metal
struct LightCullUniforms {
    f32 proj[4];
    f32 viewport[4];
    u32 counts[4];
};

constexpr u32 kLightTileSize = 16;

constexpr u32 kMaxCulledLights = 1024;

}  // namespace detail
}  // namespace Host::Render
