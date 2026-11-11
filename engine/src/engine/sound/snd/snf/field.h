#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/math.h"
#include "k3d/visual/visual.h"
#include "res/resource.h"

// Sound fields (.snf, tag SNF, version 10): object component class 23. A flat area mesh
// (.geo) split into named rooms ("areas") and doors ("binds"), in two layers: layer 0 picks
// the room's ambience loop from one bank, layer 1 its mix / reverb snapshot (.smx) from
// another. An area's UID is its item index in the layer's bank. Each triangle of the mesh
// carries the area UID of both layers. Loaders 0x7A48D0 (tail) and 0x835360 (layers);
// binds 0x84BAD0 with their shape data 0x859860. Format notes: docs/formats/sound.md.
namespace snd {

constexpr u32 kComponentSoundField = 23;

struct SoundField {
    // A door between areas: a quad (vects) with a transition zone extruded on each side
    // (depths), and a bounding box. Bind shape classes by type (0x835C40): 2 is a door quad
    // (vtable 0xCB16D0), 7 another shape (6 depths).
    struct Bind {
        u32 uid = 0;              // u_UID (0x8000xxxx)
        std::string name;         // "Door1"
        u32 sharedSlot = 0;       // u_sharedASlotTag: the layer-0 bind borrows the shape of the
                                  // layer-1 bind with the same tag
        bool hasShape = false;
        u32 type = 0;             // m_loadedBindType
        u32 transitionFlag = 0;   // mu_TransitionFlag
        std::vector<core::Vec3> vects;   // mu_VectCount x 2 points
        std::vector<f32> depths;         // tag 4 (+0x38): transition depth per quad corner
        std::vector<f32> angles;         // tag 5 (+0x40)
        std::vector<u32> curves;         // tag 6 (+0x18): optional per-side volume curves
        core::Vec3 boxMin, boxMax, boxCenter;  // tag 7: bounding box (FUN_006DDF80 tests it in 2D)
        u32 aslotVersion = 0;     // 0x859860's u32 aslotVersion (6..9)
        f32 midFraction[2] = {0.5f, 0.5f};  // tag 9 (+0x48, +0x4C; 0x779210 gives 0.5): where the mid-line of a
                                  // type 6 / 7 shape starts on its two faces' sides
        // Derived at load (finishBindShape, bind_progress.cpp): what the exe computes once the shape is
        // read. vects[4], vects[5] of a type 6 / 7 shape are rewritten into its mid-line.
        f32 corner[4] = {0, 0, 0, 0};    // +0x50..+0x5C (types 6, 7): the progression at each face corner
        core::Vec3 apex[6];              // type 7 +0x90..: per face the along-start, apex and along-end points
    };
    struct Area {
        u32 uid = 0;              // = the item index in the layer's bank
        std::string name;         // "Hall", "Toilets"...
    };
    struct Layer {
        std::vector<Bind> binds;
        std::vector<Area> areas;
        std::vector<u32> sortedBinds;  // m_sortedBindIndex: the order binds are tested in
    };

    u32 dataVersion = 0;          // "version" (3)
    u32 linkNewBinds = 0;
    Layer layers[2];
    u32 meshKey = 0;              // the area mesh (.geo)
    f32 matrix[16] = {};
    core::Vec3 offset;
    u32 banks[2] = {};            // [0] ambience bank (.snk of sets), [1] mix bank (.snk of .smx)
    f32 activatorZ = 0;           // +0xA3 (not identified)
    u32 flags = 0;                // m_snfFlags: bit 1 stops the ambience outside every area
    f32 rayDepth = 0;             // +0xA4: the area ray goes down (0, 0, -depth) from the listener

    const Bind* shapeOf(u32 layer, const Bind& b) const;  // the bind's own shape or the shared one
};

SoundField parseSoundField(const res::Resource& resource);  // throws core::LoadError

// The area mesh in the field's local space, with each triangle's area UIDs.
class AreaMesh {
public:
    explicit AreaMesh(const k3d::GeometricMesh& mesh);

    struct Hit {
        u16 area[2] = {};  // UID per layer
        f32 z = 0;         // height of the hit
    };
    // The first triangle below `p` within `depth` (the ray 0x6DD790 casts), or nullopt.
    std::optional<Hit> below(core::Vec3 p, f32 depth) const;
    size_t triangleCount() const { return tris_.size(); }

private:
    struct Tri {
        core::Vec3 a, b, c;
        u32 tag = 0;
        f32 minX, minY, maxX, maxY;
    };
    std::vector<Tri> tris_;
};

}  // namespace snd
