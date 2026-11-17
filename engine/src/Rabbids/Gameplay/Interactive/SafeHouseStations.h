#pragma once

#include <memory>

#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/AiModel.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Triggers/trigger.h"

// The Safe House's three interactive stations, each an ai::Model that owns an InteractiveCallback:
//   - rabbids::CCTV_Office (registration 0x10183570, constructor 0x10183530): the CCTV desk that opens the
//     GamePad's CCTV application (27);
//   - rabbids::GPE_Workbench (registration 0x1017EAA0, constructor 0x1017EA60): the workbench that opens
//     the GamePad's workbench application (26);
//   - rabbids::InteractiveBed (registration 0x1017CCB0, constructors 0x1017C6E0 / 0x1017C750): the beds
//     whose use starts the player's sleep (behaviour 0x4A).
// Was: cctv_office.h (CCTV_Office), workbench.h (GPE_Workbench), InteractiveBed.h (InteractiveBed), in
// that order. Docs: docs/gameplay/flow/macro_map.md (the desk), docs/gameplay/workbench.md 3,
// docs/gameplay/flow/saves.md 1 (the beds).

namespace Rabbids {

// rabbids::CCTV_Office (hash 0xC2C09DCB, size 0x2A8, registration 0x10183570, constructor 0x10183530,
// vtable 0x10334A68; base rabbids::AIBasic): the Safe House's CCTV desk (LD_IA_CCTV.obj in
// SafeHouse_Common, its one object), an interactive callback (m_UseCCTVCallback, +0x30: a
// rabbids::InteractiveCallback, the third-person view and camera mode 4 at LD_IA_CCTV_CAM_LD_Position)
// through which the player watches the CCTV hubs on the GamePad's CCTV application (27). The scripts
// switch it on and off (Exec_CCTV_Apply). docs/gameplay/flow/macro_map.md.
class CCTV_Office final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CCTV_Office";

    explicit CCTV_Office(const reflx::View& values);

    // 0x10183570's methods (vt+0x28): Exec_CCTV_Apply (0x10183250 -> 0x10183370). (Its
    // BeforeDestroy_InteractiveTemplate_CB, 0x1017E870, an engine callback: not registered)
    static void methodsRegister();
    void init() override;
    void update(f32 dt) override;

private:
    InteractiveCallback m_UseCCTVCallback;  // +0x30 m_UseCCTVCallback
};

// rabbids::GPE_Workbench (hash 0x4FD4462F, size 0x2A8, registration 0x1017EAA0 over rabbids::AIBasic
// 0x282D6BD5, constructor 0x1017EA60, vtable 0x10334648): the Safe House's and the shelters'
// workbenches (AI_Workbench.obj in SafeHouse_Common and the three shelters' worlds). Its callback
// (m_UseWorkbenchCallback, +0x30: the third person, camera mode 4 at its pivot, the walk-in's
// teleport to POS_Workbench, the prompt InteractiveText.obj's rank 8) opens the GamePad's workbench
// application (the DRC manager's 26) while the survivor bends over the bench, and the
// application's close ends the use with the bench's exit animation. docs/gameplay/workbench.md 3.
class GPE_Workbench final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Workbench";

    explicit GPE_Workbench(const reflx::View& values);

    // vt+0x14 (0x1017E9C0): on (+0x2A1); the callback's modifier the workbench's (+0x50 = +0x20), its
    // object (0x1015E270) and its reset (vt+0x10); the delegates: the begin check (+0x1B8, cb+0x188:
    // 0x1017E910), the activation (+0x1C8, cb+0x198: 0x1017E960) and the end (+0x1D8, cb+0x1A8:
    // 0x1017E930)
    void init() override;

    // vt+0x1C (0x10251910, rabbids::AIBasic's): vt+0x48 (0x1017E8A0), vt+0x4C (nothing), vt+0x50
    // (0x101832C0)
    void update(f32 dt) override;

    bool on() const { return on_; }        // +0x2A1
    bool ended() const { return ended_; }  // +0x2A0
    const InteractiveCallback& callback() const { return *m_UseWorkbenchCallback; }

private:
    // 0x1017E910 (the begin check, with the player): the generic action 0x100003F (vt+0xF8: the
    // bench's enter); true
    bool beginCheck(Player* player);

    // 0x1017E960 (the activation): +0x2A0 0; with the DRC manager's inventory application
    // (0x102AABF0(0xC)), the action 0x100003F again, off (+0x2A1 0) and the workbench application
    // opened (the manager's 0x102ACB50); without, nothing (false)
    void activate();

    // 0x1017E930 (the end, with the abort): +0x2A0 1, the workbench application closed (the
    // manager's 0x102ACDE0), on (+0x2A1 1)
    void end(bool aborted);

    std::unique_ptr<InteractiveCallback> m_UseWorkbenchCallback;  // +0x30 m_UseWorkbenchCallback

    // +0x2A0: 0 while a use waits for the application's close, and from the constructor (its
    // 0x100 over +0x2A0 / +0x2A1); 1 after a use's end
    bool ended_ = false;
    bool on_ = true;  // +0x2A1
};

// rabbids::InteractiveBed (0x31DDF48F, 0x340 bytes, registration 0x1017CCB0, constructors
// 0x1017C6E0 / 0x1017C750, vtable 0x10334298): the Safe House's and the three shelters' beds
// (docs/gameplay/flow/saves.md 1). Its embedded callback (+0x30) offers "rest"; the use starts the
// player's sleep (behaviour 0x4A, Rabbids/Behaviours/Player/PlayerPosture.h), which switches the
// bed's cinematic (m_CineToActivate) on, refills, snapshots and saves, with the resume state its
// m_ResumeWogByMission picks.
class InteractiveBed final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveBed";
    explicit InteractiveBed(const reflx::View& values);

    // vt+0x10 (0x1017CAF0): the callback on the bed's object (its modifier the bed's, +0x50), its
    // reset (vt+0x10), the prompt (the players list's menu bank, file 5, entry 0x99; 0xA0 while the
    // save manager's machine is in state 5), the begin check and activation delegates, the base
    // point the object's position and the base direction its sight, the point's height 0, on
    // (+0x338)
    void reset() override;

    // vt+0x14 (0x1017CA80): the object's vt+0xC passed to an empty function (0x1019F8A0): nothing
    void init() override {}

    // vt+0x1C (0x1017CAA0): the callback enabled as the bed is (cb+0xA1 = +0x338), then its update
    // (vt+0x48)
    void update(f32 dt) override;

    // +0x338: offered or not (the sleep's enter clears it, its stop sets it, 0x100F81A0 / 0x100FA230)
    void onSet(bool on) { on_ = on; }
    bool on() const { return on_; }

    // 0x101B1F40 on m_ResumeWogByMission (+0x320): the state the bed's save resumes (0x100F5150)
    u32 resumeWog() const { return m_ResumeWogByMission.key(); }

    // 0x1017CA40 (on) / 0x1017CA60 (off): m_CineToActivate's object applied or not (its vt+0x6C)
    void cineApplySet(bool on);

    // 0x1017C880: m_CineToActivate's class-0x45 rank-0 instance no longer active (+0xF4); true
    // without one
    bool cineReady() const;
    const InteractiveCallback& callback() const { return *m_interactiveCallback; }
    bool useForCheck(Player* player);  // tools: run the real callback's eligibility and use

private:
    bool beginCheck(Player* player);  // 0x1017C8D0
    void activate();                  // 0x1017C9A0

    std::unique_ptr<InteractiveCallback> m_interactiveCallback;  // +0x30 m_interactiveCallback
    ai::Trigger m_TriggerTest;                                   // +0x2A0 m_TriggerTest
    KeyByMission m_ResumeWogByMission;                           // +0x320 m_ResumeWogByMission
    u32 m_CineToActivate = 0;                                    // +0x330 m_CineToActivate
    bool on_ = true;                                             // +0x338 (the constructors' and the reset's 1)
};

}  // namespace Rabbids
