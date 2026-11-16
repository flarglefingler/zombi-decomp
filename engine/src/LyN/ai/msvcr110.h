#pragma once

#include "Abi/msvcr110.h"
#include "Gear/crt_rand.h"

// The C runtime's rand() as the gamecode gets it (Abi/msvcr110.h): the engine's one game-thread
// state, the sequence the exe's own callers draw from too.
namespace ai {

class Msvcr110 final : public msvcr110::Interface {
public:
    i32 rand() override { return core::crtRand().next(); }
};

}  // namespace ai
