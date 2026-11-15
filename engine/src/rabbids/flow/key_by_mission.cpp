#include "rabbids/flow/key_by_mission.h"

#include "rabbids/missions/mission_manager.h"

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

i32 KeyByMission::pick(bool activeOnly) const {
    // 0x101B1B70
    MissionManager* mm = MissionManager::instance();
    if (!mm) return -1;
    i32 picked = -1;
    for (size_t i = 0; i < keys.size(); i++) {
        const Entry& e = keys[i];
        bool ok = i == 0 && e.fromMission == 0;
        if (!ok) {
            s_mission* m = mm->mission(e.fromMission);  // 0x102E6B40
            if (m && (m->active || (!activeOnly && m->validated))) {
                if (e.fromObjective == 0) {
                    ok = true;
                } else {
                    const s_objective* o = m->objective(e.fromObjective);  // 0x102E6DC0
                    ok = o && (o->active || (!activeOnly && o->validated));
                }
            }
        }

        if (ok) picked = i32(i);
    }

    return picked;
}

u32 KeyByMission::key() const {
    // 0x101B1F40 (the null key DAT_1037B3B4)
    const i32 i = pick(false);
    if (i != -1) return keys[size_t(i)].key;
    return keys.empty() ? 0 : keys[0].key;
}

}  // namespace rabbids
