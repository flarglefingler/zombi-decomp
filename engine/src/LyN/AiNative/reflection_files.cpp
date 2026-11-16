#include "AiNative/reflection_files.h"

#include <string>
#include <vector>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

namespace LyN::AiNative {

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
