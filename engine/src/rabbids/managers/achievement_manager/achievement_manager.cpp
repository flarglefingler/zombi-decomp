#include "rabbids/managers/achievement_manager/achievement_manager.h"

#include "rabbids/flow/flow_log.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/flow/key_by_mission.h"
#include <cstdio>

namespace rabbids {

AchievementManager::AchievementManager(const reflx::View& values) {
    // 0x102B1090, attach 0x102B1660.
    structSet(values.structField("m_AchievementMngStruct"));
    displayDuration_ = values.f32Field("m_AchievementDisplayDuration").value_or(0);
    if (AIManager* manager = AIManager::instance()) manager->achievementsSet(this);
}

AchievementManager::~AchievementManager() {
    // 0x102B1170.
    if (AIManager* manager = AIManager::instance(); manager && manager->achievements() == this)
        manager->achievementsSet(nullptr);
}

AchievementManager* AchievementManager::instance() {
    // 0x100F6510.
    const AIManager* manager = AIManager::instance();
    return manager ? manager->achievements() : nullptr;
}

void AchievementManager::structSet(const reflx::View& values) {
    // 0x102428B0 / 0x10243520, field registration 0x102455C0.
    entries_.clear();
    for (size_t i = 0; i < values.arraySize("m_AchievementList"); ++i) {
        const auto value = values.element("m_AchievementList", i);
        Entry entry;
        entry.active = value.boolField("m_IsActivate").value_or(false);
        entry.name = value.keyField("m_AchievementName").value_or(0);
        entry.type = zd_EnumValue(value, "m_Type");
        entry.pounds = value.u32Field("m_PoundToGet").value_or(0);
        entry.fever = value.f32Field("m_FeverTimer").value_or(0);
        entry.lastFever = value.f32Field("m_LastFeverTimer").value_or(0);
        entry.currentCombos = value.u32Field("m_CurrentNbComboToGet").value_or(0);
        entry.combos = value.u32Field("m_NbComboToGet").value_or(0);
        entry.comboMultiplier = value.u32Field("m_ComboXToGet").value_or(0);
        entry.kills = value.i32Field("m_KillsToGet").value_or(0);
        for (size_t j = 0; j < value.arraySize("m_DestructibleToDestroy"); ++j) {
            const auto object = value.element("m_DestructibleToDestroy", j);
            entry.objects.push_back(
                {object.boolField("m_IsActivate").value_or(false), object.keyField("m_AchievementObj").value_or(0)});
        }

        entries_.push_back(std::move(entry));
    }
}

void AchievementManager::worldInit() {
    // 0x102B1260: reset the map's old achievement definitions; earned bits survive.
    current_ = 0;
    for (Entry& entry : entries_) {
        entry.active = false;
        entry.currentCombos = entry.combos;
        entry.lastFever = 0;
        for (Object& object : entry.objects) object.active = false;
    }
}

void AchievementManager::managerUpdate(f32 dt) {
    // 0x102B14C0. The PC's notification endpoint 0x1012E370 is empty.
    // Its display queue has no producer in this DLL's AchievementManager.
    if (displayTimer_ >= 0) displayTimer_ -= dt;
}

void AchievementManager::award(u32 index) {
    // 0x102B12E0: set the profile bit after requesting the platform unlock.
    const u32 mask = 1u << (index & 31);
    if (earned_ & mask) return;

    // [I] T128: native builds have no Steam/Uplay award transport. The DLL's
    // saved mask remains independent of success (exe 0x464D00 -> 0x462F30).
    zd_FlowEvent event{zd_FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "achievement: %u", index);
    zd_FlowLogAdd(event);
    earned_ |= mask;
}

void AchievementManager::killsCheck(u32 kills) {
    // 0x102B13D0: at most one new threshold per call, in this order.
    if (kills < 50) return;
    if (!(earned_ & 1))
        award(0);
    else if (kills >= 100 && !(earned_ & 2))
        award(1);
    else if (kills >= 200 && !(earned_ & 4))
        award(2);
}

void AchievementManager::itemCheck(i32 type) {
    // 0x102B1310; the companion 0x1019F8A0 calls are empty in the PC DLL.
    if (type == 0x214)
        award(7);
    else if (type == 0x215)
        award(13);
    else if (type == 0x216)
        award(14);
}

void AchievementManager::restore(u32 saved) {
    // 0x101BE4F0 clears +0x5C; 0x102B1610 replays the first twenty saved bits.
    earned_ = 0;
    for (u32 index = 0; index < 20; ++index)
        if (saved & (1u << index)) award(index);
}

}  // namespace rabbids
