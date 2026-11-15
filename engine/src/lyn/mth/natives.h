#pragma once

namespace scr {
class Registry;
}

// MTH's script natives, which 0x657520 registers beside the SCR keywords (and COLOR's three
// channel getters with them): their stack wrappers over the MTH functions
namespace mth {

void zd_ScrRegister(scr::Registry& registry);

}  // namespace mth
