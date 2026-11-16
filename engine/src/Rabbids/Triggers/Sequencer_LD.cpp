#include "Rabbids/Triggers/Sequencer_LD.h"

#include <cmath>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Triggers/methods.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids {

namespace {
void bypassRead(Sequencer_LD::Sequence::Bypass& b, const reflx::View& v) {
    for (size_t i = 0, n = v.arraySize("m_ToActivate"); i < n; i++)
        if (auto key = v.keyElement("m_ToActivate", i)) b.activate.push_back(*key);
    for (size_t i = 0, n = v.arraySize("m_ToDeactivate"); i < n; i++)
        if (auto key = v.keyElement("m_ToDeactivate", i)) b.deactivate.push_back(*key);
    for (size_t i = 0, n = v.arraySize("m_ExecTriggers"); i < n; i++)
        b.exec.emplace_back(v.element("m_ExecTriggers", i));
}

void sequenceLog(const Sequencer_LD& s, i32 index, bool reinit) {
    FlowEvent e{FlowEvent::kSequence, index, reinit ? 1 : 0};
    e.object = s.object;
    flowLogAdd(e);
}
}  // namespace

Sequencer_LD::Sequencer_LD(const reflx::View& values) {
    // 0x10248740; the values (registration 0x10249500, the sequence's 0x10249170)
    for (size_t i = 0, n = values.arraySize("m_Sequences"); i < n; i++) {
        const reflx::View v = values.element("m_Sequences", i);
        Sequence s;
        for (size_t k = 0, m = v.arraySize("m_FinishedSequences"); k < m; k++)
            s.finishedSequences.push_back(i32(v.keyElement("m_FinishedSequences", k).value_or(0)));
        s.activationDelay = v.f32Field("m_ActivationDelay").value_or(0.0f);
        s.randomMin = v.f32Field("m_ActivationDelay_RandomMin").value_or(0.0f);
        s.randomMax = v.f32Field("m_ActivationDelay_RandomMax").value_or(0.0f);
        s.activationCurrent = v.f32Field("m_ActivationDelayCurrent").value_or(0.0f);
        s.stillTrue = v.boolField("m_ActivationTriggers_StillTrue").value_or(false);
        for (size_t k = 0, m = v.arraySize("m_ActivationTriggers"); k < m; k++)
            s.activation.emplace_back(v.element("m_ActivationTriggers", k));
        s.connector = v.i32Field("m_LogicalConnector").value_or(0);
        s.executionDelay = v.f32Field("m_ExecutionDelay").value_or(0.0f);
        s.executionCurrent = v.f32Field("m_ExecutionDelayCurrent").value_or(0.0f);
        for (size_t k = 0, m = v.arraySize("m_ExecutionTriggers"); k < m; k++)
            s.execution.emplace_back(v.element("m_ExecutionTriggers", k));
        s.complete = v.boolField("m_SequenceComplete").value_or(false);
        s.validated = v.boolField("m_ConditionsValidated").value_or(false);
        s.save = v.boolField("m_Save").value_or(false);
        bypassRead(s.skip, v.structField("m_Skip"));
        m_Sequences.push_back(std::move(s));
    }

    m_Reinit = values.boolField("m_Reinit").value_or(false);
    m_DeactivateObjectWhenComplete = values.boolField("m_DeactivateObjectWhenComplete").value_or(false);
    m_Save = values.boolField("m_Save").value_or(false);
    bypassRead(m_SkipActivate, values);

    // The whole-sequencer bypass has three direct fields, not m_Skip's wrapper.
    for (size_t i = 0, n = values.arraySize("m_SkipActivate"); i < n; i++)
        if (auto key = values.keyElement("m_SkipActivate", i)) m_SkipActivate.activate.push_back(*key);
    for (size_t i = 0, n = values.arraySize("m_SkipDeactivate"); i < n; i++)
        if (auto key = values.keyElement("m_SkipDeactivate", i)) m_SkipActivate.deactivate.push_back(*key);
    for (size_t i = 0, n = values.arraySize("m_SkipTriggers"); i < n; i++)
        m_SkipActivate.exec.emplace_back(values.element("m_SkipTriggers", i));
}

void Sequencer_LD::reset() {
    // 0x10248F80
    m_Save = m_Save && !m_Reinit;
    saveOnChange_ = m_Save;
    for (Sequence& s : m_Sequences) {
        s.activationCurrent = s.activationDelay;
        s.executionCurrent = s.executionDelay;
        s.complete = s.validated = false;
        if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
        s.activationCurrent =
            std::fabs(g_AIFunctionTable->MTH_FloatRand(s.randomMin, s.randomMax) + s.activationCurrent);
        saveOnChange_ = saveOnChange_ || s.save;
    }

    rearm(true, false);  // 0x10248BA0(1, 0)
    allComplete_ = false;
}

void Sequencer_LD::init() {
    // 0x10248F40: with +0x78, the save's record: 0x101BE640 -> 0x10248CA0. [I] The
    // triggers bound now (the original binds them as the sequencer's values load)
    for (Sequence& s : m_Sequences) {
        for (ai::Trigger& t : s.activation) t.bind(modifier);
        for (ai::Trigger& t : s.execution) t.bind(modifier);
        for (ai::Trigger& t : s.skip.exec) t.bind(modifier);
    }

    for (ai::Trigger& t : m_SkipActivate.exec) t.bind(modifier);
    if (saveOnChange_ && object) {
        if (Universe* u = Universe::instance()) {
            const auto record = u->saves().sequencerRead(object->saveKeyGet());
            if (record) {
                if (record->complete) {
                    completeAll(false);  // 0x10248CA0: no save while restoring
                    bypassRun(m_SkipActivate);
                } else {
                    for (size_t i = 0; i < m_Sequences.size() && i < record->details.size(); i++)
                        if (record->details[i] & 1) {
                            m_Sequences[i].complete = true;
                            bypassRun(m_Sequences[i].skip);
                        }
                }
            }
        }
    }
}

void Sequencer_LD::bypassRun(const Sequence::Bypass& b) {
    // 0x1024E330 (one function for the sequencer's bypass, each sequence's m_Skip and the
    // ActivatorEvent's, ecx the bypass record): every reference of the first list (record +4: data,
    // +8 count, 8-byte elements) through the object's vt+0x6C (apply) and vt+0x74 (render) with 1,
    // then the second list (+0x14, +0x18) with 0, then each exec trigger with a method (+0x24, +0x28,
    // 0x80 each: 0x102FE8D0). An element is a reference the loader's table resolved to the object
    // it made (a null one, or one that resolved to none, is skipped): the placed object, the level
    // object, not the model (objectGet: the template), as Trigger::bind's lookup.
    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE sequencer %08X bypass: %zu on, %zu off, %zu execs\n",
                    object ? object->saveKeyGet() : 0, b.activate.size(), b.deactivate.size(), b.exec.size());
    for (const auto& [keys, on] : {std::pair{&b.activate, true}, std::pair{&b.deactivate, false}})
        for (u32 key : *keys)
            if (OBJ* o = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr) {
                g_AIFunctionTable->OBJ_ControlApplySet(o, on ? 1 : 0);
                g_AIFunctionTable->OBJ_ControlRenderSet(o, on ? 1 : 0);
            }
    for (const ai::Trigger& t : b.exec)
        if (t.hasMethod()) t.run();
}

void Sequencer_LD::saveRecord() {
    // 0x101C0190 -> 0x10248D30: the record's complete from +0x40; without it, a details byte per
    // sequence with bit 1 for one whose m_Save (+0x56) and m_SequenceComplete (+0x54) are set (a
    // sequence 0x10248CA0 restored complete keeps its bit at the next save)
    if (!saveOnChange_ || !object) return;
    if (Universe* u = Universe::instance()) {
        SaveManager::SequencerRecord r;
        r.complete = allComplete_;
        if (!r.complete) {
            r.details.resize(m_Sequences.size());
            for (size_t i = 0; i < m_Sequences.size(); i++)
                if (m_Sequences[i].save && m_Sequences[i].complete) r.details[i] |= 1;
        }

        u->saves().sequencerWrite(object->saveKeyGet(), r);
    }
}

void Sequencer_LD::rearm(bool random, bool apply) {
    // 0x10248BA0
    allComplete_ = false;
    for (Sequence& s : m_Sequences) {
        s.activationCurrent = s.activationDelay;
        s.complete = s.validated = false;
        s.executionCurrent = s.executionDelay;
        if (random) {
            if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
            s.activationCurrent =
                std::fabs(g_AIFunctionTable->MTH_FloatRand(s.randomMin, s.randomMax) + s.activationCurrent);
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
    for (Sequence& s : m_Sequences) s.complete = true;
    allComplete_ = true;

    // 0x10248A70 writes the record (0x101C0190) only when the sequencer is saved as a whole (+0x43: m_Save without
    // m_Reinit) as well as on change (+0x78: that, or any sequence's m_Save). A sequencer whose own m_Save is off keeps
    // what its saved sequences' executions wrote (execute: `complete` clear and the details' bits), which the restore
    // (0x10248CA0) marks complete each with its own m_Skip; a whole-sequencer `complete` runs only the sequencer's
    // bypass lists. 173 of the data's 789 sequencers are saved by sequence only (docs/gameplay/flow/saves.md,
    // Sequencer records); until 2026-11-14 the record was written `complete` for them too.
    if (save && saveOnChange_ && m_Save) saveRecord();
    sequenceLog(*this, -1, false);
    if (m_DeactivateObjectWhenComplete)
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
    else
        g_AIFunctionTable->MDF_ControlApplySet(modifier, 0);
}

bool Sequencer_LD::activationTest(const Sequence& s) {
    // 0x10248A00
    size_t passed = 0;
    for (const ai::Trigger& t : s.activation)
        if (t.hasMethod() && t.run() != 0) passed++;
    if (s.connector == 0) return passed == s.activation.size();

    return s.connector - 1 == 0 && passed != 0;
}

void Sequencer_LD::execute(Sequence& s, bool run) {
    // 0x10248B10
    if (run)
        for (const ai::Trigger& t : s.execution)
            if (t.hasMethod()) t.run();
    s.complete = true;
    if (run && s.save) saveRecord();
    sequenceLog(*this, i32(&s - m_Sequences.data()), false);
}

void Sequencer_LD::update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x102488C0)
    bool all = true;
    for (const Sequence& s : m_Sequences)
        if (!s.complete) {
            all = false;
            break;
        }
    if (all) {
        if (!m_Reinit) {
            completeAll(true);
        } else {
            rearm(false, true);
            sequenceLog(*this, -1, true);
        }

        return;
    }

    const i32 count = i32(m_Sequences.size());
    for (Sequence& s : m_Sequences) {
        if (s.complete) continue;

        // The sequences that must be complete first (an index out of the list doesn't count)
        bool waiting = false;
        for (i32 f : s.finishedSequences)
            if (-1 < f && f < count && !m_Sequences[size_t(f)].complete) {
                waiting = true;
                break;
            }
        if (waiting) continue;
        if (0.0f < s.activationCurrent) {
            s.activationCurrent = s.activationCurrent - dt;
        } else if (!s.validated) {
            s.validated = activationTest(s);
        } else if (0.0f < s.executionCurrent) {
            s.executionCurrent = s.executionCurrent - dt;
        } else if (!s.stillTrue || activationTest(s)) {
            execute(s, true);
        }
    }
}

namespace {
// The three methods (0x10249500: Test_SeqOver 0x10248540, Exec_SeqStart 0x10248510, Test_SubSeqOver
// 0x10248570) on the sequencer the trigger names
i32 seqOver(ai::Model* instance, const reflx::MethodParams*) {
    // 0x10248DA0: m_AllSequencesComplete
    auto* s = dynamic_cast<Sequencer_LD*>(instance);
    return s && s->allComplete() ? 1 : 0;
}

i32 seqStart(ai::Model* instance, const reflx::MethodParams*) {
    // 0x10248B80: re-armed with the random delays, applied again; 1
    if (auto* s = dynamic_cast<Sequencer_LD*>(instance)) s->rearm(true, true);
    return 1;
}

i32 subSeqOver(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x10248DB0 {m_Sequence, m_ReverseTest}: the sequence complete, !m_ReverseTest; else m_ReverseTest.
    // An index of 0 or less never counts (`test edx, edx; jle`): known-bugs #105
    auto* s = dynamic_cast<Sequencer_LD*>(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    const i32 index = v->i32Field("m_Sequence").value_or(0);
    const bool reverse = v->u32Field("m_ReverseTest").value_or(0) != 0;  // (a bool: one byte)
    if (0 < index && index < i32(s->sequences().size()) && s->sequences()[size_t(index)].complete)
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
