#pragma once

namespace LyN::Script {
class Registry;
}

// MathNatives: MTH's script natives, which 0x657520 registers beside the SCR keywords (and COLOR's three
// channel getters with them): their stack wrappers over the MTH functions (MathNatives.cpp).
// Was: natives.h.
namespace LyN::Math {

void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Math
