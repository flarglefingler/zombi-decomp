#pragma once

#include "devconsole/registry.h"

namespace devconsole {

// The variables over the ZD_* environment variables read with getenv (env_vars.cpp)
void registerEnvVars(Registry& registry);

}  // namespace devconsole
