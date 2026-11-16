#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Abi/handles.h"
#include "Abi/texts.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::Dialog (hash 0xE3CFD15F, size 0x58, registration 0x1017AF00, constructor 0x1017AE70,
// vtable 0x10333FD8; base rabbids::AIBasic): a level's dialogue lines (LD_Dials_Root_M01.obj...), its
// object's TXT modifiers, each a file of lines by rank. The scripts play a line with Exec_Dialog_Play
// through the dialogue manager (Rabbids/UserInterface/Dialogue/dialog_manager.h); with m_RandomSpeech it plays a random
// line of its own every m_RandomSpeech_Delay. docs/gameplay/flow/dialogues.md 2.
namespace rabbids {

class Dialog final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Dialog";

    // 0x1017AE70 with the reflected fields (0x1017AF00)
    explicit Dialog(const reflx::View& values);

    // 0x1017AF00's methods (vt+0x28): Exec_Dialog_Play (0x1017A6C0 -> 0x1017A800)
    static void methodsRegister();

    // vt+0x10 (0x1017ACD0): the random speech's timer (+0x50 = m_RandomSpeech_Delay); an entry per TXT
    // modifier of the object (class 8, in their ranks' order: its rank the TXT modifiers' count before
    // it), each on its text file (TeXTs vt+0x20) of the survivor's gender: player 0's +0x3E8 (0 or 1)
    // modulo the modifier's file count (vt+0x24), the last modifier's taken for all
    void reset() override;

    // vt+0x1C (0x10251910): vt+0x48 (0x1017A7C0: with m_RandomSpeech, a random line of the entry
    // m_RandomSpeech_TxtRank from m_RandomSpeech_TxdRank, priority 0, each time the timer is over); vt+0x4C
    // and vt+0x50 nothing (0x1019F8A0)
    void update(f32 dt) override;

    // 0x1017A940: the entry of that rank, when it's enabled (+0x2C), played by the dialogue manager
    // (0x10298AA0 on DAT_1038EAFC)
    void play(i32 rank, bool random, i32 txdRank, i32 sub, i32 priority);

private:
    // An entry (0x30 bytes, +0x44 / count +0x48): its TXT modifier, the service's cursor on its file
    // (+4), its rank (+0x28), enabled (+0x2C)
    struct Entry {
        MDF* txt = nullptr;
        TeXTs::TextCursor cursor;
        i32 rank = 0;
        bool enabled = true;
    };

    bool m_RandomSpeech = false;     // +0x30 m_RandomSpeech
    f32 m_RandomSpeech_Delay = 0;     // +0x34 m_RandomSpeech_Delay
    i32 m_RandomSpeech_TxtRank = 0;   // +0x38 m_RandomSpeech_TxtRank
    i32 m_RandomSpeech_TxdRank = 0;   // +0x3C m_RandomSpeech_TxdRank
    std::vector<Entry> entries_;    // +0x44
    f32 timer_ = 0;                 // +0x50
};

}  // namespace rabbids
