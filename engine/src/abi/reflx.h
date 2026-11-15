#pragma once

#include <memory>

#include "abi/ai_model.h"
#include "abi/reflx_identifiable.h"
#include "gear/types.h"

// Reflection across the engine / gamecode boundary (docs/formats/reflection.md).
//
// In the original the gamecode registers each class and its fields (name hash, offset, type)
// with the engine's reflx::ClassRegistrator (the DLL's `reflx::ClassRegistratorInterface`,
// global 0x1035C2F8; PlayableActor's registration is 0x100E88A0), and the engine applies an
// object's .reflx over the class's .rflxi into the instance itself, resolving the references
// (curves, objects) as it goes. Here the gamecode reads the values with its own reader
// (src/rabbids/reflx, [I]; docs/deviations.md): the engine loads the two files and hands over their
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

// What a class's script method gets (0x102FE670's view of its ai::Trigger, docs/gameplay/flow/
// scripts.md 2): the trigger's reflected struct (its +8), its size (0x80), its class (ai::Trigger,
// 0x334E832A) and 1. A method reads its parameters' struct from it (or takes `data` as the struct
// itself when `classHash` is the struct's own, 0xA423B612). [I] Here `data` is the gamecode's trigger
// (rabbids/scripts/trigger.h).
struct zd_MethodParams {
    const void* data = nullptr;
    u32 size = 0;
    u32 classHash = 0;
    bool flag = false;
};

// A script method: called on the instance (the object's AI instance whose class registered it) with
// the parameters; a test is true when the result isn't 0
using zd_MethodFn = i32 (*)(ai::Model* instance, const zd_MethodParams* params);

// The EXE's event stock callback (0x83B340 -> 0x700CD0) deserializes an
// ai::Trigger KUHC tree and calls its registered DLL method. The host registers
// this bridge with the class table when the gamecode library starts; it keeps
// the event engine independent of the DLL's reflection reader.
using zd_EventTriggerFn = i32 (*)(const u8* stock, u64 size, zd_OBJ* eventOwner);

// A serialized ai::Trigger owned by an engine component (0x7AC550 / 0x700CD0).
// [I] The original registers its reflection class and invokes the stock in place.
class zd_TriggerStock {
public:
    virtual ~zd_TriggerStock() = default;
    virtual i32 run(zd_OBJ* owner) = 0;
    virtual void reset() = 0;

    // The class and the method the stock names (the trigger's m_classId and m_operationId): what
    // `ZOMBI --headless --kit-triggers` counts over the shipped sound kits
    virtual void zd_Describe(u32& classHash, u32& methodHash) const = 0;
};

using zd_TriggerStockFn = std::unique_ptr<zd_TriggerStock> (*)(const zd_Resource& resource);

// EVE type 21 calls its bound method with the engine's 0x8C-byte cue stock
// (0x841960), rather than with the reflected trigger itself.
using zd_EventDialogueFn = i32 (*)(const u8* triggerStock, u64 triggerSize, zd_OBJ* eventOwner, u32 lineKey,
                                   f32 cueDuration);

// A method's record (the DLL's static {name, hash(name), 0, function}, 16 bytes), which the class
// registrator keeps
struct zd_Method {
    const char* name = nullptr;
    u32 hash = 0;
    u32 unused = 0;
    zd_MethodFn function = nullptr;
};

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

    // vt+0x28: one of the class's script methods (its record, which stays the DLL's: the registrator
    // keeps the pointer), right after the class's registration (sharedLib::TriggerExec's 0x10027890)
    virtual void zd_MethodRegister(u32 classHash, const zd_Method* method) = 0;

    // vt+0x48 (ai::Trigger's binding 0x102FE760: the instance's class, vt+0x20, and m_operationId):
    // the class's method of that name hash, null for none. [I] The engine's own lookup (0x6DADA0)
    // walks the class's bases when the class has none; the bases aren't registered here, so only the
    // class's own methods are found
    virtual const zd_Method* zd_MethodGet(u32 classHash, u32 methodHash) = 0;
    virtual void zd_EventTriggerRegister(zd_EventTriggerFn run) = 0;
    virtual void zd_TriggerStockRegister(zd_TriggerStockFn create) = 0;
    virtual void zd_EventDialogueRegister(zd_EventDialogueFn run) = 0;

    // vt+0x20's plain records and their registered fields (0x101C7030).
    virtual void zd_RecordRegister(const zd_RecordDescriptor& record) = 0;

protected:
    ~ClassRegistratorInterface() = default;
};

}  // namespace reflx
