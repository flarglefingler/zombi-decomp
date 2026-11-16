#include "NavigationModifier/Nmob/nmob.h"

namespace LyN::NavigationModifier {

Nmob parseNmob(const LyN::Resource::Resource& resource) {
    resource.expectTag("NMOB");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".nmo: no modifier header");
    r.skip(2 + 4 + 2 + 2 + 4);
    Nmob n;
    n.id = r.readU16();
    n.minimumDelayToCheck = r.readF32();
    n.maxAllowedError = r.readF32();
    n.minimumDelayToApply = r.readF32();
    n.affectedLayerMask = r.readU32();
    if (r.remaining() != 0) throw Gear::LoadError(Gear::format(".nmo: %zu bytes left", r.remaining()));

    return n;
}

}  // namespace LyN::NavigationModifier
