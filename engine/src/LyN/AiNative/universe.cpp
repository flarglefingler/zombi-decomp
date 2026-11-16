#include "AiNative/universe.h"

#include <string>

#include "AiNative/config.h"
#include "Gear/Logging/Log.h"
#include "World/Objects.h"

namespace LyN::AiNative {

Universe::Universe(const LyN::BigFile::Library& library, const LyN::World::Objects& world) {
    // 0x61E020: "<library>::Universe" (strcat_s with "::Universe"); 0x61E650 -> 0x61E910 loads the
    // AI_UniverseData model of that class
    const Config c = configRead(library);
    if (c.library.empty() || !c.universe) throw Gear::LoadError("default.cfg: no AI_LibrariesList or AI_UniverseData");
    modifier_ = Modifier::load(library, c.universe, 0);
    const std::string cls = c.library + "::Universe";
    if (modifier_->component().className != cls)
        throw Gear::LoadError(Gear::format("Universe script model is invalid. (%08X is a %s)", c.universe,
                                           modifier_->component().className.c_str()));
    modifier_->instantiate(world);
    if (!modifier_->model())
        throw Gear::LoadError(Gear::format("Universe script model is invalid. (no %s)", cls.c_str()));
}

void Universe::init() {
    // 0x61E650: vt+0xC0 (0x705400's world check, not mirrored), vt+0x1C (the instance's vt+0x10, the
    // first-apply call armed), vt+0xCC ([I] the instance's vt+0x14)
    modifier_->reinit();
    modifier_->reinitInit();
}

}  // namespace LyN::AiNative
