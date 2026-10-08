#include "rabbids/flow/key_by_mission.h"

namespace rabbids {

i32 zd_EnumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }

KeyByMission::KeyByMission(const reflx::View& v) {
    for (size_t i = 0, n = v.arraySize("m_Keys"); i < n; i++) {
        const reflx::View e = v.element("m_Keys", i);
        Entry k;
        k.fromMission = zd_EnumValue(e, "m_FromMission");
        k.fromObjective = zd_EnumValue(e, "m_FromObjective");
        k.key = e.keyField("m_Key").value_or(0);
        keys.push_back(k);
    }
}

}  // namespace rabbids
