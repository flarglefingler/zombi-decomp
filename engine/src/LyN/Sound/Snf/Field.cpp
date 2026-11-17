#include "Sound/Snf/Field.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "K3D/Lights.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SoundWorld.h"

// Sound fields (source), in three parts:
//   1. the parser of the .snf resource (parseSoundField, SoundField::shapeOf: 0x7A48D0, 0x835360, 0x84BAD0, 0x859860),
//   2. the global field manager that picks, per layer, the one field the listener is over (globalSnfUpdate: 0x7380B0),
//   3. the engine's snf::Interface the gamecode's doors call (SnfInterface).
// Was: Field.cpp (the parser), GlobalSnf.cpp (the global field manager), SnfInterface.cpp (the interface).

namespace LyN::Sound {

namespace {

using Field = SoundWorld::Field;
using Candidate = GlobalSnf::Candidate;

// The parser's limits and layout versions.
constexpr unsigned kMaxBindTreeDepth = 64;      // the loader's own guard against a runaway tree [I]
constexpr u16 kMaxBindTreeChildren = 2;         // 0x835E00's node has room for two (+0x24, +0x28)
constexpr size_t kNameBytes = 0x40;             // a bind's or an area's fixed name field (0x84BAD0)
constexpr u32 kVersionShift = 16;               // a bind's (or area's) layout version is the high half of a u32
constexpr u32 kLowHalfMask = 0xFFFF;            // and its "has a shape" count the low half
constexpr u32 kBindVersionSharedSlotFirst = 4;  // from this version the shared slot tag precedes a shape flag byte
constexpr u32 kBindVersionNoLegacyList = 3;     // below it a list of u32s (skipped) follows the shape data

// A bind shape's u8-tagged fields (0x859860) and its version range.
constexpr u8 kShapeTagEnd = 0xFF;
constexpr u8 kShapeTagTree = 1;
constexpr u8 kShapeTagVects = 2;
constexpr u8 kShapeTagType = 3;
constexpr u8 kShapeTagDepths = 4;
constexpr u8 kShapeTagAngles = 5;
constexpr u8 kShapeTagCurves = 6;
constexpr u8 kShapeTagBox = 7;
constexpr u8 kShapeTagTransitionFlag = 8;
constexpr u8 kShapeTagMidFraction = 9;
constexpr u32 kShapeVersionFirst = 6;       // the first supported aslotVersion
constexpr u32 kShapeVersionPastLast = 10;   // the first unsupported one
constexpr u32 kShapeVersionFourDepths = 7;  // below it a type 4 shape has two depths, copied to make four
constexpr u32 kShapeVersionLineDepths = 8;  // below it a type 5 line has one depth, copied to make two
constexpr size_t kSingleDepthCount = 1;     // tag 4 holding one depth: the second is 0

// The bind types (m_loadedBindType, 0x835C40) the defaults below are given for.
constexpr u32 kBindTypeDoorQuad = 2;
constexpr u32 kBindTypeThree = 3;  // [I] no name in the exe: the type whose default depths are (2, 4, 2, 4)
constexpr u32 kBindTypePerimeter = 4;
constexpr u32 kBindTypeLine = 5;
constexpr u32 kBindTypeSix = 6;    // a mid-line shape; its default depths are those of a door quad

// The depths a shape without any gets (0x859860's tail).
constexpr size_t kDoorQuadDepthCount = 4;
constexpr f32 kDoorQuadDepth = 2.0f;
constexpr f32 kThreeNearDepth = 2.0f;
constexpr f32 kThreeFarDepth = 4.0f;
constexpr f32 kPerimeterNearDepth = 0.25f;
constexpr f32 kPerimeterFarDepth = 0.5f;
constexpr f32 kLineFirstDepth = 1.0f;

// A sound field's versions (snfVersion, from the resource header; dataVersion, from the layers' data).
constexpr u32 kDataVersionSharedBinds = 2;   // dataVersion 2: a flag says the layers share their binds
constexpr u32 kDataVersionLinkNewBinds = 3;  // from 3: a linkNewBinds word instead
constexpr u32 kSnfVersionSecondBank = 2;     // 0x7A48D0: from this version the field names two banks
constexpr u32 kSnfVersionSortedBinds = 3;    // from 3 the bind test order is stored
constexpr u32 kSnfVersionFlags = 4;          // from 4 the m_snfFlags word follows
constexpr u32 kSnfVersionActivator = 6;      // from 6 the tail has the activator byte (0x846F50) before its u32
constexpr u32 kSnfVersionRayDepth = 7;       // from 7 the area ray's depth is stored

// 0x737A40: bit 2 of mu_TransitionFlag makes the probe beside a bind test the binds of every field there too, not only
// the areas [I] (the bit's own name is not known)
constexpr u32 kTransitionFlagProbeBinds = 4;

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) { return {reader.readF32(), reader.readF32(), reader.readF32()}; }

// 0x835F40: tag 1's bind-space tree, one node: a box (0x548740: min, max, centre, then a 4-byte stream
// operation), a u16 count of vertex indices and that many u16s, then a u16 count of children and each child
// node in turn. Each node is a 0x30-byte object (0x835E00) with room for two children (+0x24, +0x28) before
// its index list (+0x2C): a third would overwrite the list's pointer, so the loader rejects it.
std::shared_ptr<const BindTreeNode> readBindTree(LyN::Resource::Reader& reader, unsigned depth = 0) {
    if (depth > kMaxBindTreeDepth) throw Gear::LoadError("bind-space tree too deep");

    auto node = std::make_shared<BindTreeNode>();
    node->min = readVec3(reader);
    node->max = readVec3(reader);
    node->center = readVec3(reader);
    reader.skip(4);

    const u16 indexCount = reader.readU16();
    for (u16 i = 0; i < indexCount; i++) node->vertices.push_back(reader.readU16());

    const u16 childCount = reader.readU16();
    if (childCount > kMaxBindTreeChildren) throw Gear::LoadError("bind-space tree node with more than two children");
    for (u16 i = 0; i < childCount; i++) node->child[i] = readBindTree(reader, depth + 1);

    return node;
}

// A bind's shape data (0x859860): u32 aslotVersion, then u8-tagged fields until 0xFF.
void readBindShape(LyN::Resource::Reader& reader, SoundField::Bind& bind) {
    const u32 version = reader.readU32();
    if (version < kShapeVersionFirst || version >= kShapeVersionPastLast)
        throw Gear::LoadError(Gear::format("bind shape version %u not supported", version));

    bind.hasShape = true;
    bind.aslotVersion = version;

    for (;;) {
        const u8 tag = reader.readU8();
        if (tag == kShapeTagEnd) break;

        switch (tag) {
            case kShapeTagTree:  // 0x859860 -> 0x835F40
                bind.tree = readBindTree(reader);
                break;

            case kShapeTagVects: {  // mu_VectCount, then 2 points each
                const u32 count = reader.readU32();
                for (u32 i = 0; i < 2 * count; i++) bind.vects.push_back(readVec3(reader));
                break;
            }

            case kShapeTagType:  // m_loadedBindType
                bind.type = reader.readU32();
                break;

            case kShapeTagDepths: {
                const u8 count = reader.readU8();
                for (u8 i = 0; i < count; i++) bind.depths.push_back(reader.readF32());

                // 0x859860: a single depth is the first of two, the second 0
                if (count == kSingleDepthCount) bind.depths.push_back(0.0f);
                break;
            }

            case kShapeTagAngles: {
                const u8 count = reader.readU8();
                for (u8 i = 0; i < count; i++) bind.angles.push_back(reader.readF32());
                break;
            }

            case kShapeTagCurves: {  // curve references
                const u8 count = reader.readU8();
                for (u8 i = 0; i < count; i++) bind.curves.push_back(reader.readU32());
                break;
            }

            case kShapeTagBox:  // bounding box (0x548740)
                bind.boxMin = readVec3(reader);
                bind.boxMax = readVec3(reader);
                bind.boxCenter = readVec3(reader);
                reader.skip(4);

                break;

            case kShapeTagTransitionFlag:  // mu_TransitionFlag
                bind.transitionFlag = reader.readU32();
                break;

            case kShapeTagMidFraction:  // +0x48, +0x4C
                bind.midFraction[0] = reader.readF32();
                bind.midFraction[1] = reader.readF32();
                break;

            default:
                throw Gear::LoadError(Gear::format("bind shape tag %u not supported", tag));
        }
    }

    // Older data (0x859860's tail): a type 4 shape before version 7 has four depths, the last two copying the
    // first two; a type 5 line before version 8 has one depth, the second copying it; a shape without depths
    // gets the type's: four of 2.0 for a door quad, (2, 4, 2, 4) for a type 3, (0.25, 0.5, 0.25, 0.5) for a
    // perimeter, (1, 0) for a line.
    if (version < kShapeVersionFourDepths && bind.type == kBindTypePerimeter && bind.depths.size() >= 2)
        bind.depths.assign({bind.depths[0], bind.depths[1], bind.depths[0], bind.depths[1]});

    if (version < kShapeVersionLineDepths && bind.type == kBindTypeLine && !bind.depths.empty())
        bind.depths.assign({bind.depths[0], bind.depths[0]});

    if (bind.depths.empty()) {
        if (bind.type == kBindTypeDoorQuad || bind.type == kBindTypeSix)
            bind.depths.assign(kDoorQuadDepthCount,
                               f32(kDoorQuadDepth));  // a copy of the constant: its address would load it from memory
        else if (bind.type == kBindTypeThree)
            bind.depths.assign({kThreeNearDepth, kThreeFarDepth, kThreeNearDepth, kThreeFarDepth});
        else if (bind.type == kBindTypePerimeter)
            bind.depths.assign({kPerimeterNearDepth, kPerimeterFarDepth, kPerimeterNearDepth, kPerimeterFarDepth});
        else if (bind.type == kBindTypeLine)
            bind.depths.assign({kLineFirstDepth, 0.0f});
    }

    finishBindShape(bind);
}

// A bind (0x84BAD0).
SoundField::Bind readBind(LyN::Resource::Reader& reader) {
    SoundField::Bind bind;
    bind.uid = reader.readU32();
    reader.skip(4);  // u_Color
    bind.name = reader.readFixedString(kNameBytes);

    const u32 versionAndShapeFlag = reader.readU32();
    const u32 version = versionAndShapeFlag >> kVersionShift;
    const u32 hasShapeData = versionAndShapeFlag & kLowHalfMask;

    if (version < kBindVersionSharedSlotFirst) {
        if (hasShapeData) {
            reader.readU32();  // data type
            readBindShape(reader, bind);
        }

        if (version < kBindVersionNoLegacyList) reader.skip(size_t(reader.readU32()) * sizeof(u32));
        if (version) bind.sharedSlot = reader.readU32();
    } else if (hasShapeData) {
        bind.sharedSlot = reader.readU32();
        if (reader.readU8()) readBindShape(reader, bind);
    }

    return bind;
}

SoundField::Area readArea(LyN::Resource::Reader& reader) {
    SoundField::Area area;
    area.uid = reader.readU32();
    reader.skip(4);
    area.name = reader.readFixedString(kNameBytes);

    const u32 version = reader.readU32() >> kVersionShift;
    if (version < kBindVersionSharedSlotFirst) {
        if (version < kBindVersionNoLegacyList) reader.skip(size_t(reader.readU32()) * sizeof(u32));
        if (version) reader.readU32();
    }

    return area;
}

// The field's object, from its sound field modifier (class 23); 0 for anything else
u32 fieldObject(MDF* field) {
    const LyN::Objects::Modifier* modifier = LyN::Objects::Modifier::from(field);
    return modifier && modifier->type() == kComponentSoundField ? modifier->objectKey() : 0;
}

// 0x737A40: beside the winning bind, the area (or bind) at each of its side points, probed in every
// field of the list (the winner first); a bind there wins over an area it reaches over, and a higher
// area over a lower. Only the entries of fields the probe met stay set.
void probeSides(GlobalSnf& global, u32 layer, Field& winner, int bindIndex, const std::vector<Field*>& list) {
    const SoundField::Bind* shape = winner.shapeAt(layer, bindIndex);
    if (!shape) return;

    Gear::Vec3 points[4];
    const int sideCount = bindShapeSidePoints(*shape, points);
    const SoundField::Bind& winnerBind = winner.field.layers[layer].binds[size_t(bindIndex)];

    for (int i = 0; i < sideCount; i++) {
        const Gear::Vec3 world = fieldToWorld(winner, points[i]);
        Candidate& entry = global.sides[layer][i];
        entry = {};

        for (Field* other : list) {
            // into this field's space (0x6DF500), where the ray (0x6DD790) and the bind tests start
            const Gear::Vec3 local = worldToField(*other, world);
            const auto probe = castFromField(*other, local);

            if (shape->transitionFlag & kTransitionFlagProbeBinds) {
                const SoundField::Layer& otherLayer = other->field.layers[layer];

                for (u32 bindIdx : otherLayer.sortedBinds) {
                    if (other == &winner && &otherLayer.binds[bindIdx] == &winnerBind) continue;

                    const SoundField::Bind* otherShape = other->field.shapeOf(layer, otherLayer.binds[bindIdx]);
                    if (!otherShape || !bindShapeHolds(*otherShape, local)) continue;

                    const f32 top = fieldToWorld(*other, otherShape->boxMax).z;
                    if (!probe || probe->world.z < top)
                        entry = {other, top, Candidate::kBind, i32(otherLayer.binds[bindIdx].uid)};

                    break;
                }
            }

            if (probe && (entry.kind == Candidate::kNone || entry.z < probe->world.z))
                entry = {other, probe->world.z, Candidate::kArea, i32(probe->area[layer])};
        }
    }
}

// 0x737800: each field of the list takes the state the pick gives it, and its layer follows
void applyPick(System& system, GlobalSnf& global, u32 layer, const Candidate& best, const std::vector<Field*>& list) {
    for (Field* field : list) {
        Field::Layer& state = field->layers[layer];
        bool changed = false;

        if (best.field == field) {
            changed = state.uid != best.uid;
            if (changed) {
                state.uid = best.uid;
                state.state = best.kind;
            }
        } else if (best.field == nullptr) {
            if (state.state != Field::Layer::kStateNoArea) {
                state.state = Field::Layer::kStateNoArea;
                state.uid = -1;
                changed = true;
            }
        } else if (best.kind == Candidate::kBind) {
            if (global.sides[layer][0].field == field || global.sides[layer][1].field == field) {
                if (state.state != Field::Layer::kStateBesideBind || state.uid != best.uid) {
                    state.state = Field::Layer::kStateBesideBind;
                    state.uid = best.uid;
                    changed = true;
                }
            } else {
                changed = state.state != Field::Layer::kStateNoArea;
                if (changed) {
                    state.state = Field::Layer::kStateNoArea;
                    state.uid = -1;
                }
            }
        } else if (state.state != Field::Layer::kStateNoArea) {
            state.state = Field::Layer::kStateNoArea;
            state.uid = -1;
            changed = true;
        }

        if (changed) layerChanged(system, *field, layer, &global);
        layerUpdate(system, *field, layer, &global);
    }
}

}  // namespace

const SoundField::Bind* SoundField::shapeOf(u32 layer, const Bind& bind) const {
    if (bind.hasShape) return &bind;
    if (!bind.sharedSlot) return nullptr;

    for (const Layer& otherLayer : layers) {
        for (const Bind& other : otherLayer.binds) {
            if (other.hasShape && other.sharedSlot == bind.sharedSlot) return &other;
        }
    }

    return nullptr;
}

SoundField parseSoundField(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNF");
    const u32 snfVersion = resource.version();
    LyN::Resource::Reader reader(resource.data());
    LyN::K3D::readModifierHeader(reader);
    SoundField field;

    // Layers (0x835360).
    field.dataVersion = reader.readU32();
    u32 shareAllBinds = 0;
    if (field.dataVersion == kDataVersionSharedBinds)
        shareAllBinds = reader.readU32();
    else if (field.dataVersion >= kDataVersionLinkNewBinds)
        field.linkNewBinds = reader.readU32();

    const u32 layerCount = field.dataVersion == 0 ? 1 : 2;
    for (u32 layerIndex = 0; layerIndex < layerCount; layerIndex++) {
        SoundField::Layer& layer = field.layers[layerIndex];

        if (!shareAllBinds || layerIndex == 0) {
            const u32 bindCount = reader.readU32();  // m_layer[faceIndex].u_BindCount
            for (u32 i = 0; i < bindCount; i++) layer.binds.push_back(readBind(reader));
        } else {
            layer.binds = field.layers[0].binds;
        }

        const u32 areaCount = reader.readU32();  // m_layer[faceIndex].u_AreaCount
        for (u32 i = 0; i < areaCount; i++) layer.areas.push_back(readArea(reader));
    }

    size_t keyOffset = reader.pos();
    field.meshKey = resource.keyAt(keyOffset, reader.readU32());  // m_ref.m_key
    for (f32& element : field.matrix) element = reader.readF32();
    field.offset = readVec3(reader);

    // Tail (0x7A48D0).
    if (snfVersion < kSnfVersionActivator) {
        reader.readU32();  // u_Id
    } else {
        reader.readU8();  // the activator (0x846F50): a micro id or an object
        reader.readU32();
    }

    for (int i = 0; i < 2; i++) {
        keyOffset = reader.pos();
        field.banks[i] = resource.keyAt(keyOffset, reader.readU32());
        if (snfVersion < kSnfVersionSecondBank) break;
    }

    if (snfVersion != 0) field.activatorZ = reader.readF32();

    if (snfVersion >= kSnfVersionSortedBinds) {
        for (SoundField::Layer& layer : field.layers) {
            for (size_t i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(reader.readU32());
        }
    }

    if (snfVersion >= kSnfVersionFlags) field.flags = reader.readU32();  // newSNF->m_snfFlags
    if (snfVersion >= kSnfVersionRayDepth) field.rayDepth = reader.readF32();

    for (SoundField::Layer& layer : field.layers) {
        if (layer.sortedBinds.size() != layer.binds.size()) {
            layer.sortedBinds.clear();
            for (u32 i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(i);
        }

        for (u32& bindIndex : layer.sortedBinds) {
            if (bindIndex >= layer.binds.size()) bindIndex = 0;
        }
    }

    return field;
}

// The global SNF manager's update (0x7380B0, docs/formats/sound.md, Sound fields, Runtime): the fields
// of a level are not independent. Per layer one field is picked for the listener, the others stand
// down or follow it.
void globalSnfUpdate(System& system, std::vector<Field*>& fields) {
    if (fields.empty()) return;
    GlobalSnf global;

    // 0x738400: each field's finds, the highest area (or bind top) of each layer winning; the first
    // field keeps a tie
    Candidate best[2];
    for (Field* field : fields) {
        Candidate found[2];
        if (!fieldCandidates(*field, found)) continue;

        for (int l = 0; l < 2; l++) {
            if (best[l].kind == Candidate::kNone)
                best[l] = found[l];
            else if (found[l].kind != Candidate::kNone && best[l].z < found[l].z)
                best[l] = found[l];
        }
    }

    for (u32 layerIndex = 0; layerIndex < 2; layerIndex++) {
        std::vector<Field*> list = fields;

        if (best[layerIndex].field && best[layerIndex].kind == Candidate::kBind) {
            Field* winner = best[layerIndex].field;
            global.winner[layerIndex] = winner;

            // the winner first, the field it replaces taking its place
            const auto winnerAt = std::find(list.begin(), list.end(), winner);
            if (winnerAt != list.end()) {
                *winnerAt = list[0];
                list[0] = winner;
            }

            int bind = -1;
            const auto& binds = winner->field.layers[layerIndex].binds;
            for (size_t i = 0; i < binds.size(); i++)
                if (i32(binds[i].uid) == best[layerIndex].uid) {
                    bind = int(i);
                    break;
                }

            if (bind >= 0) probeSides(global, layerIndex, *winner, bind, list);
        }

        applyPick(system, global, layerIndex, best[layerIndex], list);
    }
}

// The engine's snf::Interface: every call finds the sound world's field by the object of the modifier it is given.
i32 SnfInterface::areaCurrentGet(MDF* field, u32 layer) {
    const u32 key = fieldObject(field);
    return world_ && key ? world_->areaCurrent(key, layer) : -1;
}

i32 SnfInterface::bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) {
    const u32 key = fieldObject(field);
    for (i32& area : areas) area = -1;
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
