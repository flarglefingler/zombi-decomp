#pragma once

#include <vector>

#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/UserInterface/StringStruct.h"

// rabbids::InteractiveObjects (hash 0x66EAC631, registration 0x101603A0, vtable 0x10331B60):
// the four reflected panels on generators, switches and mission placeholders. The selected panel's
// prerequisites and execution triggers are evaluated by 0x1015FB10 / 0x1015FF90.
namespace Rabbids {

class InteractiveObjects final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveObjects";
    explicit InteractiveObjects(const reflx::View& values);
    static void methodsRegister();

    void reset() override;
    void init() override;
    void update(f32 dt) override;
    void select(bool selected, Player* player) override; // +0x54 (0x1015FCF0)
    void promptShow(bool show) override;                    // +0x58 (0x1015FB80)
    f32 pointHeight() const override { return position_.z; } // +0x60 (0x1015FDB0)
    f32 approachSpeedRatio() const override { return speed_; } // +0x64 (0x1015FEF0)
    f32 holdTime() const override { return duration_; }     // +0x68 (0x1015FDA0)
    const Gear::Vec3& direction() const override;
    const Gear::Vec3& point() const override;
    f32 range() const override { return range_; }
    f32 angle() const override { return angle_; }
    f32 allowedAngle() const override { return allowedAngle_; }
    bool useAtOnce() const override { return false; }
    i32 pressMode() const override { return press_; }
    i32 primaryAction() const override { return button_ == 0 ? 10 : button_ == 1 ? 8 : -1; }
    i32 secondaryAction() const override { return -1; }
    i32 genericAction() const override;
    void use(Player* player) override;                   // +0xC8 (0x1015FF90)
    bool reachPosition() const override { return reachPosition_; }
    bool reachOrientation() const override { return reachOrientation_; }
    OBJ* reachWaypoint() const override;
    bool reachTeleport() const override { return reachTeleport_; }
    bool interaction35() const override { return noAction_; }
    bool isOn() const;                                      // Test_IsOn -> +0xF8 (0x1015FF60)
    void stopInteractions();                               // Exec_StopInteractions -> 0x1015FD40

private:
    struct Panel {
        explicit Panel(const reflx::View& values);
        i32 connector = 0;
        StringStruct text;
        std::vector<ai::Trigger> needed, triggers;
        void bind(MDF* owner);
        bool ready() const;                               // 0x1015FB10
        void execute() const;
    };

    void panelSelect();                                    // 0x10160160, 0x1015F8B0
    void pointUpdate() const;                              // 0x1015FDC0
    void directionUpdate() const;                          // 0x1015FE80

    f32 range_ = 0, angle_ = 0, directionAngle_ = 0, allowedAngle_ = 0;
    Gear::Vec3 position_{};
    i32 mode_ = 0, button_ = 0, animation_ = 0, press_ = 0, initialMode_ = 0;
    f32 speed_ = 0, duration_ = 0, delay_ = 0;
    bool reachPosition_ = false, reachOrientation_ = false, reachTeleport_ = false, noAction_ = false;
    u32 waypoint_ = 0;
    Panel oneShot_, timer_, on_, off_;
    std::vector<ai::Trigger> timerDeactivate_;
    const Panel* active_ = nullptr;
    bool selected_ = false, toggle_ = false, available_ = true, prompt_ = false;
    f32 timerRemaining_ = 0;
    mutable Gear::Vec3 point_{}, direction_{};
};

} // namespace Rabbids
