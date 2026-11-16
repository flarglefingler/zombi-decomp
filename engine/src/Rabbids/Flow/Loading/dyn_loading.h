#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::DynLoading (hash 0x6AA92AA4, 0xC0 bytes, base ai::Model; registration 0x101B1520, vtable
// 0x10336D80; 93 in the data, the AI_DL_* objects): the streaming inside an area
// (docs/gameplay/flow/streaming.md 3, docs/gpe/doors.md stage 5). When its trigger fires (92 test
// Test_PivotInBV on player 0 against their own zone), it asks the loading manager for its picked state
// (keeping the current worlds); with a state picked it waits while it loads, and drops it once the
// loading manager wants or has another.
namespace rabbids {

class DynLoading final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DynLoading";

    explicit DynLoading(const reflx::View& values);

    // 0x101B1520's methods (vt+0x28): Test_IsLoaded, Test_IsLoading, Exec_Load
    static void methodsRegister();

    // vt+0x10 (0x101B14F0): no state picked (+0xB8)
    void reset() override { picked_ = 0; }

    // vt+0x14 (0x101B13D0): 0x1019F8A0 with the object's name (nothing). [I] The trigger bound now
    void init() override;

    // vt+0x1C (0x101B13F0)
    void update(f32 dt) override;

    // 0x101B12B0: the pick of m_TargetMapByMission (0x101B1F40) asked of the loading manager
    // (0x101B2310(state, 3, 1)); none: the object switched off
    void load();

    // 0x101B11F0 / 0x101B1330: a state picked and loaded (0x101B24D0)
    bool loaded() const;

    // 0x101B1230 / 0x101B1380: a state picked and wanted (0x101B2500)
    bool loading() const;

    // Exec_Load's body (0x101B11A0): unless a whole-session load is wanted, the load with none picked
    void execLoad();

private:
    ai::Trigger m_TriggerTest;     // +0x28 m_TriggerTest
    KeyByMission m_TargetMapByMission;  // +0xA8 m_TargetMapByMission
    u32 picked_ = 0;          // +0xB8 (DAT_1037B2FC none)
};

}  // namespace rabbids
