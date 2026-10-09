#include "rabbids/scripts/sequencer_ld.h"

#include <cmath>
#include <utility>

#include "rabbids/flow/flow_log.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
void sequenceLog(const Sequencer_LD& s, i32 index, bool reinit) {
    zd_FlowEvent e{zd_FlowEvent::kSequence, index, reinit ? 1 : 0};
    e.object = s.object;
    zd_FlowLogAdd(e);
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
        sequences_.push_back(std::move(s));
    }
    reinit_ = values.boolField("m_Reinit").value_or(false);
    deactivateObject_ = values.boolField("m_DeactivateObjectWhenComplete").value_or(false);
    save_ = values.boolField("m_Save").value_or(false);
}

void Sequencer_LD::zd_Reset() {
    // 0x10248F80
    save_ = save_ && !reinit_;
    saveOnChange_ = save_;
    for (Sequence& s : sequences_) {
        s.activationCurrent = s.activationDelay;
        s.executionCurrent = s.executionDelay;
        s.complete = s.validated = false;
        if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
        s.activationCurrent = std::fabs(g_AIFunctionTable->MTH_FloatRand(s.randomMin, s.randomMax) + s.activationCurrent);
        saveOnChange_ = saveOnChange_ || s.save;
    }
    rearm(true, false);  // 0x10248BA0(1, 0)
    allComplete_ = false;
}

void Sequencer_LD::zd_Init() {
    // 0x10248F40: (with +0x78, the save's record: 0x101BE640 -> 0x10248CA0, [I] no saves). [I] The
    // triggers bound now (the original binds them as the sequencer's values load)
    for (Sequence& s : sequences_) {
        for (ai::Trigger& t : s.activation) t.bind(modifier);
        for (ai::Trigger& t : s.execution) t.bind(modifier);
    }
}

void Sequencer_LD::rearm(bool random, bool apply) {
    // 0x10248BA0
    allComplete_ = false;
    for (Sequence& s : sequences_) {
        s.activationCurrent = s.activationDelay;
        s.complete = s.validated = false;
        s.executionCurrent = s.executionDelay;
        if (random) {
            if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
            s.activationCurrent = std::fabs(g_AIFunctionTable->MTH_FloatRand(s.randomMin, s.randomMax) + s.activationCurrent);
        }
    }
    if (apply) {
        if (deactivateObject_)
            g_AIFunctionTable->OBJ_ControlApplySet(object, 1);
        else
            g_AIFunctionTable->MDF_ControlApplySet(modifier, 1);
        // (with +0x78, the save's 0x101C0190: [I] no saves)
    }
}

void Sequencer_LD::completeAll(bool save) {
    // 0x10248A70
    for (Sequence& s : sequences_) s.complete = true;
    allComplete_ = true;
    (void)save;  // (with +0x78 and m_Save, the save's 0x101C0190: [I] no saves)
    sequenceLog(*this, -1, false);
    if (deactivateObject_)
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
    // (with `run`, +0x78 and the sequence's m_Save: the save's 0x101C0190, [I] no saves)
    sequenceLog(*this, i32(&s - sequences_.data()), false);
}

void Sequencer_LD::zd_Update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x102488C0)
    bool all = true;
    for (const Sequence& s : sequences_)
        if (!s.complete) {
            all = false;
            break;
        }
    if (all) {
        if (!reinit_) {
            completeAll(true);
        } else {
            rearm(false, true);
            sequenceLog(*this, -1, true);
        }
        return;
    }
    const i32 count = i32(sequences_.size());
    for (Sequence& s : sequences_) {
        if (s.complete) continue;
        // The sequences that must be complete first (an index out of the list doesn't count)
        bool waiting = false;
        for (i32 f : s.finishedSequences)
            if (-1 < f && f < count && !sequences_[size_t(f)].complete) {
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
i32 seqOver(ai::Model* instance, const reflx::zd_MethodParams*) {
    // 0x10248DA0: m_AllSequencesComplete
    auto* s = dynamic_cast<Sequencer_LD*>(instance);
    return s && s->allComplete() ? 1 : 0;
}

i32 seqStart(ai::Model* instance, const reflx::zd_MethodParams*) {
    // 0x10248B80: re-armed with the random delays, applied again; 1
    if (auto* s = dynamic_cast<Sequencer_LD*>(instance)) s->rearm(true, true);
    return 1;
}

i32 subSeqOver(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // 0x10248DB0 {m_Sequence, m_ReverseTest}: the sequence complete, !m_ReverseTest; else m_ReverseTest.
    // An index of 0 or less never counts (`test edx, edx; jle`): known-bugs #105
    auto* s = dynamic_cast<Sequencer_LD*>(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    const i32 index = v->i32Field("m_Sequence").value_or(0);
    const bool reverse = v->u32Field("m_ReverseTest").value_or(0) != 0;  // (a bool: one byte)
    if (0 < index && index < i32(s->sequences().size()) && s->sequences()[size_t(index)].complete) return reverse ? 0 : 1;
    return reverse ? 1 : 0;
}

reflx::zd_Method g_methods[] = {
    {"Test_SeqOver", 0, 0, &seqOver},
    {"Exec_SeqStart", 0, 0, &seqStart},
    {"Test_SubSeqOver", 0, 0, &subSeqOver},
};
}  // namespace

void Sequencer_LD::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
