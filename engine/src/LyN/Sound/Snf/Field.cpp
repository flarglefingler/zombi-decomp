#include "Sound/Snf/Field.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "K3D/light.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"
#include "Objects/modifier.h"
#include "Sound/SoundWorld.h"

// Field (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Field.cpp                          (no class of its own)
//   GlobalSnf.cpp                      (no class of its own)
//   SnfInterface.cpp                   (no class of its own)

namespace LyN::Sound {

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) { return {r.readF32(), r.readF32(), r.readF32()}; }

// 0x835F40: tag 1's bind-space tree, one node: a box (0x548740: min, max, centre, then a 4-byte stream
// operation), a u16 count of vertex indices and that many u16s, then a u16 count of children and each child
// node in turn. Each node is a 0x30-byte object (0x835E00) with room for two children (+0x24, +0x28) before
// its index list (+0x2C): a third would overwrite the list's pointer, so the loader rejects it.
std::shared_ptr<const BindTreeNode> readBindTree(LyN::Resource::Reader& r, unsigned depth = 0) {
    if (depth > 64) throw Gear::LoadError("bind-space tree too deep");
    auto node = std::make_shared<BindTreeNode>();
    node->min = readVec3(r);
    node->max = readVec3(r);
    node->center = readVec3(r);
    r.skip(4);
    const u16 indices = r.readU16();
    for (u16 i = 0; i < indices; i++) node->vertices.push_back(r.readU16());
    const u16 children = r.readU16();
    if (children > 2) throw Gear::LoadError("bind-space tree node with more than two children");
    for (u16 i = 0; i < children; i++) node->child[i] = readBindTree(r, depth + 1);

    return node;
}

// A bind's shape data (0x859860): u32 aslotVersion, then u8-tagged fields until 0xFF.
void readBindShape(LyN::Resource::Reader& r, SoundField::Bind& b) {
    const u32 version = r.readU32();
    if (version < 6 || version >= 10)
        throw Gear::LoadError(Gear::format("bind shape version %u not supported", version));
    b.hasShape = true;
    b.aslotVersion = version;

    for (;;) {
        const u8 tag = r.readU8();
        if (tag == 0xFF) break;
        switch (tag) {
            case 1:
                b.tree = readBindTree(r);
                break;  // 0x859860 -> 0x835F40
            case 2: {  // mu_VectCount, then 2 points each
                const u32 n = r.readU32();
                for (u32 i = 0; i < 2 * n; i++) b.vects.push_back(readVec3(r));
                break;
            }
            case 3:
                b.type = r.readU32();
                break;  // m_loadedBindType
            case 4: {
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.depths.push_back(r.readF32());
                if (n == 1) b.depths.push_back(0.0f);  // 0x859860: a single depth is the first of two, the second 0
                break;
            }
            case 5: {
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.angles.push_back(r.readF32());
                break;
            }
            case 6: {  // curve references
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.curves.push_back(r.readU32());
                break;
            }
            case 7:  // bounding box (0x548740)
                b.boxMin = readVec3(r);
                b.boxMax = readVec3(r);
                b.boxCenter = readVec3(r);
                r.skip(4);

                break;
            case 8:
                b.transitionFlag = r.readU32();
                break;  // mu_TransitionFlag
            case 9:  // +0x48, +0x4C
                b.midFraction[0] = r.readF32();
                b.midFraction[1] = r.readF32();
                break;
            default:
                throw Gear::LoadError(Gear::format("bind shape tag %u not supported", tag));
        }
    }

    // Older data (0x859860's tail): a type 4 shape before version 7 has four depths, the last two copying the
    // first two; a type 5 line before version 8 has one depth, the second copying it; a shape without depths
    // gets the type's: four of 2.0 for a door quad, (2, 4, 2, 4) for a type 3, (0.25, 0.5, 0.25, 0.5) for a
    // perimeter, (1, 0) for a line.
    if (version < 7 && b.type == 4 && b.depths.size() >= 2)
        b.depths.assign({b.depths[0], b.depths[1], b.depths[0], b.depths[1]});
    if (version < 8 && b.type == 5 && !b.depths.empty()) b.depths.assign({b.depths[0], b.depths[0]});
    if (b.depths.empty()) {
        if (b.type == 2 || b.type == 6)
            b.depths.assign(4, 2.0f);
        else if (b.type == 3)
            b.depths.assign({2.0f, 4.0f, 2.0f, 4.0f});
        else if (b.type == 4)
            b.depths.assign({0.25f, 0.5f, 0.25f, 0.5f});
        else if (b.type == 5)
            b.depths.assign({1.0f, 0.0f});
    }

    finishBindShape(b);
}

// A bind (0x84BAD0).
SoundField::Bind readBind(LyN::Resource::Reader& r) {
    SoundField::Bind b;
    b.uid = r.readU32();
    r.skip(4);  // u_Color
    b.name = r.readFixedString(0x40);
    const u32 t = r.readU32();
    const u32 version = t >> 16, has = t & 0xFFFF;
    if (version < 4) {
        if (has) {
            r.readU32();  // data type
            readBindShape(r, b);
        }

        if (version < 3) r.skip(size_t(r.readU32()) * 4);
        if (version) b.sharedSlot = r.readU32();
    } else if (has) {
        b.sharedSlot = r.readU32();
        if (r.readU8()) readBindShape(r, b);
    }

    return b;
}

SoundField::Area readArea(LyN::Resource::Reader& r) {
    SoundField::Area a;
    a.uid = r.readU32();
    r.skip(4);
    a.name = r.readFixedString(0x40);
    const u32 version = r.readU32() >> 16;
    if (version < 4) {
        if (version < 3) r.skip(size_t(r.readU32()) * 4);
        if (version) r.readU32();
    }

    return a;
}

}  // namespace

const SoundField::Bind* SoundField::shapeOf(u32 layer, const Bind& b) const {
    if (b.hasShape) return &b;
    if (!b.sharedSlot) return nullptr;
    for (const Layer& l : layers) {
        for (const Bind& o : l.binds) {
            if (o.hasShape && o.sharedSlot == b.sharedSlot) return &o;
        }
    }

    return nullptr;
}

SoundField parseSoundField(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNF");
    const u32 v = resource.version();  // snfVersion
    LyN::Resource::Reader r(resource.data());
    LyN::K3D::readModifierHeader(r);
    SoundField f;

    // Layers (0x835360).
    f.dataVersion = r.readU32();
    u32 shareAllBinds = 0;
    if (f.dataVersion == 2)
        shareAllBinds = r.readU32();
    else if (f.dataVersion >= 3)
        f.linkNewBinds = r.readU32();
    const u32 layerCount = f.dataVersion == 0 ? 1 : 2;
    for (u32 l = 0; l < layerCount; l++) {
        SoundField::Layer& layer = f.layers[l];
        if (!shareAllBinds || l == 0) {
            const u32 n = r.readU32();  // m_layer[faceIndex].u_BindCount
            for (u32 i = 0; i < n; i++) layer.binds.push_back(readBind(r));
        } else {
            layer.binds = f.layers[0].binds;
        }

        const u32 n = r.readU32();  // m_layer[faceIndex].u_AreaCount
        for (u32 i = 0; i < n; i++) layer.areas.push_back(readArea(r));
    }

    size_t at = r.pos();
    f.meshKey = resource.keyAt(at, r.readU32());  // m_ref.m_key
    for (f32& m : f.matrix) m = r.readF32();
    f.offset = readVec3(r);

    // Tail (0x7A48D0).
    if (v < 6) {
        r.readU32();          // u_Id
    } else {
        r.readU8();           // the activator (0x846F50): a micro id or an object
        r.readU32();
    }

    for (int i = 0; i < 2; i++) {
        at = r.pos();
        f.banks[i] = resource.keyAt(at, r.readU32());
        if (v < 2) break;
    }

    if (v != 0) f.activatorZ = r.readF32();
    if (v >= 3) {
        for (SoundField::Layer& layer : f.layers) {
            for (size_t i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(r.readU32());
        }
    }

    if (v > 3) f.flags = r.readU32();  // newSNF->m_snfFlags
    if (v > 6) f.rayDepth = r.readF32();
    for (SoundField::Layer& layer : f.layers) {
        if (layer.sortedBinds.size() != layer.binds.size()) {
            layer.sortedBinds.clear();
            for (u32 i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(i);
        }

        for (u32& i : layer.sortedBinds) {
            if (i >= layer.binds.size()) i = 0;
        }
    }

    return f;
}

// The global SNF manager's update (0x7380B0, docs/formats/sound.md, Sound fields, Runtime): the fields
// of a level are not independent. Per layer one field is picked for the listener, the others stand
// down or follow it.
namespace {

using Field = SoundWorld::Field;
using Candidate = GlobalSnf::Candidate;

// 0x737A40: beside the winning bind, the area (or bind) at each of its side points, probed in every
// field of the list (the winner first); a bind there wins over an area it reaches over, and a higher
// area over a lower. Only the entries of fields the probe met stay set.
void probeSides(GlobalSnf& g, u32 layer, Field& winner, int bindIdx, const std::vector<Field*>& list) {
    const SoundField::Bind* shape = winner.shapeAt(layer, bindIdx);
    if (!shape) return;
    Gear::Vec3 points[4];
    const int n = bindShapeSidePoints(*shape, points);
    const SoundField::Bind& bindRec = winner.field.layers[layer].binds[size_t(bindIdx)];

    for (int i = 0; i < n; i++) {
        const Gear::Vec3 world = fieldToWorld(winner, points[i]);
        Candidate& entry = g.sides[layer][i];
        entry = {};
        for (Field* other : list) {
            // into this field's space (0x6DF500), where the ray (0x6DD790) and the bind tests start
            const Gear::Vec3 local = worldToField(*other, world);
            const auto probe = castFromField(*other, local);
            if (shape->transitionFlag & 4) {
                const SoundField::Layer& L = other->field.layers[layer];
                for (u32 idx : L.sortedBinds) {
                    if (other == &winner && &L.binds[idx] == &bindRec) continue;
                    const SoundField::Bind* s = other->field.shapeOf(layer, L.binds[idx]);
                    if (!s || !bindShapeHolds(*s, local)) continue;
                    const f32 top = fieldToWorld(*other, s->boxMax).z;
                    if (!probe || probe->world.z < top) entry = {other, top, 2, i32(L.binds[idx].uid)};

                    break;
                }
            }

            if (probe && (entry.kind == 0 || entry.z < probe->world.z))
                entry = {other, probe->world.z, 1, i32(probe->area[layer])};
        }
    }
}

// 0x737800: each field of the list takes the state the pick gives it, and its layer follows
void applyPick(System& system, GlobalSnf& g, u32 layer, const Candidate& best, const std::vector<Field*>& list) {
    for (Field* f : list) {
        SoundWorld::Field::Layer& st = f->layers[layer];
        bool changed = false;
        if (best.field == f) {
            changed = st.uid != best.uid;
            if (changed) {
                st.uid = best.uid;
                st.state = best.kind;
            }
        } else if (best.field == nullptr) {
            if (st.state != 0) {
                st.state = 0;
                st.uid = -1;
                changed = true;
            }
        } else if (best.kind == 2) {
            if (g.sides[layer][0].field == f || g.sides[layer][1].field == f) {
                if (st.state != 3 || st.uid != best.uid) {
                    st.state = 3;
                    st.uid = best.uid;
                    changed = true;
                }
            } else {
                changed = st.state != 0;
                if (changed) {
                    st.state = 0;
                    st.uid = -1;
                }
            }
        } else if (st.state != 0) {
            st.state = 0;
            st.uid = -1;
            changed = true;
        }

        if (changed) layerChanged(system, *f, layer, &g);
        layerUpdate(system, *f, layer, &g);
    }
}

}  // namespace

void globalSnfUpdate(System& system, std::vector<Field*>& fields) {
    if (fields.empty()) return;
    GlobalSnf g;

    // 0x738400: each field's finds, the highest area (or bind top) of each layer winning; the first
    // field keeps a tie
    Candidate best[2];
    for (Field* f : fields) {
        Candidate cand[2];
        if (!fieldCandidates(*f, cand)) continue;
        for (int l = 0; l < 2; l++) {
            if (best[l].kind == 0)
                best[l] = cand[l];
            else if (cand[l].kind != 0 && best[l].z < cand[l].z)
                best[l] = cand[l];
        }
    }

    for (u32 l = 0; l < 2; l++) {
        std::vector<Field*> list = fields;
        if (best[l].field && best[l].kind == 2) {
            Field* winner = best[l].field;
            g.winner[l] = winner;

            // the winner first, the field it replaces taking its place
            const auto at = std::find(list.begin(), list.end(), winner);
            if (at != list.end()) {
                *at = list[0];
                list[0] = winner;
            }

            int bind = -1;
            const auto& binds = winner->field.layers[l].binds;
            for (size_t i = 0; i < binds.size(); i++)
                if (i32(binds[i].uid) == best[l].uid) {
                    bind = int(i);
                    break;
                }
            if (bind >= 0) probeSides(g, l, *winner, bind, list);
        }

        applyPick(system, g, l, best[l], list);
    }
}

namespace {
// The field's object, from its sound field modifier (class 23); 0 for anything else
u32 fieldObject(MDF* field) {
    const LyN::Objects::Modifier* m = LyN::Objects::Modifier::from(field);
    return m && m->type() == kComponentSoundField ? m->objectKey() : 0;
}
}  // namespace

i32 SnfInterface::areaCurrentGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->areaCurrent(key, layer) : -1;
}

i32 SnfInterface::bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) {
    const u32 key = fieldObject(field);
    for (i32& a : areas) a = -1;
    return world_ && key ? world_->bindAreas(key, layer, areas) : 0;
}

i32 SnfInterface::bindCurrentGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->bindCurrent(key, layer) : -1;
}

f32 SnfInterface::progressionGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->progression(key, layer) : 0.0f;
}

void SnfInterface::bindOpenSet(MDF* field, u32 layer, i32 bind, f32 level) {
    const u32 key = fieldObject(field);
    if (world_ && key) world_->bindOpenSet(key, layer, bind, level);
}

i32 SnfInterface::bindFind(MDF* field, u32 layer, const Gear::Vec3* point, f32 height) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->bindFind(key, layer, *point, height) : -1;
}

i32 SnfInterface::areaFind(MDF* field, u32 layer, const Gear::Vec3* point) {
    const u32 key = fieldObject(field);
    return world_ && key && point ? world_->areaFind(key, layer, *point) : -1;
}

}  // namespace LyN::Sound
