#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::KeyByMission: a table of level states by mission progression, which every object that
// loads a state carries (docs/gameplay/flow/streaming.md 2): its m_Keys, each a
// rabbids::KeyByMission::Entry (0x14 bytes: m_FromMission +0 and m_FromObjective +8, data::EnumRef
// values; m_Key +0x10, the state).
namespace rabbids {

struct KeyByMission {
    struct Entry {
        i32 fromMission = 0;    // +0
        i32 fromObjective = 0;  // +8
        u32 key = 0;            // +0x10
    };

    KeyByMission() = default;
    explicit KeyByMission(const reflx::View& v);

    // 0x101B1B70: the last entry whose mission is active (or, unless `activeOnly`, validated) and whose
    // objective (0: any) is too; entry 0 with no mission always counts. -1 for none (or without the
    // mission manager)
    i32 pick(bool activeOnly) const;

    // 0x101B1F40: the state of the pick (any progression), else entry 0's, else none (0)
    u32 key() const;

    std::vector<Entry> keys;  // m_Keys (+4 data, +8 count)
};

// A data::EnumRef field's value (m_value; its m_enumKey isn't read)
i32 enumValue(const reflx::View& v, const char* name);

}  // namespace rabbids
