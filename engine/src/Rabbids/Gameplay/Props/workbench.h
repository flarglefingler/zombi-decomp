#pragma once

#include <memory>

#include "Abi/ai_model.h"
#include "Rabbids/Gameplay/Interactive/interactive_callback.h"

// rabbids::GPE_Workbench (hash 0x4FD4462F, size 0x2A8, registration 0x1017EAA0 over rabbids::AIBasic
// 0x282D6BD5, constructor 0x1017EA60, vtable 0x10334648): the Safe House's and the shelters'
// workbenches (AI_Workbench.obj in SafeHouse_Common and the three shelters' worlds). Its callback
// (m_UseWorkbenchCallback, +0x30: the third person, camera mode 4 at its pivot, the walk-in's
// teleport to POS_Workbench, the prompt InteractiveText.obj's rank 8) opens the GamePad's workbench
// application (the DRC manager's 26) while the survivor bends over the bench, and the
// application's close ends the use with the bench's exit animation. docs/gameplay/workbench.md 3.
namespace rabbids {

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
    bool on_ = true;    // +0x2A1
};

}  // namespace rabbids
