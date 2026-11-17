#pragma once

#include "Abi/ReflectionValue.h"

// The gamecode's save records, as the DLL registers them with the engine's reflection (docs/formats/reflection.md).
//
// A registered field carries one 32-bit "type word" (read in LyN/Reflection/IdentifiableServices.cpp):
//   bits 0-7    the type id (kFieldType...: how the value is stored),
//   bits 10-19  the kind (kFieldKind...: one value, a fixed-size array or a vector),
//   bits 21+    the attribute mask (kFieldAttributeSaved: the field goes into the profile's save stream).
// The words the DLL's registrations actually use are named kField<Type> (one value), kField<Type>Array (fixed size)
// and kField<Type>Vector, each composed from those three parts, so every row of a registration keeps the DLL's value.
//
// The class hash of a nested class is hashName() of the record's registered name; kClassHashNone is a field that
// holds no class. Only the hashes that cross from one registration file to the other are named here; the others are
// named next to the registration of the record they point at.

namespace rabbids_save {

// Bits 0-7 of a type word: the type id [V, scalarSize() and docs/formats/reflection.md].
constexpr u32 kFieldTypeBool = 0x00;       // one byte, 0 or 1
constexpr u32 kFieldTypeU8 = 0x02;         // unsigned byte
constexpr u32 kFieldTypeI32 = 0x05;        // signed 32-bit integer
constexpr u32 kFieldTypeU32 = 0x06;        // unsigned 32-bit integer
constexpr u32 kFieldTypeF32 = 0x10;        // 32-bit float
constexpr u32 kFieldTypeClass = 0x20;      // a nested record class
constexpr u32 kFieldTypeObjectKey = 0x27;  // a key of an object (a hash, four bytes)
constexpr u32 kFieldTypeVec3 = 0x30;       // three floats (a position)
constexpr u32 kFieldTypeString = 0x34;     // a UTF-16 string

// Bits 10-19 of a type word, already shifted: the kind (kind 1, 4 or 5 of `(word >> 10) & 0x3FF`).
constexpr u32 kFieldKindScalar = 0x00000400;      // kind 1: one value
constexpr u32 kFieldKindFixedArray = 0x00001000;  // kind 4: an array of the registered fixed count
constexpr u32 kFieldKindVector = 0x00001400;      // kind 5: a vector of any count

// Bit 21 of a type word: the attribute mask bit that puts the field into the profile's save stream.
constexpr u32 kFieldAttributeSaved = 0x00200000;

// One value of each type.
constexpr u32 kFieldBool = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeBool;              // 0x00200400
constexpr u32 kFieldU8 = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeU8;                  // 0x00200402
constexpr u32 kFieldI32 = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeI32;                // 0x00200405
constexpr u32 kFieldU32 = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeU32;                // 0x00200406
constexpr u32 kFieldF32 = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeF32;                // 0x00200410
constexpr u32 kFieldClass = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeClass;            // 0x00200420
constexpr u32 kFieldObjectKey = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeObjectKey;    // 0x00200427
constexpr u32 kFieldVec3 = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeVec3;              // 0x00200430
constexpr u32 kFieldString = kFieldAttributeSaved | kFieldKindScalar | kFieldTypeString;          // 0x00200434

// Arrays of a fixed count (the count is the row's last column).
constexpr u32 kFieldBoolArray = kFieldAttributeSaved | kFieldKindFixedArray | kFieldTypeBool;     // 0x00201000
constexpr u32 kFieldU8Array = kFieldAttributeSaved | kFieldKindFixedArray | kFieldTypeU8;         // 0x00201002
constexpr u32 kFieldU32Array = kFieldAttributeSaved | kFieldKindFixedArray | kFieldTypeU32;       // 0x00201006

// Vectors.
constexpr u32 kFieldU8Vector = kFieldAttributeSaved | kFieldKindVector | kFieldTypeU8;            // 0x00201402
constexpr u32 kFieldI32Vector = kFieldAttributeSaved | kFieldKindVector | kFieldTypeI32;          // 0x00201405
constexpr u32 kFieldU32Vector = kFieldAttributeSaved | kFieldKindVector | kFieldTypeU32;          // 0x00201406
constexpr u32 kFieldClassVector = kFieldAttributeSaved | kFieldKindVector | kFieldTypeClass;      // 0x00201420

// The class column of a field that holds no class.
constexpr u32 kClassHashNone = 0x00000000;

// Class hashes used by both registration files (RecordsProfile.cpp and RecordsWorld.cpp).
constexpr u32 kClassHashEnumRef = 0x6E64E0F4;           // data::EnumRef (registered at 0x102FE2B0)
constexpr u32 kClassHashInventoryContent = 0xFA18F00B;  // rabbids_save::InventoryContent (0x101B67D0)
constexpr u32 kClassHashWorld = 0xD3B9E736;             // rabbids_save::World (0x101CAD00)
constexpr u32 kClassHashUserScore = 0x4DEA4E1D;         // rabbids_save::UserScore (0x101C8000)

void optionsRecordsRegister();
void profileRecordsRegister();
void worldRecordsRegister();
void recordConstruct(reflx::Node& value);
reflx::Node recordRead(const std::vector<u8>& stream, const char* className);

}  // namespace rabbids_save
