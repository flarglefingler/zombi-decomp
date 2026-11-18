#include "AiNative/UniverseConfig.h"

#include <string>
#include <cstdlib>
#include <sstream>
#include <vector>

#include "Gear/Logging/Log.h"
#include "World/Objects.h"
#include "Resource/ResourceContainer.h"

// UniverseConfig (source): ReflectionFiles.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   universe.cpp                       (no class of its own)
//   config.cpp                         (no class of its own)
//   curves.cpp                         (no class of its own)
//   reflection_files.cpp               ReflectionFiles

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

Config configRead(const LyN::BigFile::Library& library) {
    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name != "default.cfg") continue;
            auto bytes = library.read(e.key);
            if (!bytes) break;
            const LyN::Resource::Resource r(std::move(*bytes));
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
    throw Gear::LoadError("no default.cfg");
}

const LyN::K3D::Curve* Curves::get(u32 key) {
    if (!key) return nullptr;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<LyN::K3D::Curve> curve;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        curve = std::make_unique<LyN::K3D::Curve>(LyN::K3D::parseCurve(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        Gear::logCoded("AI", Gear::Severity::Warning, 9003, "curve $k%08X (%s): %s", key, library_.nameOf(key).c_str(),
                       e.what());
    }

    return cache_.emplace(key, std::move(curve)).first->second.get();
}

struct ReflectionFiles::File {
    explicit File(LyN::Resource::Resource r) : resource(std::move(r)) {
        for (const LyN::Resource::Ref& ref : resource.refs()) refs.push_back({ref.key, ref.flags, ref.role});
        view.data = resource.data().data();
        view.size = resource.data().size();
        view.refs = refs.data();
        view.refCount = refs.size();
    }

    LyN::Resource::Resource resource;
    std::vector<reflx::Reference> refs;
    reflx::Resource view;
};

ReflectionFiles::ReflectionFiles(const LyN::BigFile::Library& library, u32 reflxKey, std::string_view className) {
    auto bytes = library.read(reflxKey);
    if (!bytes) throw Gear::LoadError(Gear::format("reflection %08X: not in the archives", reflxKey));
    instance_ = std::make_unique<File>(LyN::Resource::Resource(std::move(*bytes)));
    std::string defaultsName(className);
    for (size_t p; (p = defaultsName.find("::")) != std::string::npos;) defaultsName.replace(p, 2, "_");
    defaultsName += ".rflxi";
    if (const u32 key = library.keyByName(defaultsName)) {
        if (auto d = library.read(key)) {
            try {
                defaults_ = std::make_unique<File>(LyN::Resource::Resource(std::move(*d)));
            } catch (const Gear::LoadError& e) {
                Gear::logCoded("AI", Gear::Severity::Warning, 9004, "reflection: %s: %s", defaultsName.c_str(),
                               e.what());
            }
        }
    } else {
        Gear::logCoded("AI", Gear::Severity::Warning, 9005, "reflection: no %s for %s", defaultsName.c_str(),
                       library.nameOf(reflxKey).c_str());
    }
}

ReflectionFiles::ReflectionFiles(const LyN::BigFile::Library& library, std::string_view className) {
    std::string defaultsName(className);
    for (size_t p; (p = defaultsName.find("::")) != std::string::npos;) defaultsName.replace(p, 2, "_");
    defaultsName += ".rflxi";
    const u32 key = library.keyByName(defaultsName);
    auto bytes = key ? library.read(key) : std::nullopt;
    if (!bytes) throw Gear::LoadError(Gear::format("reflection: no %s", defaultsName.c_str()));
    instance_ = std::make_unique<File>(LyN::Resource::Resource(std::move(*bytes)));
}

ReflectionFiles::~ReflectionFiles() = default;

const reflx::Resource& ReflectionFiles::instance() const { return instance_->view; }
const reflx::Resource* ReflectionFiles::defaults() const { return defaults_ ? &defaults_->view : nullptr; }

}  // namespace LyN::AiNative
