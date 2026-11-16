#pragma once

#include "Resource/ResourceContainer.h"

// The header a modifier file's data starts with (.dyn, .ai, .zde, .mtn, .aci...; read by
// 0x6ECC80): which class it is and its ID, which an object's modifiers of one class are told
// apart by (OBJ::mdfCopy finds them by it, 0x633930).
namespace LyN::Objects {

struct ModifierHeader {
    u16 version = 0;  // mu16_MDF_Version (+8)
    u32 flags = 0;    // mu32_Flags (+0xC)
    u16 type = 0;     // u16Type (+0x10): the component class
    u16 id = 0;       // mu16_ID (+0x14)
};

// Reads it from the start of a modifier file's data (the prefab reference after it isn't read).
// Throws core::LoadError.
ModifierHeader readModifierHeader(const LyN::Resource::Resource& resource);

}  // namespace LyN::Objects
