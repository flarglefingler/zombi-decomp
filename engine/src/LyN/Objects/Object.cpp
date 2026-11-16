#include "Objects/Object.h"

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

}  // namespace LyN::Objects
