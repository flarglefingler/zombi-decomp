#include "Objects/Object.h"

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

// Object (source): the loaders of an .obj and of a prefab group, and the group's modifier, in three parts.
//   Object / parse   the components of an .obj by role, and the loader of the file (zd_OBJ_Load, 0x6E9850)
//   GroupModifier    the class-4 modifier: its members take their activity and render state through the group
//                    (0x7E0B40 ... 0x756F00), and the log line of a hole in the group (0x7E0FD4)
//   parseGroup       the loader of a .igr (0x7E0D40)
// Was: object.cpp (Object, parse), group_modifier.cpp (GroupModifier) and group.cpp (parseGroup).
// Specified in docs/formats/world.md.

namespace LyN::Objects {

namespace {

// The .obj file (tag OBJ_)
constexpr u32 kObjectVersion = 12;          // the only version the loader reads
constexpr size_t kLegacyBlockBytes = 0x40;  // a block the engine reads and discards (after the sector table)

// The .igr file (tag GRP): the modifier header, the group's own reference, the members
constexpr size_t kGroupHeaderSlotBytes = 2 + 2 + 4;  // the header's type, ID and reference slot (u16, u16, u32)
constexpr size_t kGroupNameBytes = 0x40;              // the member list's name (char[0x40])
constexpr u32 kGroupVersionWithPrefabRevision = 2;    // from this version a group ends with the prefab revision

// The group's flags: the modifier header's initial bits (0x63EBC0 derives the run-time flags from them)
constexpr u32 kGroupFlagApplied = 1;   // header bit 0: the group applies
constexpr u32 kGroupFlagRendered = 4;  // header bit 2: the group renders

// [I] A member's control bit 2, which the group's state refresh (0x756F00) requires before it hands the refresh on
// to the member; what the bit means in the exe isn't traced.
constexpr u32 kControlStateRefreshMember = 2;

// The coded log line of a group's hole (0x7E0FD4)
constexpr int kLogGroupHole = 5029;

}  // namespace

const LyN::Resource::Ref* Object::component(u32 role) const {
    for (const LyN::Resource::Ref& ref : refs) {
        if (ref.role == role && ref.resolvedByLoader()) return &ref;
    }

    return nullptr;
}

std::vector<const LyN::Resource::Ref*> Object::components(u32 role) const {
    std::vector<const LyN::Resource::Ref*> found;
    for (const LyN::Resource::Ref& ref : refs) {
        if (ref.role == role && ref.resolvedByLoader()) found.push_back(&ref);
    }

    return found;
}

Object parse(const LyN::Resource::Resource& resource) {
    resource.expectTag("OBJ_");
    if (resource.version() != kObjectVersion) {
        throw Gear::LoadError(Gear::format("object version %u not supported (only 12)", resource.version()));
    }

    LyN::Resource::Reader reader(resource.data());
    Object object;
    object.controlFlags = reader.readU32();
    object.customBitsInit = reader.readU32();
    object.specialFlags = reader.readU32();
    object.specialObject = reader.readU8();
    object.dynamicState = reader.readU8();
    object.sectoMask = reader.readU8();

    u8 exceptionCount = reader.readU8();
    for (u8 i = 0; i < exceptionCount; i++) object.sectoExceptions.push_back(reader.readU16());

    object.listFlagInit = reader.readU16();
    object.prefabGroup = reader.readU32();
    object.prefabOriginal = reader.readU32();
    object.layerId = reader.readU32();
    object.applyPrio = reader.readU8();
    object.applyAlwaysPrio = reader.readU8();
    object.colorTrace = reader.readU32();
    object.numTrace = reader.readU32();
    object.sizeTrace = reader.readF32();
    object.navmeshLayerMask = reader.readU8();
    for (u16& sector : object.secto) sector = reader.readU16();
    reader.skip(kLegacyBlockBytes);  // legacy block, read and discarded by the engine

    for (f32& value : object.transform.transform) value = reader.readF32();
    for (f32& value : object.transform.rotation) value = reader.readF32();
    object.transform.translation = {reader.readF32(), reader.readF32(), reader.readF32()};
    object.transform.flags = reader.readU32();

    if (reader.readU32() != 0) {  // "c": has a parent
        object.fatherKey = reader.readU32();
        object.hierarchyFlags = reader.readU32();
    }

    object.componentCount = reader.readU32();
    if (reader.remaining() != 0) {
        throw Gear::LoadError(Gear::format("%zu unparsed bytes in object", reader.remaining()));
    }

    object.refs = resource.refs();
    return object;
}

GroupModifier::GroupModifier(u32 fileKey, u32 objectKey, Group group)
    : Modifier(kComponentGroup, fileKey, objectKey), group_(std::move(group)) {
    // 0x7E0D40 (the loader), at 0x7E0FD4: a member reference whose key is the null key is a hole; the exe writes the
    // line and goes on with the next member
    for (const Group::Member& member : group_.members)
        if (member.key == 0)
            Gear::logCoded("GRP", Gear::Severity::Error, kLogGroupHole, "GRP modifier $k%08X contains a hole.",
                           fileKey);

    // 0x63EBC0 derives the runtime flags from the modifier's initial bits.
    appliedSet((group_.flags & kGroupFlagApplied) != 0);
    renderedSet((group_.flags & kGroupFlagRendered) != 0);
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
    stateChange(GameObject::kChangeRenderState);
    for (ObjectRef* ref : members_)
        if (ref->object) ref->object->renderedUpdate();
}

void GroupModifier::stateChange(u32 changes) {
    // 0x756F00: propagate the explicit state-refresh flag.
    if (!(changes & GameObject::kChangeStateRefresh)) return;
    for (ObjectRef* ref : members_)
        if (ref->object && (ref->object->control & kControlStateRefreshMember)) ref->object->stateChange(changes);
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
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kModifierFileMagic) throw Gear::LoadError("group without 0xC0DEC0DE header");
    const u16 modifierVersion = reader.readU16();
    if (modifierVersion == kModifierVersionWithPadding) reader.skip(kModifierVersionPaddingBytes);

    Group group;
    group.flags = reader.readU32();
    reader.skip(kGroupHeaderSlotBytes);  // type, id, reference slot
    reader.readU32();                    // the group's own reference
    const u32 count = reader.readU32();
    group.members.resize(count);
    for (Group::Member& member : group.members) {
        member.key = reader.readU32();
        member.flag = reader.readU32();
    }

    group.name = reader.readFixedString(kGroupNameBytes);
    if (resource.version() >= kGroupVersionWithPrefabRevision) group.prefabRevision = reader.readU32();
    return group;
}

}  // namespace LyN::Objects
