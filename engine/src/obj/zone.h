#pragma once

#include "core/math.h"
#include "res/resource.h"

// Event zones (.zde, tag ZDE, version 7): object component class 19, a sphere or a box in the
// object's local space. Sound kits test their activator against one (SNK play mode 1), and
// scripts use them as triggers. Loader 0x80B220. Format notes: docs/formats/sound.md.
namespace obj {

constexpr u32 kComponentZone = 19;

struct Zone {
    u32 config = 0;          // bitfield (config)
    u8 shape = 0;            // 0 sphere, 1..3 box
    u32 designFlags = 0;     // m_designFlagsInit
    u32 configIndex = 0;     // m_configIndex (5 = "Sound" in default.cfg ZDE_Config_05)
    f32 radius = 0;          // sphere
    core::Vec3 min, max;     // box: t_Min, t_Max
    core::Vec3 center;       // t_Center

    // Whether a world-space point is inside, for a zone carried by an object at `objectWorld`.
    // The inside test is the zone's virtual +0x94 (not traced): the point is taken into the
    // object's local space and tested against the sphere or the box.
    bool contains(const core::Mat4& objectWorld, core::Vec3 point) const;
};

Zone parseZone(const res::Resource& resource);  // throws core::LoadError

}  // namespace obj
