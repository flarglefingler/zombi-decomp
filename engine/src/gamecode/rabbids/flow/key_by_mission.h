#pragma once

#include <vector>

#include "core/types.h"
#include "reflx/reflection.h"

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

    std::vector<Entry> keys;  // m_Keys (+4 data, +8 count)
};

// A data::EnumRef field's value (m_value; its m_enumKey isn't read)
i32 zd_EnumValue(const reflx::View& v, const char* name);

}  // namespace rabbids
