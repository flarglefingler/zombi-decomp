#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"

// LayerUpdate: what a sound field does each frame with the listener's place (docs/formats/sound.md, Sound fields,
// Runtime). Each of the field's two layers is in a state (nothing, one area, inside a bind, beside the bind of another
// field) and keeps four slots, each with an area, a bind and the instance of that area's ambience bed. Here the
// listener goes into the field's space (fieldListenerUpdate), the field says what it is over (fieldCandidates,
// fieldUpdateAlone), a layer whose area or bind changed moves its beds between slots (layerChanged) and every frame the
// progression through the bind turns the beds' volumes (layerUpdate), while the instances the field stopped are kept
// silent (fieldStoppedMute). The private helpers are the exe's small routines: area and bind lookups by UID, starting
// and stopping a bed, the bind search, the side points' areas.
//
// A sound field's layers, per frame (docs/formats/sound.md, Sound fields, Runtime): the listener
// into the field (0x6DC9D0), what it is over (0x737E90 / 0x6DF5F0), the layer's change of area or bind
// (0x6DE8F0) and the beds' progression and volumes (0x6DBDC0), with the area slots' instance moves.
namespace LyN::Sound {

namespace {

constexpr Millibel kMute = -10000;  // what SLib's instance +0x24 gets when a bed starts or stops

constexpr u32 kLayerCount = 2;  // a sound field has two layers (+0x44 + 0x118 · layer)
constexpr int kSlotCount = 4;   // a layer's four area slots (+0x84 + 8 · slot; 0x6DDD50)
constexpr int kSideCount = 2;   // a bind's two sides: slots 0 and 1 for the first bind, 2 and 3 for the second
constexpr int kFrameCount = 2;  // a layer's two progression blocks: the first and second bind's (+0x58, +0x90)

// A bind's curves give a level in dB; the level register counts millibels (0x6DD4F0).
constexpr f32 kMillibelPerUnit = 100.0f;

// SoundField::flags (m_snfFlags, Field.h and FieldRuntime.h).
constexpr u32 kSnfFlagGlobalManaged = 1;  // bit 0: the global manager updates the field (0x7380B0), not the field alone
constexpr u32 kSnfFlagStopOutside = 2;  // bit 1: the layer's ambience stops outside every area (the Brick Lane street)

// mu_TransitionFlag bit 2: a side point of the bind also looks for a bind of its own (0x6DD9A0).
constexpr u32 kTransitionFindsBind = 4;

using Layer = SoundWorld::Field::Layer;
using Slot = SoundWorld::Field::Slot;
using Candidate = GlobalSnf::Candidate;

// 0x771D80: the area of that UID in the layer, null (−1) for none
int areaRef(const SoundWorld::Field& field, u32 layer, i32 uid) {
    if (uid < 0) return -1;
    for (const SoundField::Area& area : field.field.layers[layer].areas)
        if (i32(area.uid) == uid) return uid;
    return -1;
}

// 0x771DF0: the layer's bind of that UID, none (−1)
int bindRef(const SoundWorld::Field& field, u32 layer, i32 uid) {
    const auto& binds = field.field.layers[layer].binds;
    for (size_t i = 0; i < binds.size(); i++)
        if (i32(binds[i].uid) == uid) return int(i);
    return -1;
}

// 0x6DF3A0: the bed of an area, the layer bank's item of that index, played unpositioned; its +0x24 gets
// −10000 until the layer update adds its volume
System::InstanceId playBed(System& system, SoundWorld::Field& field, u32 layer, int area) {
    if (area < 0 || (field.bedsMuted && layer == 0) || !field.banks[layer] ||
        size_t(area) >= field.banks[layer]->items.size())
        return 0;
    const Bank::Item& item = field.banks[layer]->items[size_t(area)];
    if (!item.key) return 0;

    PlayParams params;
    params.deferred = true;  // 0x6DF3A0: SLib's vt+4 with the flag 0x20, the start waits for the next update (SA-035)

    const System::InstanceId id = system.play(item.key, item.type, params);
    if (id) system.volumeAdd(id, kMute);
    if (id && Gear::traceOn(Gear::Channel::Sound))
        Gear::trace(Gear::Channel::Sound, "sound: area %d plays %s\n", area, system.describe(id).c_str());

    return id;
}

// 0x6DF4A0: a bed stopped, kept on the field's list, its +0x24 −10000
void stopBed(System& system, SoundWorld::Field& field, System::InstanceId id) {
    if (!id) return;
    system.stop(id);
    field.stopped.push_back(id);
    system.volumeAdd(id, kMute);
}

// 0x6DD5E0: a layer's progressions, volumes and speaker volumes back to nothing
void resetProgress(Layer& layerState) {
    for (SoundWorld::Field::Frame& frame : layerState.frame) {
        frame.progression = 0;
        frame.angle = 0;
    }

    for (Millibel& level : layerState.volume) level = 0;
    for (Millibel& level : layerState.speaker) level = 0;
}

// 0x6DD4F0: a side's bed level for a share x of the door: the linear-to-millibel table, or the shape's
// curve of that side (×100), clamped
Millibel sideVolume(System& system, const SoundField::Bind& shape, u32 side, f32 x) {
    const u32 key = side < shape.curves.size() ? shape.curves[side] : 0;
    if (auto curve = key ? system.curve(key) : nullptr)
        return clampMb(roundAway(curve->evaluate(x) * kMillibelPerUnit));
    return linearToMb(x);
}

// 0x6DDF80 over a layer's binds in their sorted order for a field-space point: the first bind that holds
// it, none (−1). `top` receives the world height of its box's top (0x6DF590 of the box's maximum, +0x7C), `fieldTop`
// the box's own (+0x84)
int firstHolding(const SoundWorld::Field& field, u32 layer, Gear::Vec3 local, int skipBind, f32& top, f32& fieldTop) {
    const SoundField::Layer& fieldLayer = field.field.layers[layer];
    for (u32 bindIndex : fieldLayer.sortedBinds) {
        const SoundField::Bind* shape = field.field.shapeOf(layer, fieldLayer.binds[bindIndex]);
        if (!shape || int(bindIndex) == skipBind) continue;
        if (!bindShapeHolds(*shape, local)) continue;
        top = fieldToWorld(field, shape->boxMax).z;
        fieldTop = shape->boxMax.z;

        return int(bindIndex);
    }

    return -1;
}

// The area/bind pairs of a layer's four slots at the bind's side points (6DDD50)
struct Sides {
    int area[kSlotCount] = {-1, -1, -1, -1};
    int bind[kSlotCount] = {-1, -1, -1, -1};
};

// 0x6DD9A0: the pairs at one bind's side points, probed in this field alone. `secondBind`: the bind's
// own sub-binds aren't looked for
void localSides(const SoundWorld::Field& field, u32 layer, int bind, bool secondBind, Sides& out, int firstSlot) {
    const SoundField::Bind* shape = field.shapeAt(layer, bind);
    if (!shape) return;
    Gear::Vec3 points[4];
    const int pointCount = bindShapeSidePoints(*shape, points);
    for (int i = 0; i < pointCount; i++) {
        // the point as the shape gives it, in this field's space (0x6DD790 takes it to the world and casts from there)
        const Gear::Vec3 sidePoint = points[i];
        const auto hit = castFromField(field, sidePoint);
        int found = -1;

        if (!secondBind && (shape->transitionFlag & kTransitionFindsBind)) {
            f32 top = 0;
            const i32 bindUid = i32(field.field.layers[layer].binds[size_t(bind)].uid);
            const SoundField::Layer& fieldLayer = field.field.layers[layer];

            for (u32 bindIndex : fieldLayer.sortedBinds) {
                if (i32(fieldLayer.binds[bindIndex].uid) == bindUid) continue;
                const SoundField::Bind* other = field.field.shapeOf(layer, fieldLayer.binds[bindIndex]);
                if (!other || !bindShapeHolds(*other, sidePoint)) continue;
                top = fieldToWorld(field, other->boxMax).z;
                if (!hit || hit->world.z < top) found = int(bindIndex);

                break;
            }
        }

        out.bind[firstSlot + i] = found;
        out.area[firstSlot + i] = -1;
        if (hit && found < 0) out.area[firstSlot + i] = areaRef(field, layer, hit->area[layer]);
    }
}

// 0x6DDD50: the four slots' areas and binds for a layer in state 2 or 3
Sides sideEntries(const SoundWorld::Field& field, u32 layer, GlobalSnf* global, int& secondBind) {
    Sides out;
    if (!(field.field.flags & kSnfFlagGlobalManaged)) {
        // the field alone: the sides of its bind probed in its own mesh; a side that is a bind of its own
        // becomes the second bind, whose sides give the third and fourth slots
        localSides(field, layer, field.layers[layer].bind, false, out, 0);
        for (int side = 0; side < kSideCount; side++) {
            if (out.bind[side] < 0) continue;
            secondBind = out.bind[side];

            Sides secondSides;
            localSides(field, layer, secondBind, true, secondSides, 0);
            out.area[2] = secondSides.area[0];
            out.bind[2] = secondSides.bind[0];
            out.area[3] = secondSides.area[1];
            out.bind[3] = secondSides.bind[1];

            return out;
        }

        return out;
    }

    if (!global) return out;
    for (int i = 0; i < kSlotCount; i++) {
        const Candidate& entry = global->sides[layer][i];
        if (entry.field != &field) continue;
        if (entry.kind == 1)
            out.area[i] = areaRef(field, layer, entry.uid);
        else if (entry.kind == 2)
            out.bind[i] = bindRef(field, layer, entry.uid);
    }

    return out;
}

}  // namespace

void fieldListenerUpdate(SoundWorld::Field& field, const Listener& listener) {
    field.listenerWorld = listener.position;
    field.listenerZ = listener.position.z;
    field.listenerLocal =
        worldToField(field, {listener.position.x, listener.position.y, listener.position.z + field.field.activatorZ});
    field.forwardLocal = LyN::Math::mulVector(field.inverse, listener.forward);

    for (Layer& layerState : field.layers)
        for (SoundWorld::Field::Frame& frame : layerState.frame)
            for (Gear::Vec3& point : frame.points) point = listener.position;
}

bool fieldCandidates(SoundWorld::Field& field, GlobalSnf::Candidate (&out)[kLayerCount]) {
    bool any = false;
    const auto hit = castFromField(field, field.listenerLocal);
    for (u32 layer = 0; layer < kLayerCount; layer++) {
        out[layer] = {};
        f32 top = 0, fieldTop = 0;
        const int bind = firstHolding(field, layer, field.listenerLocal, -1, top, fieldTop);
        if (bind >= 0 && (!hit || hit->world.z < top)) {
            out[layer] = {&field, top, 2, i32(field.field.layers[layer].binds[size_t(bind)].uid)};
            any = true;
        }

        if (hit && out[layer].kind == 0) {
            out[layer] = {&field, hit->world.z, 1, i32(hit->area[layer])};
            any = true;
        }
    }

    return any;
}

void fieldUpdateAlone(System& system, SoundWorld::Field& field) {
    // 0x6DF5F0: per layer the bind the listener is in when it reaches over the floor, else the area under it
    bool changed[kLayerCount];
    const auto hit = castFromField(field, field.listenerLocal);
    for (u32 layer = 0; layer < kLayerCount; layer++) {
        Layer& layerState = field.layers[layer];
        const i32 area = hit ? i32(hit->area[layer]) : -1;
        f32 top = 0, fieldTop = 0;
        const int bind = firstHolding(field, layer, field.listenerLocal, -1, top, fieldTop);
        i32 uid = -1;
        int state = 0;
        const i32 bindUid = bind >= 0 ? i32(field.field.layers[layer].binds[size_t(bind)].uid) : -1;

        if (bindUid == -1 || area == -1) {
            if (bindUid == -1) {
                if (area != -1) {
                    uid = area;
                    state = 1;
                }
            } else {
                uid = bindUid;
                state = 2;
            }
        } else if (hit->fieldPoint.z < fieldTop) {
            // in the field's space, as 0x6DF5F0 compares (0x737E90's is the world's)
            uid = bindUid;
            state = 2;
        } else {
            uid = area;
            state = 1;
        }

        changed[layer] = layerState.uid != uid;
        layerState.uid = uid;
        layerState.state = state;
    }

    for (u32 layer = 0; layer < kLayerCount; layer++) {
        if (changed[layer]) layerChanged(system, field, layer, nullptr);
        layerUpdate(system, field, layer, nullptr);
    }
}

// 0x6DE8F0, one routine of the exe: a switch over the layer's state (0 none, 1 an area, 2 inside a bind, 3 beside the
// bind of another field), kept whole.
void layerChanged(System& system, SoundWorld::Field& field, u32 layer, GlobalSnf* global) {
    Layer& layerState = field.layers[layer];
    switch (layerState.state) {
        case 0:
            if (field.field.flags & kSnfFlagStopOutside) {
                layerState.area = -1;
                layerState.bind = -1;
                layerState.bind2 = -1;
            }

            break;
        case 1:
            layerState.area = areaRef(field, layer, layerState.uid);
            layerState.bind = -1;
            layerState.bind2 = -1;
            break;
        case 2: {
            layerState.area = -1;
            layerState.bind = bindRef(field, layer, layerState.uid);
            const Sides sides = sideEntries(field, layer, global, layerState.bind2);
            System::InstanceId heldInstances[kSlotCount];
            for (int i = 0; i < kSlotCount; i++) {
                heldInstances[i] = layerState.slots[i].instance;
                layerState.slots[i].instance = 0;
            }

            // each new slot takes the instance of an old slot that had its area
            for (int i = 0; i < kSlotCount; i++) {
                for (int j = 0; j < kSlotCount; j++) {
                    if (layerState.slots[j].area == sides.area[i]) {
                        layerState.slots[i].instance = heldInstances[j];
                        heldInstances[j] = 0;
                        break;
                    }
                }
            }

            for (int i = 0; i < kSlotCount; i++) {
                layerState.slots[i].area = sides.area[i];
                layerState.slots[i].bind = sides.bind[i];
                stopBed(system, field, heldInstances[i]);
                if (layerState.slots[i].area >= 0 && layerState.slots[i].instance == 0)
                    layerState.slots[i].instance = playBed(system, field, layer, layerState.slots[i].area);
            }

            break;
        }
        case 3: {
            layerState.area = -1;
            layerState.bind = bindRef(field, layer, layerState.uid);
            const Sides sides = sideEntries(field, layer, global, layerState.bind2);
            if (sides.bind[0] < 0 && sides.bind[1] < 0) {
                if (sides.area[0] == sides.area[1]) {
                    // both sides are the one area: this field's alone
                    layerState.area = sides.area[0];
                    layerState.bind = -1;
                    layerState.bind2 = -1;
                    layerState.state = 1;
                } else {
                    if (layerState.slots[1].area != sides.area[1]) {
                        layerState.slots[1].area = sides.area[1];
                        stopBed(system, field, layerState.slots[1].instance);
                        if (layerState.slots[1].area == layerState.slots[0].area) {
                            layerState.slots[1].instance = layerState.slots[0].instance;
                            layerState.slots[0].instance = 0;
                        } else {
                            layerState.slots[1].instance = playBed(system, field, layer, sides.area[1]);
                        }
                    }

                    if (layerState.slots[0].area != sides.area[0]) {
                        layerState.slots[0].area = sides.area[0];
                        stopBed(system, field, layerState.slots[0].instance);
                        layerState.slots[0].instance = playBed(system, field, layer, sides.area[0]);
                    }
                }
            }

            break;
        }
        default:
            break;
    }
}

// 0x6DBDC0, one routine of the exe: the layer's progression through its bind or binds by state (a switch, kept whole),
// then the clamp, the four slots' volumes and their addition to the beds.
void layerUpdate(System& system, SoundWorld::Field& field, u32 layer, GlobalSnf* global) {
    Layer& layerState = field.layers[layer];
    const SoundField::Bind* shape = nullptr;
    const SoundField::Bind* secondShape = nullptr;

    const BindCurveFn curveFn = [&](u32 key, f32 x) {
        auto curve = system.curve(key);
        return curve ? curve->evaluate(x) : x;
    };

    auto progress = [&](const SoundField::Bind& bindShape, SoundWorld::Field::Frame& frame) {
        BindFrame bindFrame;
        bindShapeProgression(bindShape, field.openOf(&bindShape), field.listenerLocal, field.forwardLocal, curveFn,
                             bindFrame);
        frame.progression = bindFrame.progression;
        frame.angle = bindFrame.angle;
        for (int k = 0; k < kSideCount; k++)
            if (bindFrame.written[k]) frame.points[k] = fieldToWorld(field, bindFrame.points[k]);
    };

    switch (layerState.state) {
        case 0:
            if (field.field.flags & kSnfFlagStopOutside) {
                resetProgress(layerState);
                for (Slot& slot : layerState.slots) {
                    slot.area = -1;
                    slot.bind = -1;
                }

                for (Slot& slot : layerState.slots) {
                    stopBed(system, field, slot.instance);
                    slot.instance = 0;
                }
            }

            break;
        case 1:
            resetProgress(layerState);
            if (layerState.slots[0].area != layerState.area) {
                layerState.slots[0].area = layerState.area;
                stopBed(system, field, layerState.slots[0].instance);
                layerState.slots[0].instance = 0;
                if (layerState.slots[3].area == layerState.area) {
                    layerState.slots[0].instance = layerState.slots[3].instance;
                    layerState.slots[3].instance = 0;
                    layerState.slots[3].area = -1;
                } else if (layerState.slots[2].area == layerState.area) {
                    layerState.slots[0].instance = layerState.slots[2].instance;
                    layerState.slots[2].instance = 0;
                    layerState.slots[2].area = -1;
                } else if (layerState.slots[1].area == layerState.area) {
                    layerState.slots[0].instance = layerState.slots[1].instance;
                    layerState.slots[1].instance = 0;
                    layerState.slots[1].area = -1;
                } else {
                    layerState.slots[0].instance = playBed(system, field, layer, layerState.slots[0].area);
                }

                for (int i = 1; i < kSlotCount; i++) {
                    if (layerState.slots[i].area >= 0) {
                        layerState.slots[i].area = -1;
                        stopBed(system, field, layerState.slots[i].instance);
                        layerState.slots[i].instance = 0;
                    }
                }
            }

            for (int i = 1; i < kSlotCount; i++) {
                stopBed(system, field, layerState.slots[i].instance);
                layerState.slots[i].instance = 0;
                layerState.slots[i].area = -1;
            }

            break;
        case 2:
            shape = field.shapeAt(layer, layerState.bind);
            if (shape) progress(*shape, layerState.frame[0]);
            if (layerState.bind2 >= 0 && (secondShape = field.shapeAt(layer, layerState.bind2)))
                progress(*secondShape, layerState.frame[1]);

            break;
        case 3:
            shape = field.shapeAt(layer, layerState.bind);
            if (global && global->winner[layer])
                for (int k = 0; k < kFrameCount; k++)
                    layerState.frame[k] = global->winner[layer]->layers[layer].frame[k];

            break;
        default:
            break;
    }

    for (SoundWorld::Field::Frame& frame : layerState.frame)
        frame.progression = std::clamp(frame.progression, 0.0f, 1.0f);
    if (shape) {
        layerState.volume[0] = sideVolume(system, *shape, 0, 1.0f - layerState.frame[0].progression);
        layerState.volume[1] = sideVolume(system, *shape, 1, layerState.frame[0].progression);
        if (secondShape) {
            layerState.volume[2] = sideVolume(system, *secondShape, 0, 1.0f - layerState.frame[1].progression);
            layerState.volume[3] = sideVolume(system, *secondShape, 1, layerState.frame[1].progression);
            if (layerState.slots[0].bind < 0) {
                if (layerState.slots[1].bind >= 0) {
                    layerState.volume[2] += layerState.volume[1];
                    layerState.volume[3] += layerState.volume[1];
                }
            } else {
                layerState.volume[2] += layerState.volume[0];
                layerState.volume[3] += layerState.volume[0];
            }
        }
    }

    for (int slot = 0; slot < kSlotCount; slot++)
        if (layerState.slots[slot].instance) system.volumeAdd(layerState.slots[slot].instance, layerState.volume[slot]);
}

void fieldStoppedMute(System& system, SoundWorld::Field& field) {
    for (size_t i = 0; i < field.stopped.size();) {
        if (!system.playing(field.stopped[i])) {
            field.stopped.erase(field.stopped.begin() + long(i));
            continue;
        }

        system.volumeAdd(field.stopped[i], kMute);
        i++;
    }
}

}  // namespace LyN::Sound
