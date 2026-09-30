#pragma once

#include "core/types.h"

// Reflection across the engine / gamecode boundary (docs/formats/reflection.md).
//
// In the original the gamecode registers each class and its fields (name hash, offset, type)
// with the engine's reflx::ClassRegistrator (the DLL's `reflx::ClassRegistratorInterface`,
// global 0x1035C2F8; PlayableActor's registration is 0x100E88A0), and the engine applies an
// object's .reflx over the class's .rflxi into the instance itself, resolving the references
// (curves, objects) as it goes. Here the gamecode reads the values with its own reader
// (src/reflx, [I]; docs/deviations.md): the engine loads the two files and hands over their
// data sections and reference tables.
namespace reflx {

// One entry of a resource's reference table (the container's section 2): the key, its flags
// (0x10000000: resolved through the data, see Resource::keyAt) and its role (the byte offset of
// the key in the data section).
struct zd_Reference {
    u32 key = 0;
    u32 flags = 0;
    u32 role = 0;
};

// A .reflx or .rflxi as the engine hands it over: the data section (the KUHC tree) and the
// reference table. The gamecode copies what it keeps.
struct zd_Resource {
    const u8* data = nullptr;
    u64 size = 0;
    const zd_Reference* refs = nullptr;
    u64 refCount = 0;
};

}  // namespace reflx
