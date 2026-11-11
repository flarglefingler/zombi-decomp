#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/log.h"
#include "snd/snf/bind_shape.h"
#include "snd/snf/field_runtime.h"

// A sound field's layers, per frame (docs/formats/sound.md, Sound fields, Runtime): the listener
// into the field (0x6DC9D0), what it is over (0x737E90 / 0x6DF5F0), the layer's change of area or bind
// (0x6DE8F0) and the beds' progression and volumes (0x6DBDC0), with the area slots' instance moves.
namespace snd {

namespace {

constexpr Millibel kMute = -10000;  // what SLib's instance +0x24 gets when a bed starts or stops
// [I] A probe beside a bind starts this far above the shape's floor: the exe's ray starts at the point
// itself, on the floor mesh, where it either hits at once or misses by the last bit of arithmetic
constexpr f32 kSideProbeHeight = 1.0f;

using Layer = SoundWorld::Field::Layer;
using Slot = SoundWorld::Field::Slot;
using Candidate = GlobalSnf::Candidate;

core::Vec3 toWorld(const SoundWorld::Field& f, core::Vec3 local) { return f.transform.transformPoint(local); }

// 0x771D80: the area of that UID in the layer, null (−1) for none
int areaRef(const SoundWorld::Field& f, u32 layer, i32 uid) {
    if (uid < 0) return -1;
    for (const SoundField::Area& a : f.field.layers[layer].areas)
        if (i32(a.uid) == uid) return uid;
    return -1;
}

// 0x771DF0: the layer's bind of that UID, none (−1)
int bindRef(const SoundWorld::Field& f, u32 layer, i32 uid) {
    const auto& binds = f.field.layers[layer].binds;
    for (size_t i = 0; i < binds.size(); i++)
        if (i32(binds[i].uid) == uid) return int(i);
    return -1;
}

// 0x6DF3A0: the bed of an area, the layer bank's item of that index, played unpositioned; its +0x24 gets
// −10000 until the layer update adds its volume
System::InstanceId playBed(System& system, SoundWorld::Field& f, u32 layer, int area) {
    if (area < 0 || (f.bedsMuted && layer == 0) || !f.banks[layer] || size_t(area) >= f.banks[layer]->items.size()) return 0;
    const Bank::Item& item = f.banks[layer]->items[size_t(area)];
    if (!item.key) return 0;
    const System::InstanceId id = system.play(item.key, item.type, PlayParams{});
    if (id) system.volumeAdd(id, kMute);
    if (id && std::getenv("ZD_SND_LOG")) LOG_INFO("sound: area %d plays %s", area, system.describe(id).c_str());
    return id;
}

// 0x6DF4A0: a bed stopped, kept on the field's list, its +0x24 −10000
void stopBed(System& system, SoundWorld::Field& f, System::InstanceId id) {
    if (!id) return;
    system.stop(id);
    f.stopped.push_back(id);
    system.volumeAdd(id, kMute);
}

// 0x6DD5E0: a layer's progressions, volumes and speaker volumes back to nothing
void resetProgress(Layer& st) {
    for (SoundWorld::Field::Frame& frame : st.frame) {
        frame.progression = 0;
        frame.angle = 0;
    }
    for (Millibel& v : st.volume) v = 0;
    for (Millibel& v : st.speaker) v = 0;
}

// 0x6DD4F0: a side's bed level for a share x of the door: the linear-to-millibel table, or the shape's
// curve of that side (×100), clamped
Millibel sideVolume(System& system, const SoundField::Bind& shape, u32 side, f32 x) {
    const u32 key = side < shape.curves.size() ? shape.curves[side] : 0;
    if (auto c = key ? system.curve(key) : nullptr) return clampMb(roundAway(c->evaluate(x) * 100.0f));
    return linearToMb(x);
}

// The ray 0x6DD790 casts for a field-space point, the hit's area UIDs and the floor's height in world
struct Hit {
    u16 area[2] = {};
    f32 z = 0;
};

std::optional<Hit> rayHit(const SoundWorld::Field& f, core::Vec3 local, f32 reach) {
    const auto h = f.mesh->below(local, reach);
    if (!h) return std::nullopt;
    Hit out;
    out.area[0] = h->area[0];
    out.area[1] = h->area[1];
    out.z = toWorld(f, {local.x, local.y, h->z}).z;
    return out;
}

// 0x6DDF80 over a layer's binds in their sorted order for a field-space point: the first bind that holds
// it, none (−1). `box` receives the world height of its box's top
int firstHolding(const SoundWorld::Field& f, u32 layer, core::Vec3 local, int skip, f32& top) {
    const SoundField::Layer& L = f.field.layers[layer];
    for (u32 idx : L.sortedBinds) {
        const SoundField::Bind* s = f.field.shapeOf(layer, L.binds[idx]);
        if (!s || int(idx) == skip) continue;
        if (!bindShapeHolds(*s, local)) continue;
        top = toWorld(f, s->boxMax).z;
        return int(idx);
    }
    return -1;
}

// The area/bind pairs of a layer's four slots at the bind's side points (6DDD50)
struct Sides {
    int area[4] = {-1, -1, -1, -1};
    int bind[4] = {-1, -1, -1, -1};
};

// 0x6DD9A0: the pairs at one bind's side points, probed in this field alone. `second`: the bind's
// own sub-binds aren't looked for
void localSides(const SoundWorld::Field& f, u32 layer, int bind, bool second, Sides& out, int first) {
    const SoundField::Bind* shape = f.shapeAt(layer, bind);
    if (!shape) return;
    core::Vec3 points[4];
    const int n = bindShapeSidePoints(*shape, points);
    for (int i = 0; i < n; i++) {
        const core::Vec3 world = toWorld(f, points[i]);
        const core::Vec3 local = f.toLocal.transformPoint(world);
        const core::Vec3 raised{local.x, local.y, local.z + kSideProbeHeight};
        const auto hit = rayHit(f, raised, f.field.rayDepth + kSideProbeHeight);
        int found = -1;
        if (!second && (shape->transitionFlag & 4)) {
            f32 top = 0;
            const i32 uid = i32(f.field.layers[layer].binds[size_t(bind)].uid);
            const SoundField::Layer& L = f.field.layers[layer];
            for (u32 idx : L.sortedBinds) {
                if (i32(L.binds[idx].uid) == uid) continue;
                const SoundField::Bind* s = f.field.shapeOf(layer, L.binds[idx]);
                if (!s || !bindShapeHolds(*s, local)) continue;
                top = toWorld(f, s->boxMax).z;
                if (!hit || hit->z < top) found = int(idx);
                break;
            }
        }
        out.bind[first + i] = found;
        out.area[first + i] = -1;
        if (hit && found < 0) out.area[first + i] = areaRef(f, layer, hit->area[layer]);
    }
}

// 0x6DDD50: the four slots' areas and binds for a layer in state 2 or 3
Sides sideEntries(const SoundWorld::Field& f, u32 layer, GlobalSnf* global, int& bind2) {
    Sides out;
    if (!(f.field.flags & 1)) {
        // the field alone: the sides of its bind probed in its own mesh; a side that is a bind of its own
        // becomes the second bind, whose sides give the third and fourth slots
        localSides(f, layer, f.layers[layer].bind, false, out, 0);
        for (int k = 0; k < 2; k++) {
            if (out.bind[k] < 0) continue;
            bind2 = out.bind[k];
            Sides second;
            localSides(f, layer, bind2, true, second, 0);
            out.area[2] = second.area[0];
            out.bind[2] = second.bind[0];
            out.area[3] = second.area[1];
            out.bind[3] = second.bind[1];
            return out;
        }
        return out;
    }
    if (!global) return out;
    for (int i = 0; i < 4; i++) {
        const Candidate& e = global->sides[layer][i];
        if (e.field != &f) continue;
        if (e.kind == 1) out.area[i] = areaRef(f, layer, e.uid);
        else if (e.kind == 2) out.bind[i] = bindRef(f, layer, e.uid);
    }
    return out;
}

}  // namespace

std::optional<AreaProbe> fieldAreaProbe(const SoundWorld::Field& f, u32 layer, core::Vec3 world) {
    const core::Vec3 local = f.toLocal.transformPoint(world);
    const core::Vec3 raised{local.x, local.y, local.z + kSideProbeHeight};
    const auto hit = rayHit(f, raised, f.field.rayDepth + kSideProbeHeight);
    if (!hit) return std::nullopt;
    return AreaProbe{hit->area[layer], hit->z};
}

void fieldListenerUpdate(SoundWorld::Field& f, const Listener& listener) {
    f.listenerWorld = listener.position;
    f.listenerZ = listener.position.z;
    f.listenerLocal = f.toLocal.transformPoint({listener.position.x, listener.position.y, listener.position.z + f.field.activatorZ});
    const core::Vec3 origin = f.toLocal.transformPoint({0, 0, 0});
    f.forwardLocal = f.toLocal.transformPoint(listener.forward) - origin;
    for (Layer& st : f.layers)
        for (SoundWorld::Field::Frame& frame : st.frame)
            for (core::Vec3& p : frame.points) p = listener.position;
}

bool fieldCandidates(SoundWorld::Field& f, GlobalSnf::Candidate (&out)[2]) {
    bool any = false;
    const auto hit = rayHit(f, f.listenerLocal, f.field.rayDepth);
    for (u32 l = 0; l < 2; l++) {
        out[l] = {};
        f32 top = 0;
        const int bind = firstHolding(f, l, f.listenerLocal, -1, top);
        if (bind >= 0 && (!hit || hit->z < top)) {
            out[l] = {&f, top, 2, i32(f.field.layers[l].binds[size_t(bind)].uid)};
            any = true;
        }
        if (hit && out[l].kind == 0) {
            out[l] = {&f, hit->z, 1, i32(hit->area[l])};
            any = true;
        }
    }
    return any;
}

void fieldUpdateAlone(System& system, SoundWorld::Field& f) {
    // 0x6DF5F0: per layer the bind the listener is in when it reaches over the floor, else the area under it
    bool changed[2];
    const auto hit = rayHit(f, f.listenerLocal, f.field.rayDepth);
    for (u32 l = 0; l < 2; l++) {
        Layer& st = f.layers[l];
        const i32 area = hit ? i32(hit->area[l]) : -1;
        f32 top = 0;
        const int bind = firstHolding(f, l, f.listenerLocal, -1, top);
        i32 uid = -1;
        int state = 0;
        const i32 bindUid = bind >= 0 ? i32(f.field.layers[l].binds[size_t(bind)].uid) : -1;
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
        } else if (hit->z < top) {
            uid = bindUid;
            state = 2;
        } else {
            uid = area;
            state = 1;
        }
        changed[l] = st.uid != uid;
        st.uid = uid;
        st.state = state;
    }
    for (u32 l = 0; l < 2; l++) {
        if (changed[l]) layerChanged(system, f, l, nullptr);
        layerUpdate(system, f, l, nullptr);
    }
}

void layerChanged(System& system, SoundWorld::Field& f, u32 l, GlobalSnf* global) {
    Layer& st = f.layers[l];
    switch (st.state) {
        case 0:
            if (f.field.flags & 2) {
                st.area = -1;
                st.bind = -1;
                st.bind2 = -1;
            }
            break;
        case 1:
            st.area = areaRef(f, l, st.uid);
            st.bind = -1;
            st.bind2 = -1;
            break;
        case 2: {
            st.area = -1;
            st.bind = bindRef(f, l, st.uid);
            const Sides e = sideEntries(f, l, global, st.bind2);
            System::InstanceId held[4];
            for (int i = 0; i < 4; i++) {
                held[i] = st.slots[i].instance;
                st.slots[i].instance = 0;
            }
            // each new slot takes the instance of an old slot that had its area
            for (int i = 0; i < 4; i++) {
                for (int j = 0; j < 4; j++) {
                    if (st.slots[j].area == e.area[i]) {
                        st.slots[i].instance = held[j];
                        held[j] = 0;
                        break;
                    }
                }
            }
            for (int i = 0; i < 4; i++) {
                st.slots[i].area = e.area[i];
                st.slots[i].bind = e.bind[i];
                stopBed(system, f, held[i]);
                if (st.slots[i].area >= 0 && st.slots[i].instance == 0) st.slots[i].instance = playBed(system, f, l, st.slots[i].area);
            }
            break;
        }
        case 3: {
            st.area = -1;
            st.bind = bindRef(f, l, st.uid);
            const Sides e = sideEntries(f, l, global, st.bind2);
            if (e.bind[0] < 0 && e.bind[1] < 0) {
                if (e.area[0] == e.area[1]) {
                    // both sides are the one area: this field's alone
                    st.area = e.area[0];
                    st.bind = -1;
                    st.bind2 = -1;
                    st.state = 1;
                } else {
                    if (st.slots[1].area != e.area[1]) {
                        st.slots[1].area = e.area[1];
                        stopBed(system, f, st.slots[1].instance);
                        if (st.slots[1].area == st.slots[0].area) {
                            st.slots[1].instance = st.slots[0].instance;
                            st.slots[0].instance = 0;
                        } else {
                            st.slots[1].instance = playBed(system, f, l, e.area[1]);
                        }
                    }
                    if (st.slots[0].area != e.area[0]) {
                        st.slots[0].area = e.area[0];
                        stopBed(system, f, st.slots[0].instance);
                        st.slots[0].instance = playBed(system, f, l, e.area[0]);
                    }
                }
            }
            break;
        }
        default: break;
    }
}

void layerUpdate(System& system, SoundWorld::Field& f, u32 l, GlobalSnf* global) {
    Layer& st = f.layers[l];
    const SoundField::Bind* shape = nullptr;
    const SoundField::Bind* shape2 = nullptr;
    const BindCurveFn curveFn = [&](u32 key, f32 x) {
        auto c = system.curve(key);
        return c ? c->evaluate(x) : x;
    };
    auto progress = [&](const SoundField::Bind& s, SoundWorld::Field::Frame& frame) {
        BindFrame bf;
        bindShapeProgression(s, f.openOf(&s), f.listenerLocal, f.forwardLocal, curveFn, bf);
        frame.progression = bf.progression;
        frame.angle = bf.angle;
        for (int k = 0; k < 2; k++)
            if (bf.written[k]) frame.points[k] = toWorld(f, bf.points[k]);
    };
    switch (st.state) {
        case 0:
            if (f.field.flags & 2) {
                resetProgress(st);
                for (Slot& slot : st.slots) {
                    slot.area = -1;
                    slot.bind = -1;
                }
                for (Slot& slot : st.slots) {
                    stopBed(system, f, slot.instance);
                    slot.instance = 0;
                }
            }
            break;
        case 1:
            resetProgress(st);
            if (st.slots[0].area != st.area) {
                st.slots[0].area = st.area;
                stopBed(system, f, st.slots[0].instance);
                st.slots[0].instance = 0;
                if (st.slots[3].area == st.area) {
                    st.slots[0].instance = st.slots[3].instance;
                    st.slots[3].instance = 0;
                    st.slots[3].area = -1;
                } else if (st.slots[2].area == st.area) {
                    st.slots[0].instance = st.slots[2].instance;
                    st.slots[2].instance = 0;
                    st.slots[2].area = -1;
                } else if (st.slots[1].area == st.area) {
                    st.slots[0].instance = st.slots[1].instance;
                    st.slots[1].instance = 0;
                    st.slots[1].area = -1;
                } else {
                    st.slots[0].instance = playBed(system, f, l, st.slots[0].area);
                }
                for (int i = 1; i < 4; i++) {
                    if (st.slots[i].area >= 0) {
                        st.slots[i].area = -1;
                        stopBed(system, f, st.slots[i].instance);
                        st.slots[i].instance = 0;
                    }
                }
            }
            for (int i = 1; i < 4; i++) {
                stopBed(system, f, st.slots[i].instance);
                st.slots[i].instance = 0;
                st.slots[i].area = -1;
            }
            break;
        case 2:
            shape = f.shapeAt(l, st.bind);
            if (shape) progress(*shape, st.frame[0]);
            if (st.bind2 >= 0 && (shape2 = f.shapeAt(l, st.bind2))) progress(*shape2, st.frame[1]);
            break;
        case 3:
            shape = f.shapeAt(l, st.bind);
            if (global && global->winner[l])
                for (int k = 0; k < 2; k++) st.frame[k] = global->winner[l]->layers[l].frame[k];
            break;
        default: break;
    }
    for (SoundWorld::Field::Frame& frame : st.frame) frame.progression = std::clamp(frame.progression, 0.0f, 1.0f);
    if (shape) {
        st.volume[0] = sideVolume(system, *shape, 0, 1.0f - st.frame[0].progression);
        st.volume[1] = sideVolume(system, *shape, 1, st.frame[0].progression);
        if (shape2) {
            st.volume[2] = sideVolume(system, *shape2, 0, 1.0f - st.frame[1].progression);
            st.volume[3] = sideVolume(system, *shape2, 1, st.frame[1].progression);
            if (st.slots[0].bind < 0) {
                if (st.slots[1].bind >= 0) {
                    st.volume[2] += st.volume[1];
                    st.volume[3] += st.volume[1];
                }
            } else {
                st.volume[2] += st.volume[0];
                st.volume[3] += st.volume[0];
            }
        }
    }
    for (int c = 0; c < 4; c++)
        if (st.slots[c].instance) system.volumeAdd(st.slots[c].instance, st.volume[c]);
}

void fieldStoppedMute(System& system, SoundWorld::Field& f) {
    for (size_t i = 0; i < f.stopped.size();) {
        if (!system.playing(f.stopped[i])) {
            f.stopped.erase(f.stopped.begin() + long(i));
            continue;
        }
        system.volumeAdd(f.stopped[i], kMute);
        i++;
    }
}

}  // namespace snd
