#pragma once

#include <vector>
#include <array>

#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// InteractiveObjects (header): InteractiveObjects, InteractiveObjectsManager.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   interactive_objects.h             InteractiveObjects
//   interactive_objects_manager.h  InteractiveObjectsManager

namespace Rabbids {

class InteractiveTemplate;
struct Player;

// rabbids::InteractiveObjects (hash 0x66EAC631, registration 0x101603A0, vtable 0x10331B60):
// the four reflected panels on generators, switches and mission placeholders. The selected panel's
// prerequisites and execution triggers are evaluated by 0x1015FB10 / 0x1015FF90.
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

// rabbids::InteractiveObjectsManager (hash 0xAA513631, size 0x118, registration 0x102B69D0,
// constructor 0x102B4AB0, vtable 0x1034B3F0; Mng_InteractiveObjects.obj in the kit world
// _kit_interne): every frame, before the objects (the AIManager's update), it tests each player
// against every registered interactive template (range, cone, sight, line of sight), groups the
// candidates by object and point, scores them with its three curves and selects the best: the
// selected template shows its prompt and takes the player's input. docs/player.md, Interactions.
class InteractiveObjectsManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveObjectsManager";

    explicit InteractiveObjectsManager(const reflx::View& values);
    ~InteractiveObjectsManager() override;

    // vt+0x0C (0x102B66E0): the attach, the AIManager's +0x7C. [I] Who calls an instance's vt+0x0C
    // isn't traced: the instance's init does here.
    void init() override;
    // vt+0x1C: nothing (the AIManager runs the update)

    // vt+0x4C (0x102B5630): the frame's selection (dt unused)
    void managerUpdate(f32 dt);

    // 0x102B4DD0 (a plain push, no duplicate check) and 0x102B5520 (every occurrence; the
    // selections' too with `alsoSelections`, else a deselect per occurrence)
    void registerTemplate(InteractiveTemplate* t);
    void unregisterTemplate(InteractiveTemplate* t, bool alsoSelections);

    // 0x102B5260
    bool registered(const InteractiveTemplate* t) const;

    // 0x102B52A0: the registered templates of a type (m_InteractiveTemplateType)
    std::vector<InteractiveTemplate*> templatesOfType(u32 type) const;

    // A selection (0x28 bytes: the vector's unused first dword, then): the templates of one object
    // at one point, and the numbers they were scored with
    struct Candidate {
        std::vector<InteractiveTemplate*> templates;  // +0x04
        f32 distance = 0;                             // +0x10: |T − P|
        f32 angle = 0;                                // +0x14: the sight's angle to it (deg)
        f32 range = 0;                                // +0x18
        f32 allowed = 0;                              // +0x1C: the allowed angle (deg)
        OBJ* object = nullptr;                     // +0x24: the templates' object (a handle)
    };

    // Player p's selection (+0x48 + p·0x28), for the tools
    const Candidate& selection(int p) const { return selections_[size_t(p)]; }

    // 0x102B54A0: a player's selection holds a busy template (vt+0xE0 above −1)
    bool anyBusy() const {
        for (int p = 0; p < playerCount_; p++)
            if (firstBusy(p)) return true;
        return false;
    }

private:
    void pick(const Candidate& e, int p);  // 0x102B4E10
    void noCandidate(int p);               // 0x102B5170
    InteractiveTemplate* firstBusy(int p) const;  // 0x102B5430

    MathCurve* m_CurveCoef_Angle = nullptr;         // +0x30 m_CurveCoef_Angle
    MathCurve* m_CurveCoef_Distance = nullptr;      // +0x38 m_CurveCoef_Distance
    MathCurve* m_CurveCoef_AllowedAngle = nullptr;  // +0x40 m_CurveCoef_AllowedAngle
    std::array<Candidate, 4> selections_;          // +0x48
    std::array<Player*, 4> players_{};          // +0xE8
    i32 playerCount_ = 0;                          // +0xFC
    std::vector<InteractiveTemplate*> templates_;  // +0x104
    bool promptShown_ = false;                     // +0x110 (shared by the players)
    bool busy_ = false;                            // +0x111
};

}  // namespace Rabbids
