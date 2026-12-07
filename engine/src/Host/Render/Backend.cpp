#include "Render/Backend.h"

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
        case Backend::Metal:
            return "metal";
    }

    return "unknown";
}

std::optional<Backend> chosenBackend(std::string& error) {
    const char* text = Gear::switchGet("ZD_RENDER_BACKEND");
    if (!text || !*text) return kBuiltBackend;

    if (lowercase(text) == backendName(Backend::Metal)) return Backend::Metal;

    error = std::string("ZD_RENDER_BACKEND=") + text +
            ": no such backend in this build; the backends that exist: " + backendName(Backend::Metal);

    return std::nullopt;
}

}  // namespace Host::Render
