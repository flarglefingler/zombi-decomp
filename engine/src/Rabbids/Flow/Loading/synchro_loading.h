#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SynchroLoading (hash 0x252D3313, 0xD0 bytes, base ai::Model; registration 0x101B4910,
// constructor 0x101B4530, vtable 0x10337138; 21 in the data): an area change, the second AI of an
// airlock's exit door (GPE_DoorSAS_Loading*), the Palace lift's switch and the Nightmare's door
// (docs/gameplay/flow/streaming.md 4). When its trigger fires (Test_DoorIsOpened on its door,
// Test_SubSeqOver on the lift's sequence, Test_AlwaysTrue in the Nightmare), a second later it has the
// game flow load the picked state of the next area (event 9).
namespace rabbids {

class SynchroLoading final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SynchroLoading";

    explicit SynchroLoading(const reflx::View& values);

    // 0x101B4910's methods (vt+0x28): Exec_Load
    static void methodsRegister();

    // vt+0x10 (0x101B48D0): no state picked (+0xC4), the timer at -1 (+0xC8)
    void reset() override;

    // vt+0x14 (0x101B4780): 0x1019F8A0 with the object's name (nothing)
    void init() override;

    // vt+0x1C (0x101B47A0): with the timer running, a second counted, then the load; once the state
    // picked is neither wanted nor loaded by the loading manager, it's dropped and the object switched
    // off. Idle with no state picked: the trigger fired (a method and a non-zero run) starts the timer
    // and resets the missions' recap (0x102E8FC0(0))
    void update(f32 dt) override;

    // 0x101B46E0: with no state picked, the pick of m_TargetMapByMission (0x101B1F40); with one, the
    // session's snapshot unless a life has ended (GF+0x14, 0x101C0020) and the game flow's level change
    // to it (0x101A0C00: m_TargetMapId, mode 5, or 6 with m_NoEllipseCine, posted); with none, the
    // object switched off (OBJ_ControlApplySet)
    void load();

private:
    ai::Trigger m_TriggerTest;           // +0x28 m_TriggerTest
    i32 m_TargetMapId = 0;           // +0xA8 m_TargetMapId (a data::EnumRef's value)
    KeyByMission m_TargetMapByMission;        // +0xB0 m_TargetMapByMission
    bool m_NoEllipseCine = false;    // +0xC0 m_NoEllipseCine
    u32 picked_ = 0;                // +0xC4: the state picked (DAT_1037B814 none)
    f32 timer_ = -1.0f;             // +0xC8
};

}  // namespace rabbids
