#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Visual/Visual.h"
#include "Resource/ResourceContainer.h"
#include "Abi/SoundInterfaces.h"

// Sound fields: the .snf resource and the engine's interface to the gamecode (the doors).
//   SoundField (parseSoundField)  a sound field resource: two layers of named areas (rooms) and binds
//                                 (doors), the area mesh they are cut from and the banks they play.
//   BindTreeNode, PerimeterRecord the bind-space tree and the position memory of a perimeter shape.
//   SnfInterface                  the engine's snf::Interface (Abi/SoundInterfaces.h) the gamecode's doors call.
// The run-time state of a loaded field is in FieldRuntime.h (it needs SoundWorld.h, which includes this file).
// Was: Field.h / Field.cpp (the resource, its binds and its parser), GlobalSnf.cpp (the global field manager),
// SnfInterface.h / SnfInterface.cpp (the engine's snf::Interface).
// Specified in docs/formats/sound.md (Sound fields).

namespace LyN::Sound {

class SoundWorld;

// Sound fields (.snf, tag SNF, version 10): object component class 23. A flat area mesh
// (.geo) split into named rooms ("areas") and doors ("binds"), in two layers: layer 0 picks
// the room's ambience loop from one bank, layer 1 its mix / reverb snapshot (.smx) from
// another. An area's UID is its item index in the layer's bank. Each triangle of the mesh
// carries the area UID of both layers. Loaders 0x7A48D0 (tail) and 0x835360 (layers);
// binds 0x84BAD0 with their shape data 0x859860. Format notes: docs/formats/sound.md.
constexpr u32 kComponentSoundField = 23;

// A node of a type 4 (perimeter) shape's bind-space tree (tag 1 of the shape stream: 0x835F40 reads it into
// the 0x30-byte nodes 0x835E00 makes): a box (0x548740: +0x0C min, +0x18 max, +0x00 centre), the polygon's
// vertex indices the node covers (+0x2C: a u16 count and the indices; none when the count is 0) and up to
// two children (+0x24, +0x28). The shape's inside test (0x852460) descends it to the few edges to test.
struct BindTreeNode {
    Gear::Vec3 min, max, center;
    std::vector<u16> vertices;
    std::shared_ptr<const BindTreeNode> child[2];
};

// What a type 4 shape remembers of a position it was asked about (the 0x18-byte records of the ring of
// eight at +0x90; 0x851260 steps to the next one): the inside test (0x852460) writes where it found the
// position, the progression (0x8512A0) looks it up by x and y. kind 1: within the depth of an edge of the
// polygon, 2: within it of a vertex, 3: neither (the constructor's value, 0x850AA0).
struct PerimeterRecord {
    f32 x = 0, y = 0;
    u32 kind = 3;
    u32 index = 0;                       // the position in the node's vertex list the match was found at
    const BindTreeNode* node = nullptr;  // the leaf whose list it is
};

struct SoundField {
    // A door between areas: a quad (vects) with a transition zone extruded on each side
    // (depths), and a bounding box. Bind shape classes by type (0x835C40): 2 is a door quad
    // (vtable 0xCB16D0), 7 another shape (6 depths).
    struct Bind {
        // The size of the ring of position records a type 4 shape keeps (+0x90..+0x150: eight of 0x18 bytes).
        static constexpr size_t kRecordCount = 8;

        u32 uid = 0;                    // u_UID (0x8000xxxx)
        std::string name;               // "Door1"
        u32 sharedSlot = 0;             // u_sharedASlotTag: the layer-0 bind borrows the shape of the
                                        // layer-1 bind with the same tag
        bool hasShape = false;
        u32 type = 0;                   // m_loadedBindType
        u32 transitionFlag = 0;         // mu_TransitionFlag
        std::vector<Gear::Vec3> vects;  // mu_VectCount x 2 points
        std::vector<f32> depths;        // tag 4 (+0x38): transition depth per quad corner
        std::vector<f32> angles;        // tag 5 (+0x40)
        std::vector<u32> curves;        // tag 6 (+0x18): optional per-side volume curves
        Gear::Vec3 boxMin, boxMax, boxCenter;  // tag 7: bounding box (FUN_006DDF80 tests it in 2D)
        u32 aslotVersion = 0;           // 0x859860's u32 aslotVersion (6..9)
        f32 midFraction[2] = {0.5f, 0.5f};  // tag 9 (+0x48, +0x4C; 0x779210 gives 0.5): where the mid-line of a
                                            // type 6 / 7 shape starts on its two faces' sides

        // Derived at load (finishBindShape, BindProgress.cpp): what the exe computes once the shape is
        // read. vects[4], vects[5] of a type 6 / 7 shape are rewritten into its mid-line.
        f32 corner[4] = {0, 0, 0, 0};  // +0x50..+0x5C (types 6, 7): the progression at each face corner
        Gear::Vec3 apex[6];            // type 7 +0x90..: per face the along-start, apex and along-end points

        // Type 4 (a perimeter): the polygon is the first `count` of the vects (the loader reads 2 x count points
        // and keeps them all), tag 1's bind-space tree (+0x88) and the ring of records (+0x90.., the cursor at
        // +0x150) its inside test and progression share. The ring is the shape's state, written by const
        // queries as the exe's are; a field is updated from one thread.
        std::shared_ptr<const BindTreeNode> tree;
        mutable PerimeterRecord records[kRecordCount];
        mutable u32 recordCursor = 0;
    };

    struct Area {
        u32 uid = 0;  // = the item index in the layer's bank
        std::string name;  // "Hall", "Toilets"...
    };

    struct Layer {
        std::vector<Bind> binds;
        std::vector<Area> areas;
        std::vector<u32> sortedBinds;  // m_sortedBindIndex: the order binds are tested in
    };

    u32 dataVersion = 0;  // "version" (3)
    u32 linkNewBinds = 0;
    Layer layers[2];
    u32 meshKey = 0;  // the area mesh (.geo)
    f32 matrix[16] = {};
    Gear::Vec3 offset;
    u32 banks[2] = {};  // [0] ambience bank (.snk of sets), [1] mix bank (.snk of .smx)
    f32 activatorZ = 0;  // +0xA3 (not identified)
    u32 flags = 0;  // m_snfFlags: bit 1 stops the ambience outside every area
    f32 rayDepth = 0;  // +0xA4: the area ray goes down (0, 0, -depth) from the listener

    const Bind* shapeOf(u32 layer, const Bind& bind) const;  // the bind's own shape or the shared one
};

SoundField parseSoundField(const LyN::Resource::Resource& resource);  // throws core::LoadError

// The engine's snf::Interface (Abi/SoundInterfaces.h; the exe's object at vtable 0xC90010): the binds
// of the level's sound fields, which the gamecode's doors open and close. The fields run in the
// sound world (Sound/SoundWorld.h), built from the scene; a run-time object's sound field modifier (class
// 23, kept in its list by wor::Objects) stands for the field of the scene's object of the same key.
// [I] The field's state isn't the modifier's own: the level's sound objects are still the scene's
// (docs/deviations.md T26).
class SnfInterface final : public snf::Interface {
public:
    // The sound world the fields run in; null (no sound, or the headless mode without --fields) gives no
    // field: no bind is found, none is current.
    void setWorld(SoundWorld* world) { world_ = world; }

    i32 areaCurrentGet(MDF* field, u32 layer) override;
    i32 bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) override;
    i32 bindCurrentGet(MDF* field, u32 layer) override;
    f32 progressionGet(MDF* field, u32 layer) override;
    void bindOpenSet(MDF* field, u32 layer, i32 bind, f32 level) override;
    i32 bindFind(MDF* field, u32 layer, const Gear::Vec3* point, f32 height) override;
    i32 areaFind(MDF* field, u32 layer, const Gear::Vec3* point) override;

private:
    SoundWorld* world_ = nullptr;
};

}  // namespace LyN::Sound
