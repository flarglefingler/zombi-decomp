#include "Objects/Object.h"

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

// Object (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Object.cpp                        (no class of its own)
//   group_modifier.cpp                (no class of its own)
//   group.cpp                         (no class of its own)

namespace LyN::Objects {

const LyN::Resource::Ref* Object::component(u32 role) const {
    for (const LyN::Resource::Ref& r : refs) {
        if (r.role == role && r.resolvedByLoader()) return &r;
    }

    return nullptr;
}

std::vector<const LyN::Resource::Ref*> Object::components(u32 role) const {
    std::vector<const LyN::Resource::Ref*> out;
    for (const LyN::Resource::Ref& r : refs) {
        if (r.role == role && r.resolvedByLoader()) out.push_back(&r);
    }

    return out;
}

Object parse(const LyN::Resource::Resource& resource) {
    resource.expectTag("OBJ_");
    if (resource.version() != 12) {
        throw Gear::LoadError(Gear::format("object version %u not supported (only 12)", resource.version()));
    }

    LyN::Resource::Reader r(resource.data());
    Object o;
    o.controlFlags = r.readU32();
    o.customBitsInit = r.readU32();
    o.specialFlags = r.readU32();
    o.specialObject = r.readU8();
    o.dynamicState = r.readU8();
    o.sectoMask = r.readU8();
    u8 exceptions = r.readU8();
    for (u8 i = 0; i < exceptions; i++) o.sectoExceptions.push_back(r.readU16());
    o.listFlagInit = r.readU16();
    o.prefabGroup = r.readU32();
    o.prefabOriginal = r.readU32();
    o.layerId = r.readU32();
    o.applyPrio = r.readU8();
    o.applyAlwaysPrio = r.readU8();
    o.colorTrace = r.readU32();
    o.numTrace = r.readU32();
    o.sizeTrace = r.readF32();
    o.navmeshLayerMask = r.readU8();
    for (u16& s : o.secto) s = r.readU16();
    r.skip(0x40);  // legacy block, read and discarded by the engine

    for (f32& v : o.transform.transform) v = r.readF32();
    for (f32& v : o.transform.rotation) v = r.readF32();
    o.transform.translation = {r.readF32(), r.readF32(), r.readF32()};
    o.transform.flags = r.readU32();

    if (r.readU32() != 0) {  // "c": has a parent
        o.fatherKey = r.readU32();
        o.hierarchyFlags = r.readU32();
    }

    o.componentCount = r.readU32();
    if (r.remaining() != 0) throw Gear::LoadError(Gear::format("%zu unparsed bytes in object", r.remaining()));
    o.refs = resource.refs();
    return o;
}

GroupModifier::GroupModifier(u32 fileKey, u32 objectKey, Group group)
    : Modifier(4, fileKey, objectKey), group_(std::move(group)) {
    // 0x7E0D40 (the loader), at 0x7E0FD4: a member reference whose key is the null key is a hole; the exe writes the
    // line and goes on with the next member
    for (const Group::Member& member : group_.members)
        if (member.key == 0)
            Gear::logCoded("GRP", Gear::Severity::Error, 5029, "GRP modifier $k%08X contains a hole.", fileKey);

    // 0x63EBC0 derives the runtime flags from the modifier's initial bits.
    appliedSet((group_.flags & 1) != 0);
    renderedSet((group_.flags & 4) != 0);
}

GroupModifier::~GroupModifier() {
    for (ObjectRef* ref : members_)
        if (ref->object && ref->object->group == this) ref->object->group = nullptr;
}

void GroupModifier::enterWorld() {
    // 0x7E0B40 / 0x7569F0: install each member's +0x60 before it enters.
    // The host's deferred level walk adds these read-ahead objects (T22).
    if (!owner()) return;
    for (const Group::Member& member : group_.members) {
        GameObject* object = owner()->world().levelObject(member.key, false);
        if (!object || object == owner()) continue;
        object->group = this;
        members_.push_back(reinterpret_cast<ObjectRef*>(object->ref()));
    }
}

void GroupModifier::init() {
    // 0x756DC0 initializes the members after the group. The host gives each
    // placed member its own init turn; refresh the inherited control here.
    applyChanged(applied(), false);
    renderChanged(rendered());
}

void GroupModifier::applyChanged(bool, bool flag) {
    // 0x756A80: only the ordinary (flag == 0) change recomputes members.
    if (flag) return;
    for (ObjectRef* ref : members_)
        if (ref->object) ref->object->appliedUpdate();
}

void GroupModifier::renderChanged(bool) {
    // 0x756AF0 -> 0x632D10 for every member.
    stateChange(1);
    for (ObjectRef* ref : members_)
        if (ref->object) ref->object->renderedUpdate();
}

void GroupModifier::stateChange(u32 changes) {
    // 0x756F00: propagate the explicit state-refresh flag.
    if (!(changes & 0x100)) return;
    for (ObjectRef* ref : members_)
        if (ref->object && (ref->object->control & 2)) ref->object->stateChange(changes);
}

void GroupModifier::viewportVisibilitySet(u32 value, u32 mask) {
    // 0x756E30 -> 0x632B40.
    for (ObjectRef* ref : members_)
        if (ref->object) ref->object->viewportVisibilitySet(value, mask);
}

// 0x7E0D40: the modifier header, the group's own reference (0 in the files), the member
// count, then per member a reference and a flag, a 0x40-byte name and, from version 2, the
// prefab revision.
Group parseGroup(const LyN::Resource::Resource& resource) {
    resource.expectTag("GRP");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("group without 0xC0DEC0DE header");
    const u16 mdfVersion = r.readU16();
    if (mdfVersion == 3) r.skip(2);
    Group g;
    g.flags = r.readU32();
    r.skip(2 + 2 + 4);  // type, id, reference slot
    r.readU32();  // the group's own reference
    const u32 count = r.readU32();
    g.members.resize(count);
    for (Group::Member& m : g.members) {
        m.key = r.readU32();
        m.flag = r.readU32();
    }

    g.name = r.readFixedString(0x40);
    if (resource.version() >= 2) g.prefabRevision = r.readU32();
    return g;
}

}  // namespace LyN::Objects
