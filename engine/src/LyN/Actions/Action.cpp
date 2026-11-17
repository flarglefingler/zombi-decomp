#include "Actions/Action.h"

#include "Gear/Logging/Log.h"
#include "EdgeAnimation/Quaternion.h"
#include "Math/matrix.h"

// Action (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Action.cpp                         (no class of its own)
//   ActionKit.cpp                      (no class of its own)
//   MagicBox.cpp                       (no class of its own)

namespace LyN::Actions {

namespace {

// 0x6E8490: u32 numNodes2go, then depth first while nodes remain: u32 type, u32 handle, u32
// parent handle, [a byte for versions 0x3A..0x3B, 0x77A5B0], the node's data (vt+0x44), u32
// numChilds; u32 numIds + (u32 id, u32 handle) each (version > 0x38); u32 num_vars + per variable
// u32 key, u32 type (0 i32, 1 f32, 2 vec3), the value (0x77A010).
TreeData readTree(LyN::Resource::Reader& r, u32 version) {
    TreeData t;

    u32 toGo = r.readU32();
    while (toGo) {
        toGo--;
        TreeData::Node n;
        n.type = r.readU32();
        n.handle = r.readU32();
        n.parent = i32(r.readU32());
        if (version == 0x3A || version == 0x3B) r.skip(1);
        switch (n.type) {
            case 4:
                n.trlKey = r.readU32();
                break;  // 0x782400
            case 5: {                               // 0x77FAC0
                const u32 count = r.readU32();
                for (u32 i = 0; i < count; i++) n.weights.push_back(r.readF32());
                n.lead = i32(r.readU32());
                n.mixFlags = r.readU32();
                n.mode = i8(r.readU8());
                const u32 bindings = r.readU32();
                for (u32 i = 0; i < bindings; i++) {
                    const u32 slot = r.readU32();
                    n.bindings.emplace_back(slot, r.readU32());
                }

                break;
            }
            case 8:  // 0x784160
                n.mixSpeed = r.readF32();
                n.hasCtrlVar = r.readU32() != 0;
                if (n.hasCtrlVar) n.ctrlVar = r.readU32();
                break;
            default:
                if (n.type < 2 || n.type > 10) throw Gear::LoadError(Gear::format("ACT: node type %u", n.type));
        }

        toGo += r.readU32();
        t.nodes.push_back(std::move(n));
    }

    if (version > 0x38) {
        const u32 ids = r.readU32();
        for (u32 i = 0; i < ids; i++) {
            const u32 id = r.readU32();
            t.ids.emplace_back(id, r.readU32());
        }
    }

    const u32 vars = r.readU32();
    for (u32 i = 0; i < vars; i++) {
        TreeData::Variable v;
        v.key = r.readU32();
        v.type = r.readU32();
        const int words = version < 0x38 || v.type == 2 ? 3 : 1;
        for (int k = 0; k < words; k++) v.value[k] = r.readU32();
        t.variables.push_back(v);
    }

    return t;
}

}  // namespace

Item::Range Item::range() const {
    Range r;
    if (!trlKey || !trl) return r;
    r.end = trl->duration();
    if (byte10 == 0xFF || (trl->flags() & 2) == 0) return r;
    for (const LyN::EdgeAnimation::SignalList& list : trl->signalLists()) {
        if (list.id != kSpanSignalList) continue;
        if (byte10 < list.signals.size()) {
            r.start = list.signals[byte10].time;
            r.end = r.start + list.signals[byte10].length;
        }

        break;
    }

    return r;
}

const Transition* Item::transition(u16 dest) const {
    for (const Transition& t : transitions)
        if (t.destAction == dest) return &t;
    return nullptr;
}

Action Action::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("ACT");
    const u32 version = resource.version();
    if (version < 0x3A) throw Gear::LoadError(Gear::format("ACT version %u isn't read", version));
    LyN::Resource::Reader r(resource.data());
    Action a;
    a.loopItem = r.readU8();
    const u32 count = r.readU8();
    a.byte3 = r.readU8();
    a.editorFlags = r.readU32();
    for (u32 i = 0; i < count; i++) {
        // 0x836A80
        Item it;
        it.trlKey = r.readU32();
        const u32 transitions = r.readU16();
        for (u32 t = 0; t < transitions; t++) {
            Transition tr;
            tr.destAction = r.readU16();
            tr.transAction = r.readU16();
            tr.blendFrames = r.readU8();
            tr.flags = r.readU8();
            it.transitions.push_back(tr);
        }

        it.customFlags = r.readU16();
        it.byte10 = r.readU8();
        it.repeats = r.readU8();
        it.blendFrames = r.readU8();
        it.byte13 = r.readU8();
        it.freqMul = r.readF32();
        if (r.readU8()) it.tree = readTree(r, version);
        a.items.push_back(std::move(it));
    }

    if (r.remaining()) throw Gear::LoadError(Gear::format("ACT: %zu bytes left over", r.remaining()));
    return a;
}

u32 Kit::trackListKey(const LyN::EdgeAnimation::Animation* animation) const {
    for (const auto& [key, t] : trackLists_)
        if (t && t->hasAnimation() && &t->animation() == animation) return key;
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
    if (ack.version() < 4) throw Gear::LoadError(Gear::format("ACK version %u isn't read", ack.version()));
    LyN::Resource::Reader r(ack.data());
    const u32 numActions = r.readU32();
    auto kit = std::make_shared<Kit>();

    auto trackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;
        auto it = kit->trackLists_.find(key);
        if (it == kit->trackLists_.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> t;
            try {
                t = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                    LyN::EdgeAnimation::AnimationTrackList::load(read(key)));
            } catch (const std::exception& e) {
                Gear::logCoded("ACT", Gear::Severity::Warning, 9001, "action kit %s: %s", library.nameOf(key).c_str(),
                               e.what());
            }
            it = kit->trackLists_.emplace(key, std::move(t)).first;
        }
        return it->second.get();
    };
    for (u32 i = 0; i < numActions && i < ack.refs().size(); i++) {
        const LyN::Resource::Ref& ref = ack.refs()[i];
        if (ref.role >= kActionSlots) continue;
        std::unique_ptr<Action> a;
        try {
            a = std::make_unique<Action>(Action::load(read(ref.key)));
        } catch (const std::exception& e) {
            Gear::logCoded("ACT", Gear::Severity::Warning, 9002, "action %s: %s", library.nameOf(ref.key).c_str(),
                           e.what());
            continue;
        }

        for (Item& it : a->items) {
            it.trl = trackList(it.trlKey);
            if (it.tree)
                for (TreeData::Node& n : it.tree->nodes)
                    if (n.type == 4) n.trl = trackList(n.trlKey);
        }

        kit->actions_[ref.role] = std::move(a);
    }

    return kit;
}

Gear::Mat4 magicBoxSample(const LyN::EdgeAnimation::Animation& animation, const LyN::EdgeAnimation::Skeleton& skeleton,
                          f32 time, u32 joint) {
    // 0x6E2C40 on 0xAA5040 -> 0xAA45B0
    const LyN::EdgeAnimation::JointPose p = animation.evaluateJoint(time, skeleton, joint);
    const LyN::EdgeAnimation::Quat& q = p.rotation;
    const f32 len = (q.x * q.x + q.z * q.z) + (q.y * q.y + q.w * q.w);
    const f32 r = LyN::EdgeAnimation::rsqrtEstimate(len);

    auto unit = [&](f32 c) {
        const f32 u = r * c;
        return u + (0.5f - (r * r) * (0.5f * len)) * u;
    };

    const f32 x = unit(q.x), y = unit(q.y), z = unit(q.z), w = unit(q.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 sx = p.scale[0], sy = p.scale[1], sz = p.scale[2];
    Gear::Mat4 m;
    const f32 v[16] = {((1.0f - z * z2) - y * y2) * sx,
                       (x * y2 + z2 * w) * sx,
                       (z * x2 - y2 * w) * sx,
                       0.0f * sx,
                       (x * y2 - z2 * w) * sy,
                       ((1.0f - x * x2) - z * z2) * sy,
                       (y * z2 + x2 * w) * sy,
                       0.0f * sy,
                       (z * x2 + y2 * w) * sz,
                       (y * z2 - x2 * w) * sz,
                       ((1.0f - y * y2) - x * x2) * sz,
                       0.0f * sz,
                       p.translation[0],
                       p.translation[1],
                       p.translation[2],
                       1.0f};

    for (int i = 0; i < 16; i++) m.m[i] = v[i];
    return m;
}

Gear::Mat4 magicBoxDelta(const Gear::Mat4& P, const Gear::Mat4& J) {
    // 0x7818B0: the rigid inverse of the previous sample (no scale handled)
    Gear::Mat4 I;
    const f32 I0[4] = {P.m[0], P.m[4], P.m[8], 0.0f}, I1[4] = {P.m[1], P.m[5], P.m[9], 0.0f},
              I2[4] = {P.m[2], P.m[6], P.m[10], 0.0f};
    const f32 nx = -P.m[12], ny = -P.m[13], nz = -P.m[14];
    const f32 one[4] = {0, 0, 0, 1};

    for (int c = 0; c < 4; c++) {
        I.m[c] = I0[c];
        I.m[4 + c] = I1[c];
        I.m[8 + c] = I2[c];
        I.m[12 + c] = ((I0[c] * nx + one[c]) + I1[c] * ny) + I2[c] * nz;
    }

    return LyN::Math::mulAffine(J, I);  // 0xB6AD40
}

void magicBoxCompose(Gear::Mat4& acc, const Gear::Mat4& child) {
    Gear::Mat4 t;
    LyN::Math::mul3x3(t, acc, child);  // 0x4B0D20
    t.m[3] = t.m[7] = t.m[11] = 0.0f;
    t.m[12] = acc.m[12] + child.m[12];
    t.m[13] = acc.m[13] + child.m[13];
    t.m[14] = acc.m[14] + child.m[14];
    t.m[15] = 1.0f;
    acc = t;
}

}  // namespace LyN::Actions
