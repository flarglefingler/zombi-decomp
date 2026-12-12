#include "Render/Backend.h"
#ifdef ZD_USE_VULKAN
#include "Render/Vulkan/Passes/Presentation.h"
#endif

#include <cctype>

#include "Gear/Logging/DebugSwitches.h"

// Backend: see Backend.h.

namespace Host::Render {

namespace {

std::string lowercase(std::string text) {
    for (char& letter : text) letter = char(std::tolower(static_cast<unsigned char>(letter)));

    return text;
}

}  // namespace

const char* backendName(Backend backend) {
    switch (backend) {
        case Backend::Vulkan:
            return "vulkan";
        case Backend::Metal:
            return "metal";
    }

    return "unknown";
}

std::optional<Backend> chosenBackend(std::string& error) {
#ifdef ZD_USE_VULKAN
    Vulkan::registerPresenter();
#endif
    const char* text = Gear::switchGet("ZD_RENDER_BACKEND");
    if (!text || !*text) return kBuiltBackend;

    if (lowercase(text) == backendName(kBuiltBackend)) return kBuiltBackend;

    error = std::string("ZD_RENDER_BACKEND=") + text +
            ": no such backend in this build; the backends that exist: " + backendName(kBuiltBackend);

    return std::nullopt;
}

}  // namespace Host::Render
