#include "Actions/Action.h"

#include "Gear/Logging/Log.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "Math/Matrices.h"

// Loading and the arithmetic of the action kit's data (the types are in Action.h):
// the .act reader (Action::load, with the blend tree an item may carry), the item's span and
// transition lookups, the .ack reader (Kit::load, which loads each action into the slot its role
// names and resolves their track lists) and the magic box's three operations (the root motion
// sample, delta and compose that every tree node shares, built with -ffp-contract=off).
// Was: Action.cpp (the action, its items and its tree), ActionKit.cpp (the action kit) and
// MagicBox.cpp (the magic box's move). Spec: docs/formats/animation.md 1.2, 1.3 and 3.7.

namespace LyN::Actions {

namespace {

// ACT file versions (loader 0x807260: only 0x3A and later are read).
constexpr u32 kMinActionVersion = 0x3A;

// Versions 0x3A..0x3B carry a byte after each node's parent (0x77A5B0).
constexpr u32 kFlagByteMinVersion = 0x3A;
constexpr u32 kFlagByteMaxVersion = 0x3B;

// The tree lists its (node id, node handle) pairs above this version.
constexpr u32 kNodeIdsAfterVersion = 0x38;

// Below this version every variable's value is three words.
constexpr u32 kThreeWordVariablesBelowVersion = 0x38;

// ACK versions below 4 (a table of 0x200 entries) don't occur.
constexpr u32 kMinKitVersion = 4;

// Blend tree node types (factory 0x6E8C10); the file's data follows for these three.
constexpr u32 kNodeTypeAnim = 4;      // 0x782400
constexpr u32 kNodeTypeMix = 5;       // 0x77FAC0
constexpr u32 kNodeTypeSpeedMix = 8;  // 0x784160
constexpr u32 kFirstNodeType = 2;
constexpr u32 kLastNodeType = 10;

// A tree variable of type 2 (vec3) has three words of value; the other types one (for versions from 0x38).
constexpr u32 kVariableTypeVec3 = 2;
constexpr int kVec3Words = 3;

// The track list's m_Flags bit that says it has signals (0x8368F0).
constexpr u32 kTrackListHasSignals = 2;

// The log codes of the kit loader's warnings (tag "ACT").
constexpr int kLogTrackListUnreadable = 9001;
constexpr int kLogActionUnreadable = 9002;

// The 4x4 matrix of the magic box, as 16 floats (rows X, Y, Z, T).
constexpr int kMatrixFloats = 16;

// 0x6E8490: u32 numNodes2go, then depth first while nodes remain: u32 type, u32 handle, u32
// parent handle, [a byte for versions 0x3A..0x3B, 0x77A5B0], the node's data (vt+0x44), u32
// numChilds; u32 numIds + (u32 id, u32 handle) each (version > 0x38); u32 num_vars + per variable
// u32 key, u32 type (0 i32, 1 f32, 2 vec3), the value (0x77A010).
TreeData readTree(LyN::Resource::Reader& reader, u32 version) {
    TreeData tree;

    u32 nodesToGo = reader.readU32();
    while (nodesToGo) {
        nodesToGo--;
        TreeData::Node node;
        node.type = reader.readU32();
        node.handle = reader.readU32();
        node.parent = i32(reader.readU32());
        if (version == kFlagByteMinVersion || version == kFlagByteMaxVersion) {
            reader.skip(1);
        }

        switch (node.type) {
            case kNodeTypeAnim:
                node.trlKey = reader.readU32();
                break;  // 0x782400
            case kNodeTypeMix: {  // 0x77FAC0
                const u32 weightCount = reader.readU32();
                for (u32 i = 0; i < weightCount; i++) {
                    node.weights.push_back(reader.readF32());
                }

                node.lead = i32(reader.readU32());
                node.mixFlags = reader.readU32();
                node.mode = i8(reader.readU8());
                const u32 bindingCount = reader.readU32();
                for (u32 i = 0; i < bindingCount; i++) {
                    const u32 slot = reader.readU32();
                    node.bindings.emplace_back(slot, reader.readU32());
                }

                break;
            }
            case kNodeTypeSpeedMix:  // 0x784160
                node.mixSpeed = reader.readF32();
                node.hasCtrlVar = reader.readU32() != 0;
                if (node.hasCtrlVar) {
                    node.ctrlVar = reader.readU32();
                }

                break;
            default:
                if (node.type < kFirstNodeType || node.type > kLastNodeType) {
                    throw Gear::LoadError(Gear::format("ACT: node type %u", node.type));
                }
        }

        nodesToGo += reader.readU32();
        tree.nodes.push_back(std::move(node));
    }

    if (version > kNodeIdsAfterVersion) {
        const u32 idCount = reader.readU32();
        for (u32 i = 0; i < idCount; i++) {
            const u32 id = reader.readU32();
            tree.ids.emplace_back(id, reader.readU32());
        }
    }

    const u32 variableCount = reader.readU32();
    for (u32 i = 0; i < variableCount; i++) {
        TreeData::Variable variable;
        variable.key = reader.readU32();
        variable.type = reader.readU32();
        const int words =
            version < kThreeWordVariablesBelowVersion || variable.type == kVariableTypeVec3 ? kVec3Words : 1;
        for (int k = 0; k < words; k++) {
            variable.value[k] = reader.readU32();
        }

        tree.variables.push_back(variable);
    }

    return tree;
}

}  // namespace

Item::Range Item::range() const {
    Range span;
    if (!trlKey || !trl) return span;

    span.end = trl->duration();
    if (byte10 == kWholeTrackList || (trl->flags() & kTrackListHasSignals) == 0) return span;

    for (const LyN::EdgeAnimation::SignalList& list : trl->signalLists()) {
        if (list.id != kSpanSignalList) continue;

        if (byte10 < list.signals.size()) {
            span.start = list.signals[byte10].time;
            span.end = span.start + list.signals[byte10].length;
        }

        break;
    }

    return span;
}

const Transition* Item::transition(u16 dest) const {
    for (const Transition& transition : transitions) {
        if (transition.destAction == dest) return &transition;
    }

    return nullptr;
}

Action Action::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("ACT");
    const u32 version = resource.version();
    if (version < kMinActionVersion) {
        throw Gear::LoadError(Gear::format("ACT version %u isn't read", version));
    }

    LyN::Resource::Reader reader(resource.data());
    Action action;
    action.loopItem = reader.readU8();
    const u32 itemCount = reader.readU8();
    action.byte3 = reader.readU8();
    action.editorFlags = reader.readU32();
    for (u32 i = 0; i < itemCount; i++) {
        // 0x836A80
        Item item;
        item.trlKey = reader.readU32();
        const u32 transitionCount = reader.readU16();
        for (u32 j = 0; j < transitionCount; j++) {
            Transition transition;
            transition.destAction = reader.readU16();
            transition.transAction = reader.readU16();
            transition.blendFrames = reader.readU8();
            transition.flags = reader.readU8();
            item.transitions.push_back(transition);
        }

        item.customFlags = reader.readU16();
        item.byte10 = reader.readU8();
        item.repeats = reader.readU8();
        item.blendFrames = reader.readU8();
        item.byte13 = reader.readU8();
        item.freqMul = reader.readF32();
        if (reader.readU8()) {
            item.tree = readTree(reader, version);
        }

        action.items.push_back(std::move(item));
    }

    if (reader.remaining()) {
        throw Gear::LoadError(Gear::format("ACT: %zu bytes left over", reader.remaining()));
    }

    return action;
}

u32 Kit::trackListKey(const LyN::EdgeAnimation::Animation* animation) const {
    for (const auto& [key, trackList] : trackLists_) {
        if (trackList && trackList->hasAnimation() && &trackList->animation() == animation) return key;
    }

    return 0;
}

std::shared_ptr<const Kit> Kit::load(const LyN::BigFile::Library& library, u32 ackKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    const LyN::Resource::Resource ack = read(ackKey);
    ack.expectTag("ACK");

    // version >= 4: u32 numActions; the actions are the first numActions entries of the reference
    // table, each loaded (0x807460) into the slot its role names. (Version 0 kits, a table of 0x200
    // entries in the data, don't occur.)
    if (ack.version() < kMinKitVersion) {
        throw Gear::LoadError(Gear::format("ACK version %u isn't read", ack.version()));
    }

    LyN::Resource::Reader reader(ack.data());
    const u32 numActions = reader.readU32();
    auto kit = std::make_shared<Kit>();

    // The track list of that key, read once for the whole kit; null when the key is 0 or the file can't be read
    // (the failure is logged and remembered as an empty entry).
    auto trackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;

        auto cached = kit->trackLists_.find(key);
        if (cached == kit->trackLists_.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> loaded;
            try {
                loaded = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                    LyN::EdgeAnimation::AnimationTrackList::load(read(key)));
            } catch (const std::exception& error) {
                Gear::logCoded("ACT", Gear::Severity::Warning, kLogTrackListUnreadable, "action kit %s: %s",
                               library.nameOf(key).c_str(), error.what());
            }

            cached = kit->trackLists_.emplace(key, std::move(loaded)).first;
        }

        return cached->second.get();
    };

    for (u32 i = 0; i < numActions && i < ack.refs().size(); i++) {
        const LyN::Resource::Ref& ref = ack.refs()[i];
        if (ref.role >= kActionSlots) continue;

        std::unique_ptr<Action> action;
        try {
            action = std::make_unique<Action>(Action::load(read(ref.key)));
        } catch (const std::exception& error) {
            Gear::logCoded("ACT", Gear::Severity::Warning, kLogActionUnreadable, "action %s: %s",
                           library.nameOf(ref.key).c_str(), error.what());
            continue;
        }

        for (Item& item : action->items) {
            item.trl = trackList(item.trlKey);
            if (item.tree) {
                for (TreeData::Node& node : item.tree->nodes) {
                    if (node.type == kNodeTypeAnim) node.trl = trackList(node.trlKey);
                }
            }
        }

        kit->actions_[ref.role] = std::move(action);
    }

    return kit;
}

Gear::Mat4 magicBoxSample(const LyN::EdgeAnimation::Animation& animation, const LyN::EdgeAnimation::Skeleton& skeleton,
                          f32 time, u32 joint) {
    // 0x6E2C40 on 0xAA5040 -> 0xAA45B0
    const LyN::EdgeAnimation::JointPose pose = animation.evaluateJoint(time, skeleton, joint);
    const LyN::EdgeAnimation::Quat& rotation = pose.rotation;
    const f32 lengthSquared =
        (rotation.x * rotation.x + rotation.z * rotation.z) + (rotation.y * rotation.y + rotation.w * rotation.w);
    const f32 inverseLength = LyN::EdgeAnimation::rsqrtEstimate(lengthSquared);

    // One component of the quaternion normalised: the rsqrt estimate with a Newton step.
    auto unit = [&](f32 component) {
        const f32 scaled = inverseLength * component;
        return scaled + (0.5f - (inverseLength * inverseLength) * (0.5f * lengthSquared)) * scaled;
    };

    const f32 x = unit(rotation.x), y = unit(rotation.y), z = unit(rotation.z), w = unit(rotation.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 scaleX = pose.scale[0], scaleY = pose.scale[1], scaleZ = pose.scale[2];
    Gear::Mat4 matrix;

    // Row X, row Y, row Z (each scaled by its axis) and row T (the translation).
    const f32 elements[kMatrixFloats] = {((1.0f - z * z2) - y * y2) * scaleX,
                                         (x * y2 + z2 * w) * scaleX,
                                         (z * x2 - y2 * w) * scaleX,
                                         0.0f * scaleX,
                                         (x * y2 - z2 * w) * scaleY,
                                         ((1.0f - x * x2) - z * z2) * scaleY,
                                         (y * z2 + x2 * w) * scaleY,
                                         0.0f * scaleY,
                                         (z * x2 + y2 * w) * scaleZ,
                                         (y * z2 - x2 * w) * scaleZ,
                                         ((1.0f - y * y2) - x * x2) * scaleZ,
                                         0.0f * scaleZ,
                                         pose.translation[0],
                                         pose.translation[1],
                                         pose.translation[2],
                                         1.0f};

    for (int i = 0; i < kMatrixFloats; i++) {
        matrix.m[i] = elements[i];
    }

    return matrix;
}

Gear::Mat4 magicBoxDelta(const Gear::Mat4& previous, const Gear::Mat4& now) {
    // 0x7818B0: the rigid inverse of the previous sample (no scale handled)
    Gear::Mat4 inverse;
    const f32 inverseRow0[4] = {previous.m[0], previous.m[4], previous.m[8], 0.0f},
              inverseRow1[4] = {previous.m[1], previous.m[5], previous.m[9], 0.0f},
              inverseRow2[4] = {previous.m[2], previous.m[6], previous.m[10], 0.0f};
    const f32 negatedX = -previous.m[12], negatedY = -previous.m[13], negatedZ = -previous.m[14];
    const f32 translationRow[4] = {0, 0, 0, 1};

    for (int c = 0; c < 4; c++) {
        inverse.m[c] = inverseRow0[c];
        inverse.m[4 + c] = inverseRow1[c];
        inverse.m[8 + c] = inverseRow2[c];
        inverse.m[12 + c] =
            ((inverseRow0[c] * negatedX + translationRow[c]) + inverseRow1[c] * negatedY) + inverseRow2[c] * negatedZ;
    }

    return LyN::Math::mulAffine(now, inverse);  // 0xB6AD40
}

void magicBoxCompose(Gear::Mat4& acc, const Gear::Mat4& child) {
    Gear::Mat4 composed;
    LyN::Math::mul3x3(composed, acc, child);  // 0x4B0D20
    composed.m[3] = composed.m[7] = composed.m[11] = 0.0f;
    composed.m[12] = acc.m[12] + child.m[12];
    composed.m[13] = acc.m[13] + child.m[13];
    composed.m[14] = acc.m[14] + child.m[14];
    composed.m[15] = 1.0f;
    acc = composed;
}

}  // namespace LyN::Actions
