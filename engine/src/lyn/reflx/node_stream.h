#pragma once

#include <span>

#include "abi/reflx_value.h"

namespace reflx {

// 0x701550 / 0x700BF0 (leaves), 0xBB3790 / 0xBB1A70 (containers).
std::vector<u8> zd_StreamWrite(const Node& root);
Node zd_StreamRead(std::span<const u8> data);

}  // namespace reflx
