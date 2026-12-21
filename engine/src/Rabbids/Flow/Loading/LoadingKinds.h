#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/UserInterface/DialogManager.h"

// LoadingKinds (header): the three objects of the data that start a load.
//   DynLoading       the streaming inside an area: a trigger zone asks the loading manager for a state
//   ShortcutLoading  a sewer manhole's interaction: unlock by mashing, then travel by the GamePad's map
//   SynchroLoading   the area change: an airlock's exit door, the Palace lift, the Nightmare's door
// Spec: docs/gameplay/flow/streaming.md, docs/gameplay/flow/macro_map.md 5.
// Was: dyn_loading.h, shortcut_loading.h, synchro_loading.h (each part keeps its comments, addresses and markers).

namespace Rabbids {

// rabbids::DynLoading (hash 0x6AA92AA4, 0xC0 bytes, base ai::Model; registration 0x101B1520, vtable
// 0x10336D80; 93 in the data, the AI_DL_* objects): the streaming inside an area
// (docs/gameplay/flow/streaming.md 3, docs/gpe/doors.md stage 5). When its trigger fires (92 test
// Test_PivotInBV on player 0 against their own zone), it asks the loading manager for its picked state
// (keeping the current worlds); with a state picked it waits while it loads, and drops it once the
// loading manager wants or has another.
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

    // Co-op uses the host's mission pick, including when the opener is far from this player.
    void streamFollow(u32 state) { picked_ = state; }
    static void streamSend(u32 objectKey, u32 state);
    static bool streamReady();

private:
    ai::Trigger m_TriggerTest;          // +0x28 m_TriggerTest
    KeyByMission m_TargetMapByMission;  // +0xA8 m_TargetMapByMission
    u32 picked_ = 0;                    // +0xB8 (DAT_1037B2FC none)
};

// rabbids::ShortcutLoading (hash 0xFD587D70, 0x2B8 bytes, base rabbids::InteractiveCallback;
// registration 0x101B3F60, constructor 0x101B2FF0, vtable 0x10336F18; the 10 sewer manholes,
// GPE_ShortcutManhole): a manhole's interaction (docs/gameplay/flow/macro_map.md 5). Locked, its use
// opens the GamePad's mashing (application 30, mode 1) whose success unlocks it: its shortcut discovered
// on the game manager's list, its prompt the navigation's, its activated visual. Unlocked, its use
// opens the GamePad's map to travel (the DRC manager's 0x102AC9A0), which tells it the generic action
// to play (vt+0xF8): 0x100002D back out, 0x100002E down into the sewer.
class ShortcutLoading final : public InteractiveCallback {
public:
    static constexpr const char* kClassName = "rabbids::ShortcutLoading";

    // 0x101B2FF0 and the reflected fields (0x101B3F60)
    explicit ShortcutLoading(const reflx::View& values);

    // vt+0x10 (0x101B3C50): the callback's reset (0x1015E440); +0x98 0, enabled (+0xA1); its base
    // position and direction its object's position and sight (+0x228, +0x21C); locked; the prompt the
    // unlock's (m_UnlockParams, 0x10098A10)
    void reset() override;

    // vt+0x14 (0x101B3BB0): with the game manager, its shortcut item (by m_ShortcutId) discovered while it's
    // locked: unlocked (0x101B3AB0); its visuals (0x101B39E0)
    void init() override;

    // vt+0x1C -> vt+0x48 (0x101B3280): the callback's update (0x1015D790), then the base position and
    // direction its object's again
    void update(f32 dt) override;

    // vt+0xC4 (0x101B3570): the saved generic action (vt+0xFC) 0x100002C unlocked, 0x1000029 locked; the
    // callback's begin (0x1015E300); with the player, a reach waypoint and m_Reach_Teleport, the
    // waypoint put at its distance from the manhole on the player's side, facing the manhole (the
    // object's banking up, 0x102FF6F0; vt+0x40)
    void startUse(Player* player) override;

    // vt+0xC8 (0x101B37D0): the base's lock (0x1015E380); unlocked, the DRC manager's travel from it
    // (0x102AC9A0), else its mashing in mode 1 on it (0x102ACA00(1, object))
    void use(Player* player) override;

    // vt+0xCC (0x101B3840): aborted, the macro map travelling (0x102ABE50): its travel closed (0x102ACCF0),
    // else the mashing's close (0x102ACD50); then the callback's end (0x1015E3E0)
    void endUse(bool aborted) override;

    // 0x101B3AB0 (the mashing's success in mode 1, 0x1022FB10; the init): unlocked (+0x2B0), the prompt
    // the navigation's (m_NavigateParams) shown again (0x1015E020), the game manager's discovery
    // (0x101B38D0); with its scanner pickable and two shortcuts discovered (or no game manager), its
    // minimap mark 0x13 (0x101DF010) and the pickable analysed (0x101E0800(5, 1)); its visuals
    void unlock();

    // vt+0xF8: the generic action the use plays now (the macro map's 0x100002D / 0x100002E, the
    // mashing's 0x100002A / 0x100002B)
    void animToPlaySet(i32 action) { genericActionSet(action); }
    bool unlocked() const { return unlocked_; }  // +0x2B0
    i32 shortcutId() const { return m_ShortcutId; }  // +0x270

private:
    // 0x101B39E0: m_ActivatedVisual's render on while unlocked, m_ClosedVisual's while locked (their
    // MDF 3, MDF_ControlRenderSet)
    void visualsUpdate();

    i32 m_ShortcutId = 0;           // +0x270 m_ShortcutId (a data::EnumRef's value)
    StringStruct m_UnlockParams;    // +0x278 m_UnlockParams (rabbids::ShortcutLoading::StateSpecific {m_Text})
    StringStruct m_NavigateParams;  // +0x28C m_NavigateParams
    u32 m_ClosedVisual = 0;         // +0x2A0 m_ClosedVisual
    u32 m_ActivatedVisual = 0;      // +0x2A8 m_ActivatedVisual
    bool unlocked_ = false;         // +0x2B0
};

// rabbids::SynchroLoading (hash 0x252D3313, 0xD0 bytes, base ai::Model; registration 0x101B4910,
// constructor 0x101B4530, vtable 0x10337138; 21 in the data): an area change, the second AI of an
// airlock's exit door (GPE_DoorSAS_Loading*), the Palace lift's switch and the Nightmare's door
// (docs/gameplay/flow/streaming.md 4). When its trigger fires (Test_DoorIsOpened on its door,
// Test_SubSeqOver on the lift's sequence, Test_AlwaysTrue in the Nightmare), a second later it has the
// game flow load the picked state of the next area (event 9).
class SynchroLoading final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SynchroLoading";

    explicit SynchroLoading(const reflx::View& values);
    ~SynchroLoading() override;

    // Ours (co-op, docs/after-finishing/coop.md 12.34): the live instances, and the state a load would pick now (0: none)
    static const std::vector<SynchroLoading*>& allInstances();
    u32 stateToPick() const { return m_TargetMapByMission.key(); }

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
    ai::Trigger m_TriggerTest;          // +0x28 m_TriggerTest
    i32 m_TargetMapId = 0;              // +0xA8 m_TargetMapId (a data::EnumRef's value)
    KeyByMission m_TargetMapByMission;  // +0xB0 m_TargetMapByMission
    bool m_NoEllipseCine = false;       // +0xC0 m_NoEllipseCine
    u32 picked_ = 0;                    // +0xC4: the state picked (DAT_1037B814 none)
    f32 timer_ = -1.0f;                 // +0xC8
};

}  // namespace Rabbids
