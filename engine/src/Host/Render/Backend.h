#pragma once

#include <optional>
#include <string>

// Backend: which GPU API this run's renderer is (docs/after-finishing/vulkan-backend.md 3.10, step V1).
//
// One backend is built into a program: `Host::Render::Renderer` is defined by exactly one folder (Render/Metal/ today;
// Render/Vulkan/ when its renderer is built), the way Platform.h is implemented by exactly one OS folder. ZD_RENDER_BACKEND
// names the backend a run asks for; a name the build does not have is an error that lists the backends it does have, so a
// run never silently draws through another API than the one it was asked for. Unset takes the build's backend.
// Nothing in the original: the exe draws through Direct3D 9 alone.

namespace Host::Render {

enum class Backend {
    Metal,
    Vulkan,
};

// The backend this build draws through: the only one it has
#ifdef ZD_USE_VULKAN
constexpr Backend kBuiltBackend = Backend::Vulkan;
#else
constexpr Backend kBuiltBackend = Backend::Metal;
#endif

// The backend's name as ZD_RENDER_BACKEND spells it (lowercase)
const char* backendName(Backend backend);

// ZD_RENDER_BACKEND, read when called: the backend this run uses. nullopt, with the message in `error` (the variable's value and
// the names of the backends that exist), when the value is not the name of a backend this build has. Names are matched
// ignoring case; unset or empty is the build's backend.
std::optional<Backend> chosenBackend(std::string& error);

}  // namespace Host::Render
