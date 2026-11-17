#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::AI_Mover, the GPE mover (lifts, sliding doors, moving platforms): its class, its list of moving objects and
// the two motions it runs on them (a reach to a waypoint, or a translation and/or a rotation), with the script
// methods' targets (moveSet, over, isMoving, atHalfCycle, hideObjectMover). The class comment below has the addresses.
// Was: ai_mover.h.
// Specified by docs/gpe/mover.md.

namespace Rabbids {

// Class 0xDE59D95A, registration 0x1014A270 (docs/gpe/mover.md). The mover owns a list of objects
// (rabbids::AIMovabaleObject, 0xD8 bytes each, 0x230/0x234) and runs one of two motions on them, by
// m_ReachType: 0 takes each object from where it is to a waypoint object over m_ObjectToReach_Time
// (0x10148FE0, "reach"); 1 slides it m_Translation_Distance along m_Translation_Direction (0x10149370)
// and/or turns it by m_Rotation_AxeAndDegre (0x101491B0). Each leg ends at a point; the mover waits there
// (m_Timer_WaitingAtPointA / B), plays that point's sound, and the next leg goes back.
class AI_Mover final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Mover";
    explicit AI_Mover(const reflx::View& values);
    static void methodsRegister();

    void init() override;
    void update(f32 dt) override;

    // Exec_Move (0x101482A0): +0x247 = move; a start prepares every object again (0x10148B90)
    void moveSet(bool move);

    // Test_IsOver (0x10148E00)
    bool over() const;

    // Test_IsMoving (0x10148D70): a move has been made (+0x248) and isn't over
    bool isMoving() const;

    // Test_IsAtHalfCycle (0x10148D50): the last object's flag m_IsAtHalfCycle (+0xCC), set when one of
    // its legs ended and cleared when the next update has taken the end (0x10148E80)
    bool atHalfCycle() const { return items_.back().reached; }

    // Exec_HideObjectMover (0x10148200): every object's render switch (OBJ_ControlRenderSet) set to `hide`
    // as the parameter's byte stands (the DLL passes it unchanged)
    void hideObjectMover(bool hide);

private:
    // rabbids::AIMovabaleObject (0xD8 bytes: the offsets are the item's, as int indices in the comments)
    struct MovingObject {
        u32 key = 0;                     // [0] m_Object: the moving object (the owner for an empty list)
        u32 destination = 0;             // [2] m_ObjectToReach: this object's own waypoint (reach)
        Gear::Mat4 from{}, to{};         // [4] m_Mat_Original and [0x14] m_Mat_ToReach (the reach legs' ends)
        i32 reachLegs = 0;               // [0x24] m_ObjectToReach_CurrentCycle
        bool reachStopped = false;       // [0x25] m_ObjectToReach_Stop
        f32 reachElapsed = 0;            // [0x26] m_ObjectToReach_TimeElapase
        i32 legs = 0;                    // [0x27] m_Translation_CurrentCycle
        Gear::Vec3 direction{};          // [0x28] m_TranslationReach_Direction: the unit direction of the leg
        i32 rotationLegs = 0;            // [0x2B] m_Rotation_CurrentCycle
        bool rotationReturning = false;  // [0x2C] m_Rotation_SecondHalfCycle
        f32 angleMax = 0;                // [0x2D] m_AngleZ_Max (radians), then [0x2F] Y and [0x31] X
        f32 angle = 0;                   // [0x2E] m_AngleZ_Current, then [0x30] Y and [0x32] X: the one axis in use
        bool reached = false;            // [0x33] m_IsAtHalfCycle
        bool returning = false;          // +0xCD m_MoveBack: the translation's leg back (the return speed)
        f32 wait = 0;                    // [0x34] m_Timer_OnPoint
        bool atPointA = true;            // [0x35] m_IsPointA

        // [0x10]/[0x20]: the translation's ends (the matrices' translation rows, swapped at each leg)
        Gear::Vec3 start{}, end{};
    };

    OBJ* resolve(const MovingObject& item) const;
    void prepare();                                                   // 0x10148B90
    void prepareReach(MovingObject& item, OBJ* target);               // 0x10148470
    void prepareTranslation(MovingObject& item, OBJ& target);         // 0x101487F0
    void prepareRotation(MovingObject& item);                         // 0x10148560
    void updateTranslation(MovingObject& item, OBJ& target, f32 dt);  // 0x10149370
    void updateRotation(MovingObject& item, OBJ& target, f32 dt);     // 0x101491B0
    void updateReach(MovingObject& item, OBJ& target, f32 dt);        // 0x10148FE0
    void playPointSound(bool atPointA, OBJ* target);                  // 0x10148C80

    // The last object's counter that Test_IsOver / Test_IsMoving read (0x10148E00, 0x10148D70)
    i32 lastLegs() const;

    // ZD_MOVER_TRACE: a line per event of the mover whose object's name contains the text
    void trace(const char* event, const MovingObject* item = nullptr) const;

    std::vector<MovingObject> items_;
    Gear::Vec3 localDirection_{};
    f32 distance_ = 0, speed_ = 0, returnSpeed_ = 0;   // +0x204, +0x208, +0x20C
    f32 distanceSquared_ = 0;                          // +0x240: the leg's length squared (0x101487F0)
    f32 waitA_ = 0, waitB_ = 0;                        // +0x1E4, +0x1E8
    i32 cycleType_ = 0, cycleCount_ = 0;               // +0x224, +0x228
    i32 cycles_ = 1;                                   // +0x24C: the cycles left to make (-1 endless)
    u32 m_ObjectToReach_Obj = 0;                       // +0x1EC m_ObjectToReach_Obj
    f32 reachTime_ = 0;                                // +0x1F4
    Gear::Vec3 rotation_{};                            // +0x210 m_Rotation_AxeAndDegre (degrees)
    f32 rotationSpeed_ = 0;                            // +0x21C
    i32 m_SoundIDPlay[2]{-1, -1};                      // +0x1AC, +0x1C8 m_SoundIDPlay of the points
    SoundInstanceList pointSounds_[2];                 // +0x1B0, +0x1CC
    SoundKitPlayer sounds_;
    bool soundAtA_ = true;                             // +0x244: the point the next sound is for
    bool soundPlayed_[2]{};                            // +0x1C4 (A), +0x1E0 (B)
    bool reach_ = false;                               // +0x1A8 < 1
    bool continuousRotation_ = false;                  // +0x220
    bool automatic_ = false;                           // +0x23C
    bool hasRotation_ = false;                         // +0x245: m_Rotation_AxeAndDegre isn't zero
    bool hasTranslation_ = false;                      // +0x246: a translation with a speed (0x101487F0)
    bool moving_ = false;                              // +0x247
    bool updated_ = false;                             // +0x248
};

}  // namespace Rabbids
