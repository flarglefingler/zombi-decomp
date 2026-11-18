#include "AiNative/UniverseConfig.h"

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "World/Objects.h"

// UniverseConfig (source): default.cfg's AI keys, the .crv curve handles, the .reflx files and the AI universe.
//   configRead       reads default.cfg's AI_LibrariesList (the first library's name) and AI_UniverseData (the key of the
//                    universe's .ai)
//   Curves::get      loads a .crv curve once and keeps it (a curve that can't be read is logged and kept as null)
//   ReflectionFiles  loads the instance's .reflx and the class's .rflxi defaults and gives the gamecode's reader their
//                    data sections and reference tables
//   Universe         the one AI modifier of the session, on no object: loads rabbids_Universe.ai, makes the instance
//                    through the class registrator and runs its init (0x61E650)
// Was: universe.cpp (Universe), config.cpp (configRead), curves.cpp (Curves), reflection_files.cpp (ReflectionFiles).
// Docs: docs/gameplay/flow/campaign.md 1, docs/formats/reflection.md.

namespace LyN::AiNative {

namespace {

// default.cfg's lines are "key = value" ("//" starts a comment line); AI_LibrariesList lists the libraries separated by
// ';' and the first one is the gamecode's. The names and strings stay literals in the code, where they are read as
// text: "default.cfg", " \t\r" (the whitespace trim), "//", the keys "AI_LibrariesList" and "AI_UniverseData" (0x460C90
// reads a key), "::Universe" (0x61E020: strcat_s with "::Universe"), and, for a class's defaults file, "::" replaced
// by "_" before ".rflxi" (rabbids::PlayableActor -> rabbids_PlayableActor.rflxi; [I]: how the engine finds a class's
// defaults isn't traced).
constexpr char kConfigAssignment = '=';
constexpr char kConfigListSeparator = ';';

// strtoul's base for AI_UniverseData's key: 0 reads "0x5AD000C9" and a plain decimal alike
constexpr int kConfigNumberBaseAuto = 0;

// The log codes of the AI tag (Gear::logCoded): the curve that can't be read, and the defaults that can't be read or
// aren't there
constexpr int kLogCurveUnreadable = 9003;
constexpr int kLogDefaultsUnreadable = 9004;
constexpr int kLogDefaultsMissing = 9005;

}  // namespace

Config configRead(const LyN::BigFile::Library& library) {
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name != "default.cfg") continue;

            auto bytes = library.read(entry.key);
            if (!bytes) break;

            const LyN::Resource::Resource resource(std::move(*bytes));
            const auto data = resource.data();
            std::istringstream lines(std::string(reinterpret_cast<const char*>(data.data()), data.size()));
            Config config;
            std::string line;

            auto trim = [](std::string text) {
                text.erase(0, text.find_first_not_of(" \t\r"));
                text.erase(text.find_last_not_of(" \t\r") + 1);
                return text;
            };

            while (std::getline(lines, line)) {
                const size_t assignment = line.find(kConfigAssignment);
                if (assignment == std::string::npos || line.rfind("//", 0) == 0) continue;

                const std::string key = trim(line.substr(0, assignment));
                const std::string value = trim(line.substr(assignment + 1));

                if (key == "AI_LibrariesList") config.library = value.substr(0, value.find(kConfigListSeparator));
                if (key == "AI_UniverseData") {
                    config.universe = u32(std::strtoul(value.c_str(), nullptr, kConfigNumberBaseAuto));
                }
            }

            return config;
        }
    }

    throw Gear::LoadError("no default.cfg");
}

const LyN::K3D::Curve* Curves::get(u32 key) {
    if (!key) return nullptr;

    auto cached = cache_.find(key);
    if (cached != cache_.end()) return cached->second.get();

    std::unique_ptr<LyN::K3D::Curve> curve;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");

        curve = std::make_unique<LyN::K3D::Curve>(LyN::K3D::parseCurve(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& error) {
        Gear::logCoded("AI", Gear::Severity::Warning, kLogCurveUnreadable, "curve $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), error.what());
    }

    return cache_.emplace(key, std::move(curve)).first->second.get();
}

// One loaded file of a reflection: the resource, its reference table in the gamecode reader's form, and the view that
// the reader gets (the data section and the references)
struct ReflectionFiles::File {
    explicit File(LyN::Resource::Resource loaded) : resource(std::move(loaded)) {
        for (const LyN::Resource::Ref& ref : resource.refs()) {
            refs.push_back({ref.key, ref.flags, ref.role});
        }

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
    for (size_t scope; (scope = defaultsName.find("::")) != std::string::npos;) {
        defaultsName.replace(scope, 2, "_");
    }

    defaultsName += ".rflxi";

    if (const u32 key = library.keyByName(defaultsName)) {
        if (auto defaultsBytes = library.read(key)) {
            try {
                defaults_ = std::make_unique<File>(LyN::Resource::Resource(std::move(*defaultsBytes)));
            } catch (const Gear::LoadError& error) {
                Gear::logCoded("AI", Gear::Severity::Warning, kLogDefaultsUnreadable, "reflection: %s: %s",
                               defaultsName.c_str(), error.what());
            }
        }
    } else {
        Gear::logCoded("AI", Gear::Severity::Warning, kLogDefaultsMissing, "reflection: no %s for %s",
                       defaultsName.c_str(), library.nameOf(reflxKey).c_str());
    }
}

ReflectionFiles::ReflectionFiles(const LyN::BigFile::Library& library, std::string_view className) {
    std::string defaultsName(className);
    for (size_t scope; (scope = defaultsName.find("::")) != std::string::npos;) {
        defaultsName.replace(scope, 2, "_");
    }

    defaultsName += ".rflxi";

    const u32 key = library.keyByName(defaultsName);
    auto bytes = key ? library.read(key) : std::nullopt;
    if (!bytes) throw Gear::LoadError(Gear::format("reflection: no %s", defaultsName.c_str()));

    instance_ = std::make_unique<File>(LyN::Resource::Resource(std::move(*bytes)));
}

ReflectionFiles::~ReflectionFiles() = default;

const reflx::Resource& ReflectionFiles::instance() const { return instance_->view; }
const reflx::Resource* ReflectionFiles::defaults() const { return defaults_ ? &defaults_->view : nullptr; }

Universe::Universe(const LyN::BigFile::Library& library, const LyN::World::Objects& world) {
    // 0x61E020: "<library>::Universe" (strcat_s with "::Universe"); 0x61E650 -> 0x61E910 loads the
    // AI_UniverseData model of that class
    const Config config = configRead(library);
    if (config.library.empty() || !config.universe) {
        throw Gear::LoadError("default.cfg: no AI_LibrariesList or AI_UniverseData");
    }

    modifier_ = Modifier::load(library, config.universe, 0);

    const std::string className = config.library + "::Universe";
    if (modifier_->component().className != className) {
        throw Gear::LoadError(Gear::format("Universe script model is invalid. (%08X is a %s)", config.universe,
                                           modifier_->component().className.c_str()));
    }

    modifier_->instantiate(world);
    if (!modifier_->model()) {
        throw Gear::LoadError(Gear::format("Universe script model is invalid. (no %s)", className.c_str()));
    }
}

void Universe::init() {
    // 0x61E650: vt+0xC0 (0x705400's world check, not mirrored), vt+0x1C (the instance's vt+0x10, the
    // first-apply call armed), vt+0xCC ([I] the instance's vt+0x14)
    modifier_->reinit();
    modifier_->reinitInit();
}

}  // namespace LyN::AiNative
