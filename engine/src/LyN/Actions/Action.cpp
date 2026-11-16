#include "Actions/Action.h"

#include "Gear/Logging/Log.h"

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

}  // namespace LyN::Actions
