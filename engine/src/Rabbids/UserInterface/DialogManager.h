#pragma once

#include <deque>
#include <vector>
#include <string>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/Texts.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Audio/SoundPlayers.h"

// DialogManager (header): the dialogue voice and the texts it plays.
//   DialogManager  the one voice the dialogues play (priorities, the radio's click, static and end, the subtitles)
//   Dialog         a level's dialogue lines, played by Exec_Dialog_Play, with the random speech
//   StringStruct   a localised text named by its owner object and two ranks (the interactive prompts')
// Specified by docs/gameplay/flow/dialogues.md. Included by about fifty files: the manager's calls (play, ownerPlay,
// cineEnd) and StringStruct are the dialogue and prompt texts' way in.
// Was (folded together in wave 4, docs/after-finishing/target-structure.csv): DialogManager.h, Dialog.h,
// StringStruct.h.

namespace Rabbids {

// rabbids::DialogManager (Mng_Dialog.obj in _kit_fixe; hash 0x5D2EB805, size 0x110, registration
// 0x10299A40, constructor 0x10297EC0 setting DAT_1038EAFC, vtable 0x10349440: reset vt+0x10
// 0x102997E0, update vt+0x1C 0x102992D0): the one voice the dialogues play. A line (a text file's
// entry's first line, through TeXTs::DialogSDK) starts its voice (slib::ai) unless a line of a higher
// priority still plays; a radio's line (its speaker, the line's LYN_Output, in m_dialogSpecificBank)
// is preceded by the Prepper radio's click and static (SND_PrepperVoice_Radio's kit) and followed by
// its end; the subtitle (the HUD's player 9) is shown when the option allows. The levels' scripts ask
// whether the voice still plays (Test_IsDialogFinished). docs/gameplay/flow/dialogues.md.
class DialogManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DialogManager";

    // 0x10297EC0 (the global DAT_1038EAFC) with the reflected fields
    explicit DialogManager(const reflx::View& values);
    ~DialogManager() override;

    // DAT_1038EAFC
    static DialogManager* instance();

    // 0x10299A40's methods (vt+0x28): Exec_PlayDialog (0x10297E90 ->
    // 0x10298490) and Exec_PlayCineDialog (0x10297E60 -> 0x10298420).
    static void methodsRegister();

    // vt+0x10 (0x102997E0)
    void reset() override;

    // vt+0x1C (0x102992D0)
    void update(f32 dt) override;

    // 0x10298CC0: the subtitles cleared and hidden, the voice stopped, the cinematic's state cleared
    // (also the game flow's, at its return to the front end, 0x1019F710)
    void cineEnd();

    // 0x10298AC0 (through 0x10298AA0, which needs the TXT modifier): a line of `cursor`'s file played
    // when `priority` is 0 or above the current one's (+0xE4): the entry of `txdRank` (its sub-entry
    // `sub` unless −1; none chosen for −1) or, with `random`, a random one of the file's (sub-entry `sub`),
    // its last line (vt+0x34) played (0x102988A0) and kept (+0xE0) with the priority. A rank to skip
    // (+0xEC, skipRankSet) equal to `txdRank` is skipped once, before the priority is looked at
    void play(MDF* txt, TeXTs::TextCursor* cursor, bool random, i32 txdRank, i32 sub, i32 priority);

    // Exec_PlayDialog's body (0x10298490): the text owner kept (+0xD0), the speaker when there's one
    // (+0xE8), the owner's TXT modifier's file `rank` (TeXTs vt+0x20) and its line played (0x10298AC0)
    void scriptPlay(OBJ* owner, OBJ* speaker, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority);

    // 0x10298420, from an EVE type-21 A423B612 cue stock: OLI key at +0,
    // cue duration at +0x14. The voice's duration and cinematic timer are
    // held separately, and the next update ends the shorter one.
    void cineLinePlay(u32 lineKey, f32 cueDuration);

    // 0x10298830: with `owner` and its TXT modifier (OBJ_MDFGet class 8), its file `rank` (TeXTs vt+0x20)
    // and that file's line played (0x10298AC0); the text owner and the speaker as they were (a door's
    // Prepper hack, docs/gameplay/scanner.md 5)
    void ownerPlay(OBJ* owner, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority);

    // What Exec_Dialog_Play (0x1017A800) and Test_IsDialogFinished (0x10030CC0) test first: the missions
    // at the mission manager's list's indices 0x13 and 0x12 (0x102E6B80 then 0x102E6E90; in the data
    // Load out, M16, and Retrieve Panacea, M15) either active; then the game flow's flag 0x200 or its
    // FIRe players 0x240 (6 and 9, a video's)
    static bool heldMissionsActive();
    static bool flowHoldsDialogues();

    // 0x10298800: its voice (+0x84) still plays (SND_InstanceIsPlaying)
    bool voicePlaying() const;

    // +0xE8: the speaker the next line's voice is placed at (Exec_Dialog_Play's m_Speaker, Exec_PlayDialog's)
    void speakerSet(OBJ* speaker);

    // +0xEC: the rank the next play of that rank skips (once). The one writer in the DLL is the former
    // survivor's loot handover (0x10097CD7: 0x8F, the pistol's discovery line, PlayerItemDiscovery.txd)
    void skipRankSet(i32 rank) { skipRank_ = rank; }

    // Tools: the line playing (+0xE0, 0xFFFFFFFF none), its priority (+0xE4), the radio's state (+0xF0)
    u32 line() const { return line_; }
    i32 priority() const { return priority_; }
    i32 radioState() const { return radioState_; }

private:
    // line_'s value while no line plays (+0xE0: set by reset and when the voice is over; `line()` returns it)
    static constexpr u32 kNoLine = 0xFFFFFFFFu;

    // 0x102988A0: the line's voice (TeXTs vt+0x5C; nothing without one) started after the previous one
    // and the radio's static are stopped; a radio speaker's click first (the voice paused until it's
    // over); placed at the speaker; its subtitle (unless the universe's option +0x10D5 hides it)
    void linePlay(u32 line);

    // 0x10298620 / 0x10298660: the speaker's radio bank (m_dialogSpecificBank's m_ID of its type), −1
    // for none
    i32 speakerBank(const char* output) const;

    // 0x10298BF0: the radio's static stopped and its end (item 2 of the bank) played
    void radioEnd();

    // The subtitles (Rabbids/UserInterface/DialogManager.cpp)
    // 0x10298D60: shown on the HUD (0x1012ED30) when m_Subtitles_Display and player 0, and kept with
    // its time: the voice's × m_Subtitles_Overtime below m_Subtitles_Max_Duration, else plus
    // m_Long_Subtitles_Overtime
    void subtitleAdd(const char* text, f32 duration);

    // 0x10298E10: the subtitles whose time is over dropped, the HUD's hidden when none is left
    void subtitlesExpire();

    // 0x10299000: their times counted down (a negative one to 0)
    void subtitlesCount(f32 dt);

    // 0x10298370: a cinematic's line's timers (+0xD4, +0xD8), its end (0x10298CC0) when the shorter is
    // over.
    void cineUpdate(f32 dt);

    // Reflected (+0x32..+0x48)
    bool m_Subtitles_Display = true;      // +0x32 m_Subtitles_Display
    f32 m_Subtitles_Overtime = 1.5f;      // +0x34 m_Subtitles_Overtime
    f32 m_Subtitles_Max_Duration = 15.0f;  // +0x38 m_Subtitles_Max_Duration
    f32 m_Long_Subtitles_Overtime = 5.0f;  // +0x3C m_Long_Subtitles_Overtime
    struct SpecificBank {
        i32 type = 0;  // m_type: the speaker's (0x10298660)
        i32 id = 0;    // m_ID: the radio kit's bank
    };

    std::vector<SpecificBank> m_dialogSpecificBank;  // +0x40 m_dialogSpecificBank (+0x44 data, +0x48 count)

    // Run time
    struct Subtitle {
        const char* text = nullptr;
        f32 time = 0;
    };

    std::deque<Subtitle> subtitles_;  // +0x60 (push_front, 0x10299750)
    i32 voice_ = 0;                   // +0x84: the voice's instance
    SoundKitPlayer radioSounds_;   // +0x88: on the radio's object (0x10039B30)
    bool cineFlagCC_ = false;         // +0xCC
    OBJRef* m_TextOwner = nullptr;  // +0xD0: Exec_PlayDialog's m_TextOwner
    f32 cineTimer_ = -1.0f, cineTimer2_ = -1.0f;  // +0xD4, +0xD8
    bool cine_ = false;               // +0xDC
    u32 line_ = kNoLine;             // +0xE0
    i32 priority_ = 0;                // +0xE4
    OBJRef* speaker_ = nullptr;    // +0xE8
    i32 skipRank_ = -1;               // +0xEC
    i32 radioState_ = 0;              // +0xF0: 1 the click plays (the voice paused), 2 the voice, 3 its end
    i32 radioBank_ = -1;              // +0xF4
    i32 radioStatic_ = 0;             // +0xF8: the static's instance (item 3)
    f32 voiceLeft_ = 0;               // +0x100: the voice's duration, counted down once the click is over
    OBJRef* radio_ = nullptr;      // +0x104: SND_PrepperVoice_Radio.obj (C2D02887, _kit_NPC)
    i32 radioClick_ = 0;              // +0x108: the click's instance (item 1)
};

// rabbids::Dialog (hash 0xE3CFD15F, size 0x58, registration 0x1017AF00, constructor 0x1017AE70,
// vtable 0x10333FD8; base rabbids::AIBasic): a level's dialogue lines (LD_Dials_Root_M01.obj...), its
// object's TXT modifiers, each a file of lines by rank. The scripts play a line with Exec_Dialog_Play
// through the dialogue manager (Rabbids/UserInterface/DialogManager.h); with m_RandomSpeech it plays a random
// line of its own every m_RandomSpeech_Delay. docs/gameplay/flow/dialogues.md 2.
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

// rabbids::StringStruct (hash 0xFC3E4161, size 0x14, registration 0x1003ABA0): a localised text
// named by its owner object's text modifier and two ranks (m_String_TxtOwner +0, an object
// reference; m_String_TxtRank +8, the owner's text file; m_String_TxdRank +0xC, the file's entry;
// m_String_TxdSubRank +0x10, a sub-entry, −1 none). The interactive templates' prompts are ones.
struct StringStruct {
    StringStruct() = default;

    // The struct field `name` of a reflected instance
    StringStruct(const reflx::View& values, const char* name);

    u32 owner = 0;      // +0: the owner object's key (InteractiveText.obj for the prompts)
    i32 txtRank = 0;    // +8
    i32 txdRank = -1;   // +0xC
    i32 subRank = -1;   // +0x10

    // TextGet (0x10010D10): the text through TeXTs::DialogSDK (the owner's text modifier, class 8,
    // OBJ_MDFGet), L"MISSING OASIS ID" for a rank of −1; empty without an owner, a modifier or a
    // line. [I] The owner is resolved through ai::EngineInterface's stand-in (docs/deviations.md T9).
    std::string text() const;

    // TextGet with the owner object itself (an application's own object, +0x1C)
    static std::string textOf(OBJ* ownerObject, i32 txtRank, i32 txdRank, i32 subRank);

    // 0x10010C50: its text entry's +0x3C (TeXTs::DialogSDK vt+0x3C, mu16_User0: 1 for the prompts
    // that are messages, "Locked Door"...), through the same chain as text(); 0 without an owner
    // or a text modifier, 0xFFFFFFFF without an entry
    u32 user0() const;
};

}  // namespace Rabbids
