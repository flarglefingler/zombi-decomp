#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "Gear/Core/Types.h"

namespace reflx {

// One node of a file's KUHC tree.
struct Node {
    u32 hash = 0;
    u8 type = 0;   // 0x00 bool, 0x02 u8, 0x05 i32, 0x06 u32, 0x10 f32, 0x20 struct, 0x28 object key,
                   // 0x30 / 0x48 vec3, 0x31 curve key, 0x33 / 0x34 string, 0x35 vec4
    u16 attributes = 0x20;  // descriptor bits 16..31 (field mask at bit 21)
    u8 flags = 0;  // 0x04 a field, 0x08 a root class, 0x10 an array
    size_t offset = 0;             // a value's byte offset in section 1 (keys resolve through the references)
    std::vector<u8> value;         // a value's bytes
    std::vector<Node> children;    // a struct's fields and base classes, or an array's struct elements
    std::vector<size_t> elements;  // an array's packed elements: their offsets in section 1
    size_t elementSize = 0;
    std::array<u8, 13> arrayHeader{};  // preserve the shipped array's writer header

    bool isStruct() const { return type == 0x20 && !(flags & 0x10); }
    bool isArray() const { return (flags & 0x10) != 0; }

    // A base class: a struct that isn't a field (the class's own node nests its bases first).
    bool isBaseClass() const { return isStruct() && !(flags & 0x04); }
};

}  // namespace reflx
