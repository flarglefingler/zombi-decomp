#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::InteractiveObjectsManager (hash 0xAA513631, size 0x118, registration 0x102B69D0,
// constructor 0x102B4AB0, vtable 0x1034B3F0; Mng_InteractiveObjects.obj in the kit world
// _kit_interne): every frame, before the objects (the AIManager's update), it tests each player
// against every registered interactive template (range, cone, sight, line of sight), groups the
// candidates by object and point, scores them with its three curves and selects the best: the
// selected template shows its prompt and takes the player's input. docs/player.md, Interactions.
namespace rabbids {

class InteractiveTemplate;
struct Player;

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

}  // namespace rabbids
