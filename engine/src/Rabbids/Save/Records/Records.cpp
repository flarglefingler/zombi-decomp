#include "Rabbids/Save/Records/Records.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/Library.h"

// Records (source): the constructor of the saved records and the reader of a record stream.
//
// recordConstruct() is the constructor every registered record points at (RecordsProfile.cpp, RecordsWorld.cpp): it
// sets the few non-zero defaults the DLL's constructors set (the "no item" index, the character DNA's enum keys).
// recordRead() decodes a saved record stream into a record of the given class, first rewriting the streams of older
// native builds into the registered shape (T276).
// Was: record_constructors.cpp (the constructor), record_read.cpp (the reader); both without a class of their own.
// Spec: docs/formats/reflection.md (the type ids and the stream); the migrations are the deviation T276 of
// docs/deviations.md.

namespace rabbids_save {
namespace {

// The "not set" value of an index or a type field: -1 as the stored u32 (the DLL's constructors store it).
constexpr u32 kInvalidIndex = 0xFFFFFFFF;

// The enum keys of the EnumRef fields of rabbids::Entity_ChoosenSpawnData_Extended (the character DNA); the value of
// each is the hash of the enum the field draws from (0x1026D870).
constexpr u32 kEnumKeyFamily = 0x38D018F8;    // m_Family
constexpr u32 kEnumKeyTemplate = 0x38D018F2;  // m_Template
constexpr u32 kEnumKeyHeadId = 0x38D018E0;    // m_HeadId
constexpr u32 kEnumKeySkinSet = 0x38D019BF;   // m_SkinSet
constexpr u32 kEnumKeyColor = 0x38D019BB;     // m_SkinColor, m_UpBodyColor, m_LowBodyColor
constexpr u32 kEnumKeyMaterial = 0x38D019BC;  // m_UpBodyMat, m_LowBodyMat

reflx::Node& fieldOrThrow(reflx::Node& value, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (auto& child : value.children) {
        if (child.hash == hash) return child;
    }

    throw Gear::LoadError(Gear::format("save constructor: missing field %s", name));
}

void set(reflx::Node& value, const char* name, u32 number) {
    auto& bytes = fieldOrThrow(value, name).value;
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = u8(number >> (i * 8));  // byte i, little endian
}

void enumKey(reflx::Node& value, const char* name, u32 key) {
    set(fieldOrThrow(value, name).children.front(), "m_enumKey", key);
}

}  // namespace

void recordConstruct(reflx::Node& value) {
    // The engine zeroes new storage before invoking these constructors (0xBB2570).
    // Nested records have already run theirs. The remaining record constructors
    // only initialize vectors/strings or are the no-op body 0x101FFEF0.
    if (value.hash == reflx::hashName("rabbids_save::Item")) {
        // 0x101B6760
        set(value, "type", kInvalidIndex);
    } else if (value.hash == reflx::hashName("rabbids_save::PlayerZombie")) {
        // 0x101C4010
        set(value, "backpackLevel", kInvalidIndex);
    } else if (value.hash == reflx::hashName("rabbids::Entity_ChoosenSpawnData_Extended")) {
        // 0x1026D870: zero EnumRef values, their enum keys, and the two invalid indices.
        set(value, "m_ShapeIdx", kInvalidIndex);
        set(value, "m_BankSoundIndex", kInvalidIndex);
        enumKey(value, "m_Family", kEnumKeyFamily);
        enumKey(value, "m_Template", kEnumKeyTemplate);
        enumKey(value, "m_HeadId", kEnumKeyHeadId);
        enumKey(value, "m_SkinSet", kEnumKeySkinSet);
        enumKey(value, "m_SkinColor", kEnumKeyColor);
        enumKey(value, "m_UpBodyMat", kEnumKeyMaterial);
        enumKey(value, "m_UpBodyColor", kEnumKeyColor);
        enumKey(value, "m_LowBodyMat", kEnumKeyMaterial);
        enumKey(value, "m_LowBodyColor", kEnumKeyColor);
    }

    // 0x102FE250: EnumRef's value and enum key are zero; DAT_10397C98 is BSS.
    // 0x102C5130: UserScore's string starts null (serialized as one UTF-16 NUL).
    // 0x101B9570: World's EnumRef and thirteen vectors start empty.
}

}  // namespace rabbids_save


namespace rabbids_save {
namespace {

// The stream of a record, as a node tree (docs/formats/reflection.md).
// [I] T276: the type id the first registered writer gave to an object key.
constexpr u8 kLegacyObjectKeyType = 0x28;
// The bytes of a u32: an object key, or the score a ProfileInfo holds.
constexpr size_t kU32Size = 4;

constexpr u8 kNodeFlagRootClass = 0x08;            // the node flags of the root class of a resource file
constexpr u16 kNodeAttributesResourceRoot = 0x20;  // the node attributes of that root (the file's `u16 0x20`)
constexpr u8 kSaveAttributeMask = 0xFF;            // the attribute mask of the profile's stream: every saved field

reflx::Node* fieldOrNull(reflx::Node& value, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (auto& child : value.children) {
        if (child.hash == hash) return &child;
    }

    return nullptr;
}

// [I] T276, host-save compatibility only: the first registered writer (2026-10-16, before the DLL's descriptors
// of 0x101C6xxx / 0x101C7xxx were traced, 2026-10-18) wrote an object key (loadedWog and its kin, the DLL's
// type 0x27) as type 0x28 with the same four bytes. The retail reader skips a field whose stream type is not
// the registered one (0xBB1FC0), which dropped the saved level state of the maintainer's shelter save. No
// registered field has type 0x28. Returns whether any node changed.
bool migrateLegacyKeyType(reflx::Node& value) {
    bool changed = false;
    if (value.type == kLegacyObjectKeyType && !value.isStruct() && !value.isArray() && value.value.size() == kU32Size) {
        value.type = kFieldTypeObjectKey;
        changed = true;
    }

    for (auto& child : value.children) changed = migrateLegacyKeyType(child) || changed;
    return changed;
}

void migrateNativeRecord(reflx::Node& value) {
    // [I] T276, host-save compatibility only: older native builds wrote byte-packed survivor
    // history. The DLL registers CharacterSave records at 0x101C6FB0 / 0x101C6740.
    if (value.hash == reflx::hashName("rabbids_save::PlayerManagerSave")) {
        if (auto* characters = fieldOrNull(value, "characters"); characters && characters->type == kFieldTypeU8) {
            const auto bytes = characters->value;
            characters->type = kFieldTypeClass;
            characters->value.clear();
            characters->elements.clear();
            characters->children.clear();
            for (u8 seen : bytes) {
                auto record = Rabbids::g_reflx_IdentifiableServicesInterface->construct(
                    reflx::hashName("rabbids_save::CharacterSave"));
                fieldOrNull(record, "seen")->value = {u8(seen != 0)};
                characters->children.push_back(std::move(record));
            }
        }
    }

    // Older native ProfileInfo accidentally embedded Score instead of the u32
    // registered by 0x101C7450. Its currentScore is the value 0x101BF100 writes.
    if (value.hash == reflx::hashName("rabbids_save::ProfileInfo")) {
        if (auto* score = fieldOrNull(value, "score"); score && score->isStruct() && !score->children.empty()) {
            if (auto* number = fieldOrNull(score->children.front(), "currentScore"))
                score->value = number->value;
            else
                score->value.assign(kU32Size, 0);
            score->type = kFieldTypeU32;
            score->children.clear();
        }
    }

    for (auto& child : value.children) migrateNativeRecord(child);
}

}  // namespace

reflx::Node recordRead(const std::vector<u8>& stream, const char* className) {
    auto& service = *Rabbids::g_reflx_IdentifiableServicesInterface;
    const u32 classHash = reflx::hashName(className);
    reflx::Node source = reflx::decodeNode(stream);

    if (source.hash != classHash) throw Gear::LoadError("save: unexpected record class");

    reflx::Node result = service.construct(classHash);
    const bool legacyKeys = migrateLegacyKeyType(source);
    if ((source.flags == kNodeFlagRootClass && source.attributes == kNodeAttributesResourceRoot) || legacyKeys) {
        // Native saves before the registered writer used the resource root header, and the first registered
        // writer's keys have another type. Rewriting also fixes their old class names and fixed-array descriptors.
        migrateNativeRecord(source);
        service.read(service.write(source, classHash, 1, kSaveAttributeMask), result, kSaveAttributeMask);
    } else {
        service.read(stream, result, kSaveAttributeMask);
    }

    return result;
}

}  // namespace rabbids_save
