#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "K3D/Visual/GeometricRay.h"
#include "Math/Trmatrix.h"
#include "Sound/Snf/Field.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKit.h"
#include "Sound/SoundWorld.h"

// A sound field's run-time state: the SNF modifier (class 23) as the exe keeps it, and what it does each
// frame (docs/formats/sound.md, Sound fields, Runtime). Offsets in the comments are the modifier's.
//   SoundWorld::Field  one loaded field: its mesh, frame, banks, the two layers' states and beds.
//   GlobalSnf          the global manager's pick of the field the listener is over, per layer.
//   fieldListenerUpdate, fieldCandidates, fieldUpdateAlone, layerChanged, layerUpdate, globalSnfUpdate,
//   fieldStoppedMute   the per-frame steps (Field.cpp, LayerUpdate.cpp).
// A header of its own, not merged into Field.h: it includes SoundWorld.h, which includes Field.h. Private to
// LyN/Sound (SoundWorld.cpp, SoundWorldInspect.cpp, Snf/Field.cpp, Snf/LayerUpdate.cpp and the Bind*.cpp files).
namespace LyN::Sound {

struct SoundWorld::Field {
    u32 objectKey = 0;
    u32 componentKey = 0;
    std::string name;
    SoundField field;

    // The area mesh the field casts onto (+0x40's +0x28) and the field's frame (+0x40's +0x2C, 0x835360: the file's
    // matrix and offset, the rows made orthonormal) with the inverse the exe builds each time (0x4E3CC0)
    std::unique_ptr<LyN::K3D::GeometricRay> mesh;
    LyN::Math::TrMatrix matrix, inverse;

    // What the cached element and triangle hold when there is none (the exe's -1)
    static constexpr u32 kNoRayCache = 0xFFFFFFFF;

    // The triangle the last ray hit (+0x2DC the distance, +0x2E0 the element, +0x2E4 the triangle), which the next
    // starts with (0x7A6370); a ray that misses clears it
    mutable f32 rayCachedDistance = 0;
    mutable u32 rayCachedElement = kNoRayCache;
    mutable u32 rayCachedTriangle = kNoRayCache;
    std::shared_ptr<const Bank> banks[2];

    // One of a layer's four area slots (+0x84 + 8·i: the area and the bind found there; +0x108: the
    // instance of that area's bed). Areas are held by UID (−1 for the exe's null), binds by index.
    struct Slot {
        int area = -1;
        int bind = -1;
        System::InstanceId instance = 0;
    };

    // A shape's progression block (+0x58, 0x38 bytes): the progression, the angle, four positions (world)
    struct Frame {
        f32 progression = 0;
        f32 angle = 0;
        Gear::Vec3 points[4];
    };

    // A layer's state (+0x44 + 0x118·layer)
    struct Layer {
        // The values of `state`
        static constexpr int kStateNoArea = 0;
        static constexpr int kStateArea = 1;
        static constexpr int kStateInsideBind = 2;
        static constexpr int kStateBesideBind = 3;

        int state = 0;   // +0x44: 0 no area, 1 one area, 2 inside a bind, 3 beside the bind of another field
        i32 uid = -1;    // +0x48: the area (state 1) or the bind (states 2, 3) UID
        int area = -1;   // +0x4C: the area of state 1
        int bind = -1;   // +0x50: the bind of states 2 and 3 (an index in the layer)
        int bind2 = -1;  // +0x54: the second bind of state 2 (a bind found beside the first; no global field has one)
        Frame frame[2];  // +0x58, +0x90: the first and second bind's progressions
        Slot slots[4];
        Millibel volume[4] = {0, 0, 0, 0};  // +0xA8: what each slot's bed is turned by (0x6DD4F0)
        Millibel speaker[8] = {0, 0, 0, 0, 0, 0, 0, 0};  // +0xC8: the surround speakers' volumes (0x6DCB10)
    } layers[2];

    // The open level of each bind shape a door set (+0x60 of the shape, 1 from 0x779210): by the
    // bind that carries the shape, which a layer-0 bind borrows through its slot tag
    std::map<const SoundField::Bind*, f32> open;
    f32 openOf(const SoundField::Bind* shape) const {
        const auto it = open.find(shape);
        return it == open.end() ? 1.0f : it->second;
    }

    // Instances the field stopped (+0x2CC): each update gives them −10000 mB again (0x69DE00's end), so a
    // bed that fades out is cut at once
    std::vector<System::InstanceId> stopped;

    // The listener as 0x6DC9D0 keeps it each update: its world position and the field-space position
    // raised by the activator z (+0x298), its facing in field space, and its height (+0x2C8)
    Gear::Vec3 listenerWorld, listenerLocal, forwardLocal;
    f32 listenerZ = 0;
    bool bedsMuted = false;  // [tools] the diagnostics' source-only mode: layer 0's beds are not started

    const SoundField::Bind* shapeAt(u32 layer, int bind) const {
        return bind >= 0 ? field.shapeOf(layer, field.layers[layer].binds[size_t(bind)]) : nullptr;
    }
};

// The global SNF manager (DAT_00DAD21C): a field whose flags have bit 0 (every field but the Brick Lane
// street's, flags 2) isn't updated alone. Each frame the manager picks, per layer, the one field the
// listener is over (the highest area under it, or a bind that reaches over the area), and the other fields
// stand down or, beside a winning bind, take the area on its other side (0x7380B0).
struct GlobalSnf {
    using Field = SoundWorld::Field;
    struct Candidate {  // a layer's best find: 16 bytes at the manager's +0x1C (sides) or a local result
        // The values of `kind`
        static constexpr int kNone = 0;
        static constexpr int kArea = 1;
        static constexpr int kBind = 2;

        Field* field = nullptr;
        f32 z = 0;  // the area's height under the probe, or the bind's box top (world)
        int kind = 0;  // 0 none, 1 an area, 2 a bind
        i32 uid = -1;  // the area or bind UID
    };

    Field* winner[2] = {nullptr, nullptr};  // +0x14: the field whose bind is the layer's winner
    Candidate sides[2][4];  // +0x1C: what lies beside the winner's bind, per side point
};

// 0x6DC9D0: the micro's position into the field (raised by the activator z), its facing, and every
// progression block's positions back to the listener
void fieldListenerUpdate(SoundWorld::Field& field, const Listener& listener);

// 0x737E90: what the listener is over in each layer of the field: a bind (its box top) or the area under
// it (the height of the floor); false when it is over nothing in either
bool fieldCandidates(SoundWorld::Field& field, GlobalSnf::Candidate (&out)[2]);

// 0x69DEB0 (the update of a field with flags bit 0 clear, alone): 0x6DEDF0, 0x6DF5F0, then per layer
// 0x6DE8F0 when its area or bind changed and 0x6DBDC0
void fieldUpdateAlone(System& system, SoundWorld::Field& field);

// 0x6DE8F0: a layer whose area or bind changed: its slots' areas and beds follow
void layerChanged(System& system, SoundWorld::Field& field, u32 layer, GlobalSnf* global);

// 0x6DBDC0: every frame, a layer's progression through its bind, the beds' volumes
void layerUpdate(System& system, SoundWorld::Field& field, u32 layer, GlobalSnf* global);

// 0x7380B0: the global manager's update of the fields of one frame (those with flags bit 0)
void globalSnfUpdate(System& system, std::vector<SoundWorld::Field*>& fields);

// 0x69DE00's end: every instance the field stopped gets −10000 mB again; the ended ones leave the list
void fieldStoppedMute(System& system, SoundWorld::Field& field);
}  // namespace LyN::Sound
