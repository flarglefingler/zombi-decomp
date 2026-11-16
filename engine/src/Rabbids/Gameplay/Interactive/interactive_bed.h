#pragma once

#include <memory>

#include "Abi/ai_model.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Gameplay/Interactive/interactive_callback.h"
#include "Rabbids/Triggers/trigger.h"

// rabbids::InteractiveBed (0x31DDF48F, 0x340 bytes, registration 0x1017CCB0, constructors
// 0x1017C6E0 / 0x1017C750, vtable 0x10334298): the Safe House's and the three shelters' beds
// (docs/gameplay/flow/saves.md 1). Its embedded callback (+0x30) offers "rest"; the use starts the
// player's sleep (behaviour 0x4A, Rabbids/Behaviours/Player/behaviour_sleep.h), which switches the
// bed's cinematic (m_CineToActivate) on, refills, snapshots and saves, with the resume state its
// m_ResumeWogByMission picks.
namespace rabbids {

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
    bool useForCheck(Player* player); // tools: run the real callback's eligibility and use

private:
    bool beginCheck(Player* player);      // 0x1017C8D0
    void activate();                         // 0x1017C9A0

    std::unique_ptr<InteractiveCallback> m_interactiveCallback;  // +0x30 m_interactiveCallback
    ai::Trigger m_TriggerTest;                         // +0x2A0 m_TriggerTest
    KeyByMission m_ResumeWogByMission;                             // +0x320 m_ResumeWogByMission
    u32 m_CineToActivate = 0;                          // +0x330 m_CineToActivate
    bool on_ = true;                                  // +0x338 (the constructors' and the reset's 1)
};

}  // namespace rabbids
