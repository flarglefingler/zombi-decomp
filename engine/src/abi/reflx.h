#pragma once

#include "abi/ai_model.h"
#include "core/types.h"

// Reflection across the engine / gamecode boundary (docs/formats/reflection.md).
//
// In the original the gamecode registers each class and its fields (name hash, offset, type)
// with the engine's reflx::ClassRegistrator (the DLL's `reflx::ClassRegistratorInterface`,
// global 0x1035C2F8; PlayableActor's registration is 0x100E88A0), and the engine applies an
// object's .reflx over the class's .rflxi into the instance itself, resolving the references
// (curves, objects) as it goes. Here the gamecode reads the values with its own reader
// (src/gamecode/reflx, [I]; docs/deviations.md): the engine loads the two files and hands over their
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

// Creates a class's instance from an object's values (its .reflx) over the class's defaults
// (its .rflxi; null when the class has none). [I] In the original the registration passes the
// class's size, constructor and field table, and the engine builds and fills the instance.
using zd_CreateFn = ai::Model* (*)(const zd_Resource* instance, const zd_Resource* defaults);

// reflx::ClassRegistratorInterface: the engine's class registry (the exe's
// reflx::ClassRegistrator), which the DLL asks the registry for under that name (global
// 0x1035C2F8) and registers each gamecode class with at start.
class ClassRegistratorInterface {
public:
    // vt+0x1C: a class with this name hash is registered already (0x100E88A0 asks first).
    virtual bool zd_ClassIsRegistered(u32 hash) = 0;
    // vt+0x24: registers a class: its name hash (0x1000B040), its name and how to create it.
    // [I] The original passes (library, hash, name, size, 0x1C, constructor, 0x10034EF0, the
    // field descriptors, 0x100EB3F0) for PlayableActor (0x100E88A0).
    virtual void zd_ClassRegister(u32 hash, const char* name, zd_CreateFn create) = 0;

protected:
    ~ClassRegistratorInterface() = default;
};

}  // namespace reflx
