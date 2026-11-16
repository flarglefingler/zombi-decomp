#include "Objects/group_modifier.h"

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

namespace LyN::Objects {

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

}  // namespace LyN::Objects
