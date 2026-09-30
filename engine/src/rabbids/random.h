#pragma once

#include "core/random.h"

// The gamecode's random numbers: the DLL links the base code's generator in, with its own state
// (DAT_1035C010, 0x2A in .data; stepped inline at 185 sites: the actions' variation pick
// 0x10272CB0, the generic-action map 0x100D14C0, the shot recoil...). Nothing reseeds it.
namespace rabbids {

extern core::Rand17 g_zd_Random;  // DAT_1035C010

}  // namespace rabbids
