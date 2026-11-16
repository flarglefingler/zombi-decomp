#include "Rabbids/Save/Records/Records.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Reflection/Reflection.h"

namespace rabbids_save {
namespace {

reflx::Node& field(reflx::Node& value, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (auto& child : value.children) {
        if (child.hash == hash) return child;
    }

    throw Gear::LoadError(Gear::format("save constructor: missing field %s", name));
}

void set(reflx::Node& value, const char* name, u32 number) {
    auto& bytes = field(value, name).value;
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = u8(number >> (i * 8));
}

void enumKey(reflx::Node& value, const char* name, u32 key) {
    set(field(value, name).children.front(), "m_enumKey", key);
}

}  // namespace

void recordConstruct(reflx::Node& value) {
    // The engine zeroes new storage before invoking these constructors (0xBB2570).
    // Nested records have already run theirs. The remaining record constructors
    // only initialize vectors/strings or are the no-op body 0x101FFEF0.
    if (value.hash == reflx::hashName("rabbids_save::Item")) {
        // 0x101B6760
        set(value, "type", 0xFFFFFFFF);
    } else if (value.hash == reflx::hashName("rabbids_save::PlayerZombie")) {
        // 0x101C4010
        set(value, "backpackLevel", 0xFFFFFFFF);
    } else if (value.hash == reflx::hashName("rabbids::Entity_ChoosenSpawnData_Extended")) {
        // 0x1026D870: zero EnumRef values, their enum keys, and the two invalid indices.
        set(value, "m_ShapeIdx", 0xFFFFFFFF);
        set(value, "m_BankSoundIndex", 0xFFFFFFFF);
        enumKey(value, "m_Family", 0x38D018F8);
        enumKey(value, "m_Template", 0x38D018F2);
        enumKey(value, "m_HeadId", 0x38D018E0);
        enumKey(value, "m_SkinSet", 0x38D019BF);
        enumKey(value, "m_SkinColor", 0x38D019BB);
        enumKey(value, "m_UpBodyMat", 0x38D019BC);
        enumKey(value, "m_UpBodyColor", 0x38D019BB);
        enumKey(value, "m_LowBodyMat", 0x38D019BC);
        enumKey(value, "m_LowBodyColor", 0x38D019BB);
    }

    // 0x102FE250: EnumRef's value and enum key are zero; DAT_10397C98 is BSS.
    // 0x102C5130: UserScore's string starts null (serialized as one UTF-16 NUL).
    // 0x101B9570: World's EnumRef and thirteen vectors start empty.
}

}  // namespace rabbids_save
