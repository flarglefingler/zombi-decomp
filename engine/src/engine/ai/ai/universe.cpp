#include "ai/universe.h"

#include <cstdlib>
#include <sstream>
#include <string>

#include "core/log.h"
#include "res/resource.h"
#include "wor/objects.h"

namespace ai {

namespace {

// default.cfg's AI_LibrariesList (the first library, up to ';') and AI_UniverseData (0x460C90 reads a key)
struct Config {
    std::string library;
    u32 universe = 0;
};

Config readConfig(const big::Library& library) {
    for (const auto& archive : library.archives())
        for (const big::Entry& e : archive->entries()) {
            if (e.name != "default.cfg") continue;
            auto bytes = library.read(e.key);
            if (!bytes) break;
            const res::Resource r(std::move(*bytes));
            const auto d = r.data();
            std::istringstream in(std::string(reinterpret_cast<const char*>(d.data()), d.size()));
            Config c;
            std::string line;
            auto trim = [](std::string s) {
                s.erase(0, s.find_first_not_of(" \t\r"));
                s.erase(s.find_last_not_of(" \t\r") + 1);
                return s;
            };
            while (std::getline(in, line)) {
                const size_t eq = line.find('=');
                if (eq == std::string::npos || line.rfind("//", 0) == 0) continue;
                const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
                if (key == "AI_LibrariesList") c.library = value.substr(0, value.find(';'));
                if (key == "AI_UniverseData") c.universe = u32(std::strtoul(value.c_str(), nullptr, 0));
            }
            return c;
        }
    throw core::LoadError("no default.cfg");
}

}  // namespace

Universe::Universe(const big::Library& library, const wor::Objects& world) {
    // 0x61E020: "<library>::Universe" (strcat_s with "::Universe"); 0x61E650 -> 0x61E910 loads the
    // AI_UniverseData model of that class
    const Config c = readConfig(library);
    if (c.library.empty() || !c.universe) throw core::LoadError("default.cfg: no AI_LibrariesList or AI_UniverseData");
    modifier_ = Modifier::load(library, c.universe, 0);
    const std::string cls = c.library + "::Universe";
    if (modifier_->component().className != cls)
        throw core::LoadError(core::format("Universe script model is invalid. (%08X is a %s)", c.universe,
                                           modifier_->component().className.c_str()));
    modifier_->instantiate(world);
    if (!modifier_->model()) throw core::LoadError(core::format("Universe script model is invalid. (no %s)", cls.c_str()));
}

void Universe::init() {
    // 0x61E650: vt+0xC0 (0x705400's world check, not mirrored), vt+0x1C (the instance's vt+0x10, the
    // first-apply call armed), vt+0xCC ([I] the instance's vt+0x14)
    modifier_->zd_Reinit();
    modifier_->zd_ReinitInit();
}

}  // namespace ai
