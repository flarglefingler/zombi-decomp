#pragma once

#include <vector>

#include "Gear/math.h"
#include "Resource/resource.h"

// Game objects (.obj, tag OBJ_, version 12). Field order follows the engine's loader
// zd_OBJ_Load (0x6E9850); original serializer labels are in the comments.
// Format notes: docs/formats/world.md, tools/zombi/obj.py.
namespace obj {

constexpr u32 kControlApplyInit = 0x4;    // mu32_ControlFlags: applied from load (0x632250 sets 0x8 from it)
constexpr u32 kControlRenderInit = 0x10;  // mu32_ControlFlags: rendered from load (0x6322AC)

// mu32_ControlFlags: active whatever its sectors (0x632250 sets 0x40000 from it)
constexpr u32 kControlActiveInit = 0x20000;
constexpr u32 kControlSectoByCenter = 0x800000;  // mu32_ControlFlags: placed by its volume's centre (0x63E1E0)
constexpr u32 kComponentVisual = 3;  // reference role: .vii visual instance
constexpr u32 kComponentGroup = 4;   // reference role: .igr prefab group (Objects/group.h)
constexpr u32 kComponentLight = 9;   // reference role: .lig light
constexpr u32 kComponentEvents = 13; // reference role: .eve event tracks (Events/event_modifier.h)
constexpr u32 kComponentCollision = 20;  // reference role: .coi collision object (CollisionObject/cob.h)
constexpr u32 kComponentDynamics = 21;   // reference role: .dyn character controller (Dynamics/dyn.h)
constexpr u32 kComponentMotion = 68;     // reference role: .mtn MOTION rigid bodies (Motion/MotionSetup/file.h)
constexpr u32 kComponentParticles = 10;  // reference role: .par particle system (Particles/par.h)
constexpr u32 kComponentTrail = 39;      // reference role: .trg XMen trail (K3D/trail.h)
constexpr u32 kComponentRenderParams = 40;  // reference role: .rdp render-parameter volume
constexpr u32 kComponentLensFlare = 83;     // reference role: .lns lens flare
constexpr u32 kComponentAi = 69;            // reference role: .ai gamecode instance (the object is script-driven)
constexpr u32 kComponentZone = 19;          // reference role: .zde zone (Zones/zone.h)

// The engine's 0x90-byte transform block (zd_Transform_Serialize, 0x51A400).
struct Transform {
    f32 transform[16];  // _data.getTransform(): rows are local axes including scale
    f32 rotation[16];   // _data.getRotation(): same without scale
    core::Vec3 translation;  // _data.getTranslation()
    u32 flags = 0;      // +0x8C: 1 when scaled

    core::Mat4 matrix() const { return core::Mat4::fromRowAxes(transform, translation); }
};

struct Object {
    u32 controlFlags = 0;       // mu32_ControlFlags (obj+0x14)
    u32 customBitsInit = 0;     // mu32_CustomBitsInit (obj+0x1C)
    u32 specialFlags = 0;       // mu32_SpecialFlags
    u8 specialObject = 0;       // mu8_SpecialObject
    u8 dynamicState = 0;        // mu8_DynamicState (obj+0x4D)
    u8 sectoMask = 0;           // mu8_SectoMask (obj+0x4E)
    std::vector<u16> sectoExceptions;  // mpi16_SectoExceptionTab
    u16 listFlagInit = 0;       // m_ListFlagInit (obj+0x50)
    u32 prefabGroup = 0;        // mh_Prefab_Grp
    u32 prefabOriginal = 0;     // mh_Prefab_OriginalObj
    u32 layerId = 0;            // mu32_LayerID
    u8 applyPrio = 0;           // mu8_ApplyPrio (obj+0x24)
    u8 applyAlwaysPrio = 0;     // mu8_ApplyAlwaysPrio (obj+0x25)
    u32 colorTrace = 0;         // mu32_ColorTrace
    u32 numTrace = 0;           // mu32_NumTrace
    f32 sizeTrace = 0;          // mf32_SizeTrace
    u8 navmeshLayerMask = 0;    // mu8_generateNavmeshLayerMask
    u16 secto[8] = {};          // mau16_Secto (obj+0x3C)
    Transform transform;
    u32 fatherKey = 0;          // m_ref.m_key, when the object has a parent
    u32 hierarchyFlags = 0;     // mpt_Hierarchy->u32_Flags
    u32 componentCount = 0;     // u32_Nb
    std::vector<res::Ref> refs; // components: role = component class ID

    const res::Ref* component(u32 role) const;              // the first component of a class
    std::vector<const res::Ref*> components(u32 role) const;  // all of them (e.g. several visuals)
};

Object parse(const res::Resource& resource);  // throws core::LoadError

}  // namespace obj
