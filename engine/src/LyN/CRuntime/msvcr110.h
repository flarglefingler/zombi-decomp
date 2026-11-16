#pragma once

#include "Abi/Msvcr110.h"
#include "Gear/Math/CrtRand.h"

// The C runtime's rand() as the gamecode gets it (Abi/Msvcr110.h): the engine's one game-thread
// state, the sequence the exe's own callers draw from too.
namespace LyN::AiNative {

class Msvcr110 final : public msvcr110::Interface {
public:
    i32 rand() override { return Gear::crtRand().next(); }
};

}  // namespace LyN::AiNative
