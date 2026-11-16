#include "Rabbids/Save/Records/Records.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Reflection/Reflection.h"

namespace rabbids_save {
namespace {

reflx::Node* field(reflx::Node& value, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (auto& child : value.children) {
        if (child.hash == hash) return &child;
    }

    return nullptr;
}

// [I] T276, host-save compatibility only: the first registered writer (2026-10-16, before the DLL's descriptors
// of 0x101C6xxx / 0x101C7xxx were traced, 2026-10-18) wrote an object key (loadedWog and its kin, the DLL's
// type 0x27) as type 0x28 with the same four bytes. The retail reader skips a field whose stream type is not
// the registered one (0xBB1FC0), which dropped the saved level state of the user's shelter save. No
// registered field has type 0x28. Returns whether any node changed.
bool migrateLegacyKeyType(reflx::Node& value) {
    bool changed = false;
    if (value.type == 0x28 && !value.isStruct() && !value.isArray() && value.value.size() == 4) {
        value.type = 0x27;
        changed = true;
    }

    for (auto& child : value.children) changed = migrateLegacyKeyType(child) || changed;
    return changed;
}

void migrateNativeRecord(reflx::Node& value) {
    // [I] T276, host-save compatibility only: older native builds wrote byte-packed survivor
    // history. The DLL registers CharacterSave records at 0x101C6FB0 / 0x101C6740.
    if (value.hash == reflx::hashName("rabbids_save::PlayerManagerSave")) {
        if (auto* characters = field(value, "characters"); characters && characters->type == 2) {
            const auto bytes = characters->value;
            characters->type = 0x20;
            characters->value.clear();
            characters->elements.clear();
            characters->children.clear();
            for (u8 seen : bytes) {
                auto record = rabbids::g_reflx_IdentifiableServicesInterface->construct(
                    reflx::hashName("rabbids_save::CharacterSave"));
                field(record, "seen")->value = {u8(seen != 0)};
                characters->children.push_back(std::move(record));
            }
        }
    }

    // Older native ProfileInfo accidentally embedded Score instead of the u32
    // registered by 0x101C7450. Its currentScore is the value 0x101BF100 writes.
    if (value.hash == reflx::hashName("rabbids_save::ProfileInfo")) {
        if (auto* score = field(value, "score"); score && score->isStruct() && !score->children.empty()) {
            if (auto* number = field(score->children.front(), "currentScore"))
                score->value = number->value;
            else
                score->value.assign(4, 0);
            score->type = 6;
            score->children.clear();
        }
    }

    for (auto& child : value.children) migrateNativeRecord(child);
}

}  // namespace

reflx::Node recordRead(const std::vector<u8>& stream, const char* className) {
    auto& service = *rabbids::g_reflx_IdentifiableServicesInterface;
    const u32 classHash = reflx::hashName(className);
    reflx::Node source = reflx::decodeNode(stream);

    if (source.hash != classHash) throw core::LoadError("save: unexpected record class");

    reflx::Node result = service.construct(classHash);
    const bool legacyKeys = migrateLegacyKeyType(source);
    if ((source.flags == 8 && source.attributes == 0x20) || legacyKeys) {
        // Native saves before the registered writer used the resource root header, and the first registered
        // writer's keys have another type. Rewriting also fixes their old class names and fixed-array descriptors.
        migrateNativeRecord(source);
        service.read(service.write(source, classHash, 1, 0xFF), result, 0xFF);
    } else {
        service.read(stream, result, 0xFF);
    }

    return result;
}

}  // namespace rabbids_save
