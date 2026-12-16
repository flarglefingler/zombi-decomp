#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>
#include <cstring>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Gear/Logging/Trace.h"

// Sequencer_LD (source): rabbids::Sequencer_LD (hash 0x805CBE1E, registration 0x10249500, constructor 0x10248740), a
// level designer's script of sequences (docs/gameplay/flow/scripts.md 3). The constructor reads the reflected values;
// reset (0x10248F80), init (0x10248F40) and update (0x10251910 -> 0x102488C0) are the AI modifier's life cycle; the
// sequence steps are activationTest (0x10248A00), execute (0x10248B10), rearm (0x10248BA0) and completeAll
// (0x10248A70); the save record (0x10248D30, restored by 0x10248CA0) and the bypass lists (0x1024E330) follow the
// saves; seqOver, seqStart and subSeqOver are the three trigger methods (0x10248DA0, 0x10248B80, 0x10248DB0).
// This class has its own header (Sequencer_LD.h): no files were folded into it.

namespace Rabbids {

namespace {
// m_LogicalConnector (+0x38): how a sequence's activation tests combine (0x10248A00)
constexpr i32 kConnectorAnd = 0;
constexpr i32 kConnectorOr = 1;

// The log's sequence index for the sequencer as a whole (completeAll, a re-armed sequencer)
constexpr i32 kWholeSequencer = -1;

// The save record's details byte of a sequence: bit 1 is its m_SequenceComplete with m_Save (0x10248D30, 0x10248CA0)
constexpr u8 kDetailsSequenceDone = 1;

void bypassRead(Sequencer_LD::Sequence::Bypass& bypass, const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_ToActivate"); i < n; i++) {
        if (auto key = values.keyElement("m_ToActivate", i)) bypass.activate.push_back(*key);
    }

    for (size_t i = 0, n = values.arraySize("m_ToDeactivate"); i < n; i++) {
        if (auto key = values.keyElement("m_ToDeactivate", i)) bypass.deactivate.push_back(*key);
    }

    for (size_t i = 0, n = values.arraySize("m_ExecTriggers"); i < n; i++) {
        bypass.exec.emplace_back(values.element("m_ExecTriggers", i));
    }
}

void sequenceLog(const Sequencer_LD& sequencer, i32 index, bool reinit) {
    FlowEvent event{FlowEvent::kSequence, index, reinit ? 1 : 0};
    event.object = sequencer.object;
    flowLogAdd(event);
}
}  // namespace

Sequencer_LD::Sequencer_LD(const reflx::View& values) {
    // 0x10248740; the values (registration 0x10249500, the sequence's 0x10249170)
    for (size_t i = 0, n = values.arraySize("m_Sequences"); i < n; i++) {
        const reflx::View sequenceValues = values.element("m_Sequences", i);
        Sequence sequence;

        for (size_t k = 0, m = sequenceValues.arraySize("m_FinishedSequences"); k < m; k++) {
            sequence.finishedSequences.push_back(i32(sequenceValues.keyElement("m_FinishedSequences", k).value_or(0)));
        }

        sequence.activationDelay = sequenceValues.f32Field("m_ActivationDelay").value_or(0.0f);
        sequence.randomMin = sequenceValues.f32Field("m_ActivationDelay_RandomMin").value_or(0.0f);
        sequence.randomMax = sequenceValues.f32Field("m_ActivationDelay_RandomMax").value_or(0.0f);
        sequence.activationCurrent = sequenceValues.f32Field("m_ActivationDelayCurrent").value_or(0.0f);
        sequence.stillTrue = sequenceValues.boolField("m_ActivationTriggers_StillTrue").value_or(false);

        for (size_t k = 0, m = sequenceValues.arraySize("m_ActivationTriggers"); k < m; k++) {
            sequence.activation.emplace_back(sequenceValues.element("m_ActivationTriggers", k));
        }

        sequence.connector = sequenceValues.i32Field("m_LogicalConnector").value_or(0);
        sequence.executionDelay = sequenceValues.f32Field("m_ExecutionDelay").value_or(0.0f);
        sequence.executionCurrent = sequenceValues.f32Field("m_ExecutionDelayCurrent").value_or(0.0f);

        for (size_t k = 0, m = sequenceValues.arraySize("m_ExecutionTriggers"); k < m; k++) {
            sequence.execution.emplace_back(sequenceValues.element("m_ExecutionTriggers", k));
        }

        sequence.complete = sequenceValues.boolField("m_SequenceComplete").value_or(false);
        sequence.validated = sequenceValues.boolField("m_ConditionsValidated").value_or(false);
        sequence.save = sequenceValues.boolField("m_Save").value_or(false);
        bypassRead(sequence.skip, sequenceValues.structField("m_Skip"));
        m_Sequences.push_back(std::move(sequence));
    }

    m_Reinit = values.boolField("m_Reinit").value_or(false);
    m_DeactivateObjectWhenComplete = values.boolField("m_DeactivateObjectWhenComplete").value_or(false);
    m_Save = values.boolField("m_Save").value_or(false);
    bypassRead(m_SkipActivate, values);

    // The whole-sequencer bypass has three direct fields, not m_Skip's wrapper.
    for (size_t i = 0, n = values.arraySize("m_SkipActivate"); i < n; i++) {
        if (auto key = values.keyElement("m_SkipActivate", i)) m_SkipActivate.activate.push_back(*key);
    }

    for (size_t i = 0, n = values.arraySize("m_SkipDeactivate"); i < n; i++) {
        if (auto key = values.keyElement("m_SkipDeactivate", i)) m_SkipActivate.deactivate.push_back(*key);
    }

    for (size_t i = 0, n = values.arraySize("m_SkipTriggers"); i < n; i++) {
        m_SkipActivate.exec.emplace_back(values.element("m_SkipTriggers", i));
    }
}

void Sequencer_LD::reset() {
    // 0x10248F80
    m_Save = m_Save && !m_Reinit;
    saveOnChange_ = m_Save;
    for (Sequence& sequence : m_Sequences) {
        sequence.activationCurrent = sequence.activationDelay;
        sequence.executionCurrent = sequence.executionDelay;
        sequence.complete = sequence.validated = false;
        if (sequence.randomMax < sequence.randomMin) std::swap(sequence.randomMin, sequence.randomMax);
        sequence.activationCurrent = std::fabs(
            g_AIFunctionTable->MTH_FloatRand(sequence.randomMin, sequence.randomMax) + sequence.activationCurrent);
        saveOnChange_ = saveOnChange_ || sequence.save;
    }

    rearm(true, false);  // 0x10248BA0(1, 0)
    allComplete_ = false;
}

void Sequencer_LD::init() {
    // 0x10248F40: with +0x78, the save's record: 0x101BE640 -> 0x10248CA0. [I] The
    // triggers bound now (the original binds them as the sequencer's values load)
    for (Sequence& sequence : m_Sequences) {
        for (ai::Trigger& trigger : sequence.activation) trigger.bind(modifier);
        for (ai::Trigger& trigger : sequence.execution) trigger.bind(modifier);
        for (ai::Trigger& trigger : sequence.skip.exec) trigger.bind(modifier);
    }

    for (ai::Trigger& trigger : m_SkipActivate.exec) trigger.bind(modifier);
    if (object) CoopLink::passageLoaded(object->saveKeyGet());
    if (saveOnChange_ && object) {
        if (Universe* universe = Universe::instance()) {
            const auto record = universe->saves().sequencerRead(object->saveKeyGet());
            if (record) {
                if (record->complete) {
                    completeAll(false);  // 0x10248CA0: no save while restoring
                    bypassRun(m_SkipActivate);
                } else {
                    for (size_t i = 0; i < m_Sequences.size() && i < record->details.size(); i++) {
                        if (record->details[i] & kDetailsSequenceDone) {
                            m_Sequences[i].complete = true;
                            bypassRun(m_Sequences[i].skip);
                        }
                    }
                }
            }
        }
    }
}

void Sequencer_LD::coopRestorePassage() {
    if (m_Sequences.empty()) return;
    // The first wall saves sequence 0. The second saves the whole sequencer.
    // Trigger::run normally suppresses local guest execs, including saved bypasses.
    const bool before = CoopLink::replaying();
    CoopLink::replayingSet(true);
    completeAll(false);
    bypassRun(m_Save ? m_SkipActivate : m_Sequences.front().skip);
    CoopLink::replayingSet(before);
}

void Sequencer_LD::bypassRun(const Sequence::Bypass& bypass) {
    // 0x1024E330 (one function for the sequencer's bypass, each sequence's m_Skip and the
    // ActivatorEvent's, ecx the bypass record): every reference of the first list (record +4: data,
    // +8 count, 8-byte elements) through the object's vt+0x6C (apply) and vt+0x74 (render) with 1,
    // then the second list (+0x14, +0x18) with 0, then each exec trigger with a method (+0x24, +0x28,
    // 0x80 each: 0x102FE8D0). An element is a reference the loader's table resolved to the object
    // it made (a null one, or one that resolved to none, is skipped): the placed object, the level
    // object, not the model (objectGet: the template), as Trigger::bind's lookup.
    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE sequencer %08X bypass: %zu on, %zu off, %zu execs\n",
                    object ? object->saveKeyGet() : 0, bypass.activate.size(), bypass.deactivate.size(),
                    bypass.exec.size());

    for (const auto& [keys, enable] : {std::pair{&bypass.activate, true}, std::pair{&bypass.deactivate, false}}) {
        for (u32 key : *keys) {
            if (OBJ* levelObject = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr) {
                g_AIFunctionTable->OBJ_ControlApplySet(levelObject, enable ? 1 : 0);
                g_AIFunctionTable->OBJ_ControlRenderSet(levelObject, enable ? 1 : 0);
            }
        }
    }

    for (const ai::Trigger& trigger : bypass.exec) {
        if (trigger.hasMethod()) trigger.run();
    }
}

void Sequencer_LD::saveRecord() {
    // 0x101C0190 -> 0x10248D30: the record's complete from +0x40; without it, a details byte per
    // sequence with bit 1 for one whose m_Save (+0x56) and m_SequenceComplete (+0x54) are set (a
    // sequence 0x10248CA0 restored complete keeps its bit at the next save)
    if (!saveOnChange_ || !object) return;
    if (Universe* universe = Universe::instance()) {
        SaveManager::SequencerRecord record;
        record.complete = allComplete_;
        if (!record.complete) {
            record.details.resize(m_Sequences.size());
            for (size_t i = 0; i < m_Sequences.size(); i++) {
                if (m_Sequences[i].save && m_Sequences[i].complete) record.details[i] |= kDetailsSequenceDone;
            }
        }

        universe->saves().sequencerWrite(object->saveKeyGet(), record);
    }
}

void Sequencer_LD::rearm(bool random, bool apply) {
    // 0x10248BA0
    allComplete_ = false;
    for (Sequence& sequence : m_Sequences) {
        sequence.activationCurrent = sequence.activationDelay;
        sequence.complete = sequence.validated = false;
        sequence.executionCurrent = sequence.executionDelay;
        if (random) {
            if (sequence.randomMax < sequence.randomMin) std::swap(sequence.randomMin, sequence.randomMax);
            sequence.activationCurrent = std::fabs(
                g_AIFunctionTable->MTH_FloatRand(sequence.randomMin, sequence.randomMax) + sequence.activationCurrent);
        }
    }

    if (apply) {
        if (m_DeactivateObjectWhenComplete)
            g_AIFunctionTable->OBJ_ControlApplySet(object, 1);
        else
            g_AIFunctionTable->MDF_ControlApplySet(modifier, 1);
        saveRecord();
    }
}

void Sequencer_LD::completeAll(bool save) {
    // 0x10248A70
    for (Sequence& sequence : m_Sequences) sequence.complete = true;
    allComplete_ = true;

    // 0x10248A70 writes the record (0x101C0190) only when the sequencer is saved as a whole (+0x43: m_Save without
    // m_Reinit) as well as on change (+0x78: that, or any sequence's m_Save). A sequencer whose own m_Save is off keeps
    // what its saved sequences' executions wrote (execute: `complete` clear and the details' bits), which the restore
    // (0x10248CA0) marks complete each with its own m_Skip; a whole-sequencer `complete` runs only the sequencer's
    // bypass lists. 173 of the data's 789 sequencers are saved by sequence only (docs/gameplay/flow/saves.md,
    // Sequencer records); until 2026-11-14 the record was written `complete` for them too.
    if (save && saveOnChange_ && m_Save) saveRecord();
    sequenceLog(*this, kWholeSequencer, false);
    if (m_DeactivateObjectWhenComplete)
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
    else
        g_AIFunctionTable->MDF_ControlApplySet(modifier, 0);
}

bool Sequencer_LD::activationTest(const Sequence& sequence) {
    // 0x10248A00
    // Ours (co-op, coop.md 12.50): a mission step's tests are flagged (missionStepTesting)
    bool missionStep = false;
    for (const ai::Trigger& trigger : sequence.execution) {
        const char* name = trigger.methodName();
        missionStep = missionStep || std::strstr(name, "MissionObjective") || std::strstr(name, "ValidateMission");
    }
    missionStepTesting_ = missionStep;

    size_t passed = 0;
    for (const ai::Trigger& trigger : sequence.activation) {
        if (trigger.hasMethod() && trigger.run() != 0) passed++;
    }
    missionStepTesting_ = false;

    if (sequence.connector == kConnectorAnd) return passed == sequence.activation.size();

    return sequence.connector == kConnectorOr && passed != 0;
}

void Sequencer_LD::execute(Sequence& sequence, bool run) {
    // 0x10248B10
    if (run) {
        for (const ai::Trigger& trigger : sequence.execution) {
            if (trigger.hasMethod()) trigger.run();
        }
    }

    sequence.complete = true;
    if (run && sequence.save) saveRecord();
    sequenceLog(*this, i32(&sequence - m_Sequences.data()), false);
}

void Sequencer_LD::update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x102488C0)
    bool everySequenceComplete = true;
    for (const Sequence& sequence : m_Sequences) {
        if (!sequence.complete) {
            everySequenceComplete = false;
            break;
        }
    }

    if (everySequenceComplete) {
        if (!m_Reinit) {
            completeAll(true);
        } else {
            rearm(false, true);
            sequenceLog(*this, kWholeSequencer, true);
        }

        return;
    }

    const i32 count = i32(m_Sequences.size());
    // Ours (co-op, coop.md 12.71): a sequencer whose player zones take every player (everyPlayerTesting)
    everyPlayerTesting_ = object && CoopLink::everyPlayerSequencer(object->saveKeyGet());
    for (Sequence& sequence : m_Sequences) {
        if (sequence.complete) continue;

        // The sequences that must be complete first (an index out of the list doesn't count)
        bool waiting = false;
        for (i32 finishedIndex : sequence.finishedSequences) {
            if (-1 < finishedIndex && finishedIndex < count && !m_Sequences[size_t(finishedIndex)].complete) {
                waiting = true;
                break;
            }
        }

        if (waiting) continue;
        if (0.0f < sequence.activationCurrent) {
            sequence.activationCurrent = sequence.activationCurrent - dt;
        } else if (!sequence.validated) {
            sequence.validated = activationTest(sequence);
        } else if (0.0f < sequence.executionCurrent) {
            sequence.executionCurrent = sequence.executionCurrent - dt;
        } else if (!sequence.stillTrue || activationTest(sequence)) {
            execute(sequence, true);
        }
    }
    everyPlayerTesting_ = false;
}

namespace {
// The three methods (0x10249500: Test_SeqOver 0x10248540, Exec_SeqStart 0x10248510, Test_SubSeqOver
// 0x10248570) on the sequencer the trigger names
i32 seqOver(ai::Model* instance, const reflx::MethodParams*) {
    // 0x10248DA0: m_AllSequencesComplete
    auto* sequencer = dynamic_cast<Sequencer_LD*>(instance);
    return sequencer && sequencer->allComplete() ? 1 : 0;
}

i32 seqStart(ai::Model* instance, const reflx::MethodParams*) {
    // 0x10248B80: re-armed with the random delays, applied again; 1
    if (auto* sequencer = dynamic_cast<Sequencer_LD*>(instance)) sequencer->rearm(true, true);
    return 1;
}

i32 subSeqOver(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x10248DB0 {m_Sequence, m_ReverseTest}: the sequence complete, !m_ReverseTest; else m_ReverseTest.
    // An index of 0 or less never counts (`test edx, edx; jle`): known-bugs #105
    auto* sequencer = dynamic_cast<Sequencer_LD*>(instance);
    const reflx::View* values = methodParams(params);
    if (!sequencer || !values) return 0;

    const i32 index = values->i32Field("m_Sequence").value_or(0);
    const bool reverse = values->u32Field("m_ReverseTest").value_or(0) != 0;  // (a bool: one byte)
    if (0 < index && index < i32(sequencer->sequences().size()) && sequencer->sequences()[size_t(index)].complete)
        return reverse ? 0 : 1;

    return reverse ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Test_SeqOver", 0, 0, &seqOver},
    {"Exec_SeqStart", 0, 0, &seqStart},
    {"Test_SubSeqOver", 0, 0, &subSeqOver},
};
}  // namespace

void Sequencer_LD::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
