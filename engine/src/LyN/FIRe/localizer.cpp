#include "FIRe/localizer.h"

#include "Abi/FIRe.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/config.h"
#include "AiNative/reflection_files.h"
#include "Gear/Logging/Log.h"

namespace LyN::FIRe {

Localizer::Localizer() = default;
Localizer::~Localizer() = default;

void Localizer::create(const LyN::AiNative::ClassRegistrator& classes, const LyN::BigFile::Library& library) {
    try {
        const std::string name = LyN::AiNative::configRead(library).library + "::FireLocalizer";  // 0x61E310
        const reflx::CreateFn create = classes.find(name);
        if (!create) throw Gear::LoadError(Gear::format("no class %s", name.c_str()));
        const LyN::AiNative::ReflectionFiles files(library, name);
        model_.reset(create(&files.instance(), files.defaults()));
    } catch (const std::exception& e) {
        Gear::logCoded("FIRe", Gear::Severity::Warning, 9005, "localizer: %s", e.what());
    }
}

std::optional<std::string> Localizer::localize(const std::vector<std::string>& args) const {
    // 0x7101B0 -> 0x708280: the instance's vt+0x3C, then its vt+4
    ::FIRe::Localizer* localizer = model_ ? model_->fireLocalizerGet() : nullptr;
    if (!localizer || args.empty()) return std::nullopt;
    const char* text = localizer->localize(args.front().c_str());

    return text ? std::optional<std::string>(text) : std::nullopt;
}

}  // namespace LyN::FIRe
