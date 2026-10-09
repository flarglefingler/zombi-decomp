#pragma once

#include <memory>

#include "abi/ai_model.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/scripts/trigger.h"

// rabbids::InteractiveBed (0x31DDF48F, registration 0x1017CCB0): the Safe House and
// shelter beds. Its callback schedules behaviour 0x4A; its resume state is KeyByMission.
namespace rabbids {

class InteractiveBed final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveBed";
    explicit InteractiveBed(const reflx::View& values);

    void zd_Reset() override;
    void zd_Init() override;                 // 0x1017CAF0
    void zd_Update(f32 dt) override;
    u32 resumeWog() const { return resume_.key(); }  // 0x1017C... -> 0x101B1F40
    bool cineReady() const;                  // 0x1017C880
    const InteractiveCallback& callback() const { return *callback_; }
    bool zd_UseForCheck(zd_Player* player); // tools: run the real callback's eligibility and use

private:
    bool beginCheck(zd_Player* player);      // 0x1017C8D0
    void activate();                         // 0x1017C9A0

    std::unique_ptr<InteractiveCallback> callback_;
    ai::Trigger triggerTest_;
    KeyByMission resume_;
    u32 cineToActivate_ = 0;
};

}  // namespace rabbids
