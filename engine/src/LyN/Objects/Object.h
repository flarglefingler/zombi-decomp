#pragma once

#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// Object (header): what the .obj file of a game object holds, and the prefab group a component can name.
//   Object           an .obj (tag OBJ_, version 12): control flags, ranks, sectors, its transform and the references
//                    to its components (their role is the class id the kComponent* constants name)
//   Transform        the 0x90-byte transform block inside it
//   parse            the loader of an .obj (zd_OBJ_Load, 0x6E9850)
//   Group            a prefab group (.igr, tag GRP; component class 4): the objects it lists (0x7E0D40)
//   parseGroup       the loader of a .igr
//   GroupModifier    the class-4 modifier of an object: the members' activity follows the group's flags (0x7E0B40)
// Was: object.h (Object, Transform), group.h (Group) and group_modifier.h (GroupModifier).
// Specified in docs/formats/world.md.

namespace LyN::Objects {

struct ObjectRef;

// Game objects (.obj, tag OBJ_, version 12). Field order follows the engine's loader
// zd_OBJ_Load (0x6E9850); original serializer labels are in the comments.
// Format notes: docs/formats/world.md, tools/zombi/obj.py.
// The control flags of the file (mu32_ControlFlags):
constexpr u32 kControlApplyInit = 0x4;           // applied from load (0x632250 sets 0x8 from it)
constexpr u32 kControlRenderInit = 0x10;         // rendered from load (0x6322AC)
constexpr u32 kControlActiveInit = 0x20000;      // active whatever its sectors (0x632250 sets 0x40000 from it)
constexpr u32 kControlSectoByCenter = 0x800000;  // placed by its volume's centre (0x63E1E0)

// The component classes an object's references name (the reference's role), with the file they load
constexpr u32 kComponentVisual = 3;         // reference role: .vii visual instance
constexpr u32 kComponentGroup = 4;          // reference role: .igr prefab group (Objects/Object.h)
constexpr u32 kComponentLight = 9;          // reference role: .lig light
constexpr u32 kComponentParticles = 10;     // reference role: .par particle system (Particles/ParticleDefinitions.h)
constexpr u32 kComponentEvents = 13;        // reference role: .eve event tracks (Events/EventModifier.h)
constexpr u32 kComponentZone = 19;          // reference role: .zde zone (Zones/Zone.h)
constexpr u32 kComponentCollision = 20;     // reference role: .coi collision object (CollisionObject/COB.h)
constexpr u32 kComponentDynamics = 21;      // reference role: .dyn character controller (Dynamics/Dyn.h)
constexpr u32 kComponentTrail = 39;         // reference role: .trg XMen trail (K3D/EffectModifier.h)
constexpr u32 kComponentRenderParams = 40;  // reference role: .rdp render-parameter volume
constexpr u32 kComponentMotion = 68;        // reference role: .mtn MOTION rigid bodies (Motion/MotionSetup/File.h)
constexpr u32 kComponentAi = 69;            // reference role: .ai gamecode instance (the object is script-driven)
constexpr u32 kComponentLensFlare = 83;     // reference role: .lns lens flare

// The engine's 0x90-byte transform block (zd_Transform_Serialize, 0x51A400).
struct Transform {
    f32 transform[16];       // _data.getTransform(): rows are local axes including scale
    f32 rotation[16];        // _data.getRotation(): same without scale
    Gear::Vec3 translation;  // _data.getTranslation()
    u32 flags = 0;           // +0x8C: 1 when scaled

    Gear::Mat4 matrix() const { return Gear::Mat4::fromRowAxes(transform, translation); }
};

struct Object {
    u32 controlFlags = 0;               // mu32_ControlFlags (obj+0x14)
    u32 customBitsInit = 0;             // mu32_CustomBitsInit (obj+0x1C)
    u32 specialFlags = 0;               // mu32_SpecialFlags
    u8 specialObject = 0;               // mu8_SpecialObject
    u8 dynamicState = 0;                // mu8_DynamicState (obj+0x4D)
    u8 sectoMask = 0;                   // mu8_SectoMask (obj+0x4E)
    std::vector<u16> sectoExceptions;   // mpi16_SectoExceptionTab
    u16 listFlagInit = 0;               // m_ListFlagInit (obj+0x50)
    u32 prefabGroup = 0;                // mh_Prefab_Grp
    u32 prefabOriginal = 0;             // mh_Prefab_OriginalObj
    u32 layerId = 0;                    // mu32_LayerID
    u8 applyPrio = 0;                   // mu8_ApplyPrio (obj+0x24)
    u8 applyAlwaysPrio = 0;             // mu8_ApplyAlwaysPrio (obj+0x25)
    u32 colorTrace = 0;                 // mu32_ColorTrace
    u32 numTrace = 0;                   // mu32_NumTrace
    f32 sizeTrace = 0;                  // mf32_SizeTrace
    u8 navmeshLayerMask = 0;            // mu8_generateNavmeshLayerMask
    u16 secto[8] = {};                  // mau16_Secto (obj+0x3C)
    Transform transform;
    u32 fatherKey = 0;                  // m_ref.m_key, when the object has a parent
    u32 hierarchyFlags = 0;             // mpt_Hierarchy->u32_Flags
    u32 componentCount = 0;             // u32_Nb
    std::vector<LyN::Resource::Ref> refs;  // components: role = component class ID

    const LyN::Resource::Ref* component(u32 role) const;                // the first component of a class
    std::vector<const LyN::Resource::Ref*> components(u32 role) const;  // all of them (e.g. several visuals)
};

Object parse(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Prefab groups (.igr, tag GRP): an object carries one as component class 4. The group lists
// member objects that no world lists; the game loads them with the object loader, in world
// space (GRP loader 0x7E0D40, members through zd_OBJ_LoadCallback 0x6E9740). Members can be
// groups themselves. Format notes: docs/formats/world.md.
struct Group {
    u32 flags = 0;
    struct Member {
        u32 key = 0;  // .obj
        u32 flag = 0;
    };

    std::vector<Member> members;
    std::string name;        // char[0x40]
    u32 prefabRevision = 0;  // po_New->mu32_Prefab_Revision (version 2)
};

Group parseGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

// GRP, component 4. Object +0x60 points to the containing modifier;
// this membership controls activity, independently of the transform father.
class GroupModifier final : public Modifier {
public:
    GroupModifier(u32 fileKey, u32 objectKey, Group group);
    ~GroupModifier() override;
    void enterWorld() override;
    void init() override;
    void applyChanged(bool applies, bool flag) override;
    void renderChanged(bool render) override;
    void stateChange(u32 changes) override;
    void viewportVisibilitySet(u32 value, u32 mask) override;

private:
    Group group_;
    std::vector<ObjectRef*> members_;
};

}  // namespace LyN::Objects
