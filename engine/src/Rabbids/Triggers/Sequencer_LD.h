#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

// Sequencer_LD (header): the level designer's script that most objects of the levels carry as an AI modifier. It holds
// a list of sequences; each waits for the sequences it follows, then for its activation tests, then runs its
// execution triggers once. Sequencer_LD.cpp has the behaviour (reset, init, update and the three trigger methods
// Test_SeqOver, Exec_SeqStart and Test_SubSeqOver); this header has the class and its sequence record.
//
// rabbids::Sequencer_LD (hash 0x805CBE1E, 0x80 bytes; registration 0x10249500, constructor 0x10248740,
// vtable 0x103448B0): a level designer's script, a list of sequences: when all of a sequence's
// activation tests pass (AND, or OR), after its delays, it runs its execution list once
// (docs/gameplay/flow/scripts.md 3). 797 in the data; an object with this AI modifier, switched on and
// off like any.
namespace Rabbids {

class Sequencer_LD final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Sequencer_LD";

    // rabbids::Sequencer_LD::Sequence (0x5EAD0C14, 0x88 bytes; registration 0x10249170)
    struct Sequence {
        std::vector<i32> finishedSequences;  // +0x04 m_FinishedSequences (data +8, count +0xC)
        f32 activationDelay = 0;             // +0x14 m_ActivationDelay
        f32 randomMin = 0, randomMax = 0;    // +0x18 / +0x1C m_ActivationDelay_RandomMin / _RandomMax
        f32 activationCurrent = 0;           // +0x20
        bool stillTrue = false;              // +0x24 m_ActivationTriggers_StillTrue
        std::vector<ai::Trigger> activation; // +0x28 m_ActivationTriggers (data +0x2C, count +0x30)
        i32 connector = 0;                   // +0x38 m_LogicalConnector: 0 AND, 1 OR
        f32 executionDelay = 0;              // +0x3C m_ExecutionDelay
        f32 executionCurrent = 0;            // +0x40
        std::vector<ai::Trigger> execution;  // +0x44 m_ExecutionTriggers (data +0x48, count +0x4C)
        bool complete = false;               // +0x54 m_SequenceComplete
        bool validated = false;              // +0x55 m_ConditionsValidated
        bool save = false;                   // +0x56 m_Save
        struct Bypass {
            std::vector<u32> activate, deactivate;  // m_ToActivate / m_ToDeactivate
            std::vector<ai::Trigger> exec;           // m_ExecTriggers
        } skip;                             // +0x58 m_Skip
    };

    explicit Sequencer_LD(const reflx::View& values);

    // 0x10249500: the class's three methods (vt+0x28)
    static void methodsRegister();

    // vt+0x10 (0x10248F80): every sequence's delays back to its data's and its flags cleared, the
    // activation delay |MTH_FloatRand(min, max) + delay| (min and max swapped when reversed), +0x78 (save on
    // change) m_Save without m_Reinit or any sequence's m_Save; then all re-armed (0x10248BA0(1, 0): a
    // second draw), the cursor (+0x74) and +0x40 cleared
    void reset() override;

    // vt+0x14 (0x10248F40): with +0x78, the save's record restored (0x101BE640 -> 0x10248CA0: [I] no
    // saves). [I] The triggers bound here (ai::Trigger::bind: the original binds them at the load)
    void init() override;

    // vt+0x1C (0x10251910, rabbids::AIRoot's): vt+0x48 (0x102488C0, update) with the frame's dt; vt+0x4C
    // and vt+0x50 do nothing for the sequencer
    void update(f32 dt) override;

    // 0x10248A70: every sequence complete, +0x40 set, (with `save`, +0x78 and m_Save, the save's
    // 0x101C0190: [I] no saves), then switched off: its AI modifier (MDF_ControlApplySet) or, with
    // m_DeactivateObjectWhenComplete, its object (OBJ_ControlApplySet)
    void completeAll(bool save);
    void coopRestorePassage();

    // 0x10248BA0: every sequence re-armed (delays back, flags cleared; with `random` the activation
    // delay drawn), +0x40 cleared; with `apply` the modifier or object applied again (and saved: [I])
    void rearm(bool random, bool apply);

    // Ours (co-op, docs/after-finishing/coop.md 12.50): true while activationTest tests a sequence whose
    // execution starts or completes a mission objective (a mission step): a player-0 zone test then passes
    // for any player of the session (TriggerTestObjects.cpp pivotInBV)
    static bool missionStepTesting() { return missionStepTesting_; }
    static bool everyPlayerTesting() { return everyPlayerTesting_; }  // ours (co-op): CoopLink::everyPlayerSequencer

    bool allComplete() const { return allComplete_; }                      // +0x40 m_AllSequencesComplete
    const std::vector<Sequence>& sequences() const { return m_Sequences; }  // +0x30

private:
    // 0x10248A00: how many activation triggers with a method return non-zero; AND (0): every one (an
    // empty or unbound trigger in the list: never, known-bugs #101), OR (1): one at least, else never
    static bool activationTest(const Sequence& sequence);

    // 0x10248B10: with `run` every execution trigger with a method run in order; the sequence complete;
    // (with `run`, +0x78 and its m_Save: the save, [I] no saves)
    void execute(Sequence& sequence, bool run);
    void saveRecord();                               // 0x101C0190 -> 0x10248D30
    void bypassRun(const Sequence::Bypass& bypass);  // 0x1024E330

    static inline bool missionStepTesting_ = false;  // ours (co-op): see missionStepTesting
    static inline bool everyPlayerTesting_ = false;  // ours (co-op): see everyPlayerTesting
    std::vector<Sequence> m_Sequences;           // +0x30 m_Sequences
    bool allComplete_ = false;                   // +0x40
    bool m_Reinit = false;                       // +0x41 m_Reinit
    bool m_DeactivateObjectWhenComplete = false;  // +0x42 m_DeactivateObjectWhenComplete
    bool m_Save = false;                         // +0x43 m_Save
    bool saveOnChange_ = false;                  // +0x78
    Sequence::Bypass m_SkipActivate;  // +0x44 m_SkipActivate / +0x54 m_SkipDeactivate / +0x64 m_SkipTriggers
};

}  // namespace Rabbids
