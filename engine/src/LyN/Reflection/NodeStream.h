#pragma once

#include <span>

#include "Abi/ReflectionValue.h"

namespace reflx {

// 0x701550 / 0x700BF0 (leaves), 0xBB3790 / 0xBB1A70 (containers).
std::vector<u8> streamWrite(const Node& root);
Node streamRead(std::span<const u8> data);

}  // namespace reflx
