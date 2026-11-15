// rabbids::DialogManager's line: its voice, the Prepper radio's click, static and end around a radio
// speaker's line, and its subtitle (docs/gameplay/flow/dialogues.md 3).

#include <cstring>
#include <iterator>

#include "rabbids/dialog/dialog_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
// 0x10298660: the speaker's type by the line's output (0x10301720's comparisons, in its order); one it
// doesn't name gets 2, CB-DRC's
i32 speakerType(const char* output) {
    static const char* const kNames[] = {"AnsweringMachine", "AudioLog", "CB-DRC", "HP-SAFEHOUSE", "Megaphone",
                                         "Megaphone_Multi", "Narrator", "Other", "PA System", "PlaySchool",
                                         "Radio", "TubeSpkr", "Voice"};
    for (i32 i = 0; i < i32(std::size(kNames)); i++)
        if (std::strcmp(output, kNames[i]) == 0) return i;
    return 2;
}
}  // namespace

i32 DialogManager::speakerBank(const char* output) const {
    // 0x10298620: m_dialogSpecificBank's m_ID for the speaker's type, −1 without one
    const i32 type = speakerType(output);
    for (const SpecificBank& b : specificBanks_)
        if (b.type == type) return b.id;
    return -1;
}

void DialogManager::linePlay(u32 line) {
    // 0x102988A0
    if (line == 0) return;  // (DAT_10397C98, the null key)
    TeXTs::DialogSDK* sdk = g_TeXTs_DialogSDK_Interface;
    const zd_SLIB_Sound* voice = sdk->zd_LineVoiceGet(line);  // vt+0x5C
    if (!voice) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    g_slib_ai->zd_InstanceStop(voice_);        // vt+0x68
    g_slib_ai->zd_InstanceStop(radioStatic_);
    radioState_ = 0;
    // A radio speaker (the line's LYN_Output, vt+0x50) outside a cinematic: the radio's click (item 1 of
    // the speaker's bank of SND_PrepperVoice_Radio's kit, 0x1003A4C0), the voice paused until it's over
    const char* output = sdk->zd_LineOutputGet(line);
    if (!cine_ && output) {
        radioBank_ = speakerBank(output);
        zd_OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
        if (radioBank_ >= 0 && radio) {
            radioClick_ = soundKitItemPlay(ai.OBJ_MDFGet(radio, 0x16, 0), u32(radioBank_), 1, nullptr, true);
            if (radioClick_ != 0) radioState_ = 1;
        }
    }
    // The voice (slib::ai vt+0x64; the flags 3 and the line's bit 7, which slib::ai doesn't read)
    voice_ = g_slib_ai->zd_Play(voice, 3u | (line & 0x80u), nullptr);
    if (radioState_ == 1) g_slib_ai->zd_InstancePause(voice_);  // vt+0x6C
    // At the speaker (its object's vt+0x18; vt+0x9C), which is then let go
    if (zd_OBJ* speaker = speaker_ ? ai.SCR_ObjRefResolve(speaker_) : nullptr) {
        const core::Vec3 p = speaker->zd_PosGet();
        g_slib_ai->zd_InstancePosSet(voice_, &p);
        speaker_ = nullptr;
    }
    const char* text = sdk->zd_LineTextGet(line);           // vt+0x4C
    const f32 duration = g_slib_ai->zd_SoundDurationGet(voice);  // vt+0x34
    const Universe* u = Universe::instance();
    if (u && !u->subtitlesOff()) subtitleAdd(text, duration);  // 0x10298D60 unless +0x10D5
    voiceLeft_ = duration;  // +0x100
}

void DialogManager::radioEnd() {
    // 0x10298BF0: with the radio and a bank, the static stopped and the bank's item 2 played (snk::Interface
    // vt+0x10, slib::ai vt+0xEC, vt+0x64 with the kit as the owner)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
    if (!radio || radioBank_ < 0) return;
    zd_MDF* kit = ai.OBJ_MDFGet(radio, 0x16, 0);
    g_slib_ai->zd_InstanceStop(radioStatic_);
    if (!kit) return;
    if (const zd_SLIB_Sound* end = g_slib_ai->zd_BankItemGet(g_snk_Interface->zd_KitBankGet(kit, u32(radioBank_)), 2))
        g_slib_ai->zd_Play(end, 3, kit);
}

}  // namespace rabbids
