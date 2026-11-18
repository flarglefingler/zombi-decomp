#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Types.h"

// Reflection: reflx::, the reflection across the engine / gamecode boundary, in three parts in this order.
//  - Node: one node of a file's KUHC tree (the value the reflection data is read into).
//  - The identifiable services (exe 0xBB1080, vtable 0xD14E6C; the registered field 0xBB34A0): FieldDescriptor,
//    RecordDescriptor and IdentifiableServicesInterface, which construct, write and read a registered record.
//  - The class registrator (the DLL's reflx::ClassRegistratorInterface, global 0x1035C2F8): Reference and
//    Resource (a .reflx / .rflxi as handed over), MethodParams, Method, TriggerStock and the registrator itself.
// Was: reflx.h, reflx_identifiable.h, reflx_value.h.
// Specified by docs/formats/reflection.md; the stand-ins are logged in docs/deviations.md.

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

// The registered field at class+4 (0xBB34A0). Storage is native; the descriptor
// retains the PC type/kind/mask, nested class and fixed array dimensions.
struct FieldDescriptor {
    std::string name;
    u32 hash = 0;
    u32 type = 0;
    u32 classHash = 0;
    u32 fixedCount = 0;
};

using RecordConstructor = void (*)(Node&);

struct RecordDescriptor {
    std::string name;
    u32 hash = 0;
    std::vector<FieldDescriptor> fields;  // registration order; writer walks it backwards
    RecordConstructor construct = nullptr;
};

// 0xBB1080, vtable 0xD14E6C. The DLL registers records with ClassRegistrator,
// then asks this engine interface to serialize them (DLL 0x101B7820).
class IdentifiableServicesInterface {
public:
    virtual Node construct(u32 classHash) const = 0;
    virtual std::vector<u8> write(const Node& value, u32 classHash, u32 kind, u8 mask) const = 0;
    virtual void read(const std::vector<u8>& stream, Node& value, u8 mask) const = 0;

protected:
    ~IdentifiableServicesInterface() = default;
};

// Reflection across the engine / gamecode boundary (docs/formats/reflection.md).
//
// In the original the gamecode registers each class and its fields (name hash, offset, type)
// with the engine's reflx::ClassRegistrator (the DLL's `reflx::ClassRegistratorInterface`,
// global 0x1035C2F8; PlayableActor's registration is 0x100E88A0), and the engine applies an
// object's .reflx over the class's .rflxi into the instance itself, resolving the references
// (curves, objects) as it goes. Here the gamecode reads the values with its own reader
// (src/Rabbids/Reflection, [I]; docs/deviations.md): the engine loads the two files and hands over their
// data sections and reference tables.
// One entry of a resource's reference table (the container's section 2): the key, its flags
// (0x10000000: resolved through the data, see Resource::keyAt) and its role (the byte offset of
// the key in the data section).
struct Reference {
    u32 key = 0;
    u32 flags = 0;
    u32 role = 0;
};

// A .reflx or .rflxi as the engine hands it over: the data section (the KUHC tree) and the
// reference table. The gamecode copies what it keeps.
struct Resource {
    const u8* data = nullptr;
    u64 size = 0;
    const Reference* refs = nullptr;
    u64 refCount = 0;
};

// Creates a class's instance from an object's values (its .reflx) over the class's defaults
// (its .rflxi; null when the class has none). [I] In the original the registration passes the
// class's size, constructor and field table, and the engine builds and fills the instance.
using CreateFn = ai::Model* (*)(const Resource* instance, const Resource* defaults);

// What a class's script method gets (0x102FE670's view of its ai::Trigger, docs/gameplay/flow/
// scripts.md 2): the trigger's reflected struct (its +8), its size (0x80), its class (ai::Trigger,
// 0x334E832A) and 1. A method reads its parameters' struct from it (or takes `data` as the struct
// itself when `classHash` is the struct's own, 0xA423B612). [I] Here `data` is the gamecode's trigger
// (Rabbids/Triggers/Trigger.h).
struct MethodParams {
    const void* data = nullptr;
    u32 size = 0;
    u32 classHash = 0;
    bool flag = false;
};

// A script method: called on the instance (the object's AI instance whose class registered it) with
// the parameters; a test is true when the result isn't 0
using MethodFn = i32 (*)(ai::Model* instance, const MethodParams* params);

// The EXE's event stock callback (0x83B340 -> 0x700CD0) deserializes an
// ai::Trigger KUHC tree and calls its registered DLL method. The host registers
// this bridge with the class table when the gamecode library starts; it keeps
// the event engine independent of the DLL's reflection reader.
using EventTriggerFn = i32 (*)(const u8* stock, u64 size, OBJ* eventOwner);

// A serialized ai::Trigger owned by an engine component (0x7AC550 / 0x700CD0).
// [I] The original registers its reflection class and invokes the stock in place.
class TriggerStock {
public:
    virtual ~TriggerStock() = default;
    virtual i32 run(OBJ* owner) = 0;
    virtual void reset() = 0;

    // The class and the method the stock names (the trigger's m_classId and m_operationId): what
    // `ZOMBI --headless --kit-triggers` counts over the shipped sound kits
    virtual void describe(u32& classHash, u32& methodHash) const = 0;
};

using TriggerStockFn = std::unique_ptr<TriggerStock> (*)(const Resource& resource);

// EVE type 21 calls its bound method with the engine's 0x8C-byte cue stock
// (0x841960), rather than with the reflected trigger itself.
using EventDialogueFn = i32 (*)(const u8* triggerStock, u64 triggerSize, OBJ* eventOwner, u32 lineKey, f32 cueDuration);

// A method's record (the DLL's static {name, hash(name), 0, function}, 16 bytes), which the class
// registrator keeps
struct Method {
    const char* name = nullptr;
    u32 hash = 0;
    u32 unused = 0;
    MethodFn function = nullptr;
};

// reflx::ClassRegistratorInterface: the engine's class registry (the exe's
// reflx::ClassRegistrator), which the DLL asks the registry for under that name (global
// 0x1035C2F8) and registers each gamecode class with at start.
class ClassRegistratorInterface {
public:
    // vt+0x1C: a class with this name hash is registered already (0x100E88A0 asks first).
    virtual bool classIsRegistered(u32 hash) = 0;

    // vt+0x24: registers a class: its name hash (0x1000B040), its name and how to create it.
    // [I] The original passes (library, hash, name, size, 0x1C, constructor, 0x10034EF0, the
    // field descriptors, 0x100EB3F0) for PlayableActor (0x100E88A0).
    virtual void classRegister(u32 hash, const char* name, CreateFn create) = 0;

    // vt+0x28: one of the class's script methods (its record, which stays the DLL's: the registrator
    // keeps the pointer), right after the class's registration (sharedLib::TriggerExec's 0x10027890)
    virtual void methodRegister(u32 classHash, const Method* method) = 0;

    // vt+0x48 (ai::Trigger's binding 0x102FE760: the instance's class, vt+0x20, and m_operationId):
    // the class's method of that name hash, null for none. [I] The engine's own lookup (0x6DADA0)
    // walks the class's bases when the class has none; the bases aren't registered here, so only the
    // class's own methods are found
    virtual const Method* methodGet(u32 classHash, u32 methodHash) = 0;
    virtual void eventTriggerRegister(EventTriggerFn run) = 0;
    virtual void triggerStockRegister(TriggerStockFn create) = 0;
    virtual void eventDialogueRegister(EventDialogueFn run) = 0;

    // vt+0x20's plain records and their registered fields (0x101C7030).
    virtual void recordRegister(const RecordDescriptor& record) = 0;

protected:
    ~ClassRegistratorInterface() = default;
};

}  // namespace reflx
