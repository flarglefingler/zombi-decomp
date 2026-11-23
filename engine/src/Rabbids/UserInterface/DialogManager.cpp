// DialogManager (source): the game's dialogue voice and the texts it plays.
//   DialogManager  the one voice the dialogues play: a line starts its voice unless a line of a higher priority
//                  plays, a radio speaker's line gets the Prepper radio's click, static and end, its subtitle
//                  is shown and counted down (rabbids::DialogManager, vt+0x10 reset, vt+0x1C update)
//   Dialog         a level's dialogue lines (Exec_Dialog_Play), with the random speech
//   StringStruct   a localised text named by its owner object and two ranks (the interactive prompts')
// Specified by docs/gameplay/flow/dialogues.md (sections 2 to 4), docs/gameplay/scanner.md (5).
// Was (folded together in wave 4, docs/after-finishing/target-structure.csv): dialog_manager.cpp,
// dialog_manager_line.cpp, dialog_manager_subtitles.cpp, Dialog.cpp, StringStruct.cpp.

#include "Rabbids/UserInterface/DialogManager.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <algorithm>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/UserInterface/Hud/HudLogs.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {
DialogManager* g_instance = nullptr;  // DAT_1038EAFC

constexpr u32 kRadioObject = 0xC2D02887;  // SND_PrepperVoice_Radio.obj (_kit_NPC)

// Component classes asked of OBJ_MDFGet / MDF_GetType
constexpr i64 kTextModifierClass = 8;  // a TXT modifier: its files of lines (TeXTs)
constexpr i64 kSoundKitClass = 0x16;   // a sound kit (the radio's: SoundPlayers.cpp's kSoundKit)

// The held missions (heldMissionsActive): their indices in the mission manager's list (0x102E6B80, 0x102E6E90)
constexpr u32 kMissionRetrievePanaceaIndex = 0x12;  // M15 in the data
constexpr u32 kMissionLoadOutIndex = 0x13;          // M16 in the data

// What flowHoldsDialogues reads of the game flow: FIRe's players 6 and 9 on, a video's
// (GameFlow.cpp's kFireVideoPlayers)
constexpr u32 kFireVideoPlayers = 0x240;

// The radio's state (radioState_, +0xF0)
constexpr i32 kRadioClickPlays = 1;  // the click plays, the voice paused
constexpr i32 kRadioVoicePlays = 2;  // the voice
constexpr i32 kRadioEnds = 3;        // its end

// The items of the radio kit's bank of a speaker's type (0x1003A4C0, 0x10298BF0)
constexpr i32 kRadioClickItem = 1;   // the click before the voice
constexpr i32 kRadioEndItem = 2;     // the end after the voice
constexpr i32 kRadioStaticItem = 3;  // the static under the voice

// slib::ai vt+0x64's flags of a line's voice, and the line's bit that slib::ai doesn't read
constexpr u32 kVoiceFlags = 3;
constexpr u32 kLineVoiceFlagBit = 0x80;

constexpr size_t kMaxSubtitles = 3;  // more than this many kept: the oldest dropped (+0x70)

// [I] the room of the lines' list (+0x74) read from an entry; the DLL's own capacity is not traced (an entry
// holds one or two lines in the data)
constexpr size_t kEntryLinesCapacity = 4;

// The flow log's dialogue events (tools, FlowEvent::kDialog's a; 5 is TriggerExecDisplay.cpp's, a line played direct)
constexpr i32 kDialogVoiceOver = 0;       // the voice ended: c its line
constexpr i32 kDialogLinePlayed = 1;      // c its line's key, b its priority, text its text
constexpr i32 kDialogLineRefused = 2;     // c the rank asked for, b the priority
constexpr i32 kDialogSubtitleShown = 3;   // text the subtitle
constexpr i32 kDialogSubtitleHidden = 4;  // none left
constexpr i32 kDialogSkippedOnce = 6;     // c the rank that was to be skipped (+0xEC)

// The SCR stock Exec_PlayDialog reads (0x102984BD..0x102984EF): the offsets of its words
constexpr size_t kPlayRankOffset = 0;          // m_Rank
constexpr size_t kPlayRandomOffset = 4;        // m_Random (not 0)
constexpr size_t kPlayTxdRankOffset = 8;       // m_TxdRank
constexpr size_t kPlayTxdSubRankOffset = 0xC;  // m_TxdSubRank
constexpr size_t kPlayPriorityOffset = 0x10;   // m_priority
constexpr size_t kPlayTextOwnerOffset = 0x28;  // m_TextOwner (an object)
constexpr size_t kPlaySpeakerOffset = 0x2C;    // m_Speaker (an object)

// The EVE type-21 A423B612 cue stock Exec_PlayCineDialog reads (0x10298420)
constexpr size_t kCueLineKeyOffset = 0;      // its OLI key
constexpr size_t kCueDurationOffset = 0x14;  // the cue's duration

// A speaker's type of the line's output (speakerType)
constexpr i32 kSpeakerTypeCbDrc = 2;  // CB-DRC, the Prepper's radio: what an output the table doesn't name gets

// What StringStruct::user0 returns for a rank of -1: no entry (0x10010C50)
constexpr u32 kNoEntry = 0xFFFFFFFFu;
}  // namespace

DialogManager* DialogManager::instance() { return g_instance; }

DialogManager::DialogManager(const reflx::View& values) {
    // 0x10297EC0 and the reflected fields (0x10299A40)
    g_instance = this;
    Tuning tuning(values, kClassName);
    m_Subtitles_Display = tuning.readBool("m_Subtitles_Display");
    m_Subtitles_Overtime = tuning.readFloat("m_Subtitles_Overtime");
    m_Subtitles_Max_Duration = tuning.readFloat("m_Subtitles_Max_Duration");
    m_Long_Subtitles_Overtime = tuning.readFloat("m_Long_Subtitles_Overtime");
    for (size_t i = 0, n = values.arraySize("m_dialogSpecificBank"); i < n; i++) {
        const reflx::View bank = values.element("m_dialogSpecificBank", i);
        m_dialogSpecificBank.push_back({bank.i32Field("m_type").value_or(0), bank.i32Field("m_ID").value_or(0)});
    }
}

DialogManager::~DialogManager() {
    if (g_instance == this) g_instance = nullptr;
}

void DialogManager::reset() {
    // 0x102997E0
    subtitles_.clear();  // 0x10299270 on +0x60 (and the lines' list +0x74 emptied)
    cineTimer_ = cineTimer2_ = -1.0f;
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;

    // The radio's object (ai::EngineInterface vt+0x18), its handle (+0x104) and the sound helper on it
    OBJ* radio = g_ai_EngineInterface->objectGet(kRadioObject);
    radio_ = radio ? aiFunctions.OBJ_ObjRefGet(radio) : nullptr;
    if (OBJ* radioObject = radio_ ? aiFunctions.SCR_ObjRefResolve(radio_) : nullptr)
        radioSounds_.init(radioObject);  // 0x10039B30 on +0x88

    cineFlagCC_ = false;
    m_TextOwner = nullptr;
    line_ = kNoLine;
    priority_ = 0;
    voiceLeft_ = 0;  // (+0xFC and +0x100)
    radioState_ = 0;
    radioClick_ = 0;
    skipRank_ = -1;
}

bool DialogManager::heldMissionsActive() {
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return false;
    auto active = [missionManager](u32 index) {
        const s_mission* mission = missionManager->missionAt(index);
        return mission && missionManager->missionActive(mission->enumID);
    };

    return active(kMissionLoadOutIndex) || active(kMissionRetrievePanaceaIndex);
}

bool DialogManager::flowHoldsDialogues() {
    Universe* universe = Universe::instance();
    if (!universe) return false;
    const GameFlow& gameFlow = universe->gameFlow();

    return (gameFlow.flags() & GameFlow::kFlagCinematicCamera) != 0 || gameFlow.firePlayers() == kFireVideoPlayers;
}

bool DialogManager::voicePlaying() const {
    // 0x10298800
    return g_AIFunctionTable->SND_InstanceIsPlaying(voice_) != 0;
}

void DialogManager::speakerSet(OBJ* speaker) {
    // 0x1000B810 on +0xE8
    speaker_ = speaker ? g_AIFunctionTable->OBJ_ObjRefGet(speaker) : nullptr;
}

void DialogManager::update(f32 dt) {
    // 0x102992D0: nothing while the game flow's flag 0x10 is up (the pause)
    Universe* universe = Universe::instance();
    if (universe && (universe->gameFlow().flags() & GameFlow::kFlagPaused)) return;
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    if (aiFunctions.SND_InstanceIsPlaying(voice_) == 0) {
        if (line_ != kNoLine) {
            FlowEvent event;
            event.kind = FlowEvent::kDialog;
            event.a = kDialogVoiceOver;
            event.c = i32(line_);
            flowLogAdd(event);
        }

        line_ = kNoLine;
        priority_ = 0;
    }

    cineUpdate(dt);  // 0x10298370

    // More than three subtitles kept: the oldest dropped (+0x70)
    if (subtitles_.size() > kMaxSubtitles) subtitles_.pop_back();
    subtitlesExpire();  // 0x10298E10
    subtitlesCount(dt);  // 0x10299000
    OBJ* radio = radio_ ? aiFunctions.SCR_ObjRefResolve(radio_) : nullptr;
    switch (radioState_) {
        case kRadioClickPlays:
            // The click over: the voice resumed (slib::ai vt+0x70) and the static (item 3) started
            if (aiFunctions.SND_InstanceIsPlaying(radioClick_) != 0) return;
            radioState_ = kRadioVoicePlays;
            radioClick_ = 0;
            g_slib_ai->instanceResume(voice_);
            if (radioBank_ >= 0 && radio)
                radioStatic_ = soundKitItemPlay(aiFunctions.OBJ_MDFGet(radio, kSoundKitClass, 0), u32(radioBank_),
                                                kRadioStaticItem, nullptr, true);  // 0x1003A4C0

            return;
        case kRadioVoicePlays:
            // The voice's time over (+0x100): the helper's tracked sound stopped (0x1003A4B0)
            if (voiceLeft_ <= 0.0f) {
                radioSounds_.trackedStop();
                radioState_ = kRadioEnds;
                return;
            }

            voiceLeft_ = voiceLeft_ - dt;
            return;
        case kRadioEnds:
            radioState_ = 0;
            radioEnd();  // 0x10298BF0
            return;
        default:
            return;
    }
}

void DialogManager::play(MDF* txt, TeXTs::TextCursor* cursor, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298AA0 (nothing without the TXT modifier) -> 0x10298AC0
    if (!txt) return;
    TeXTs::DialogSDK* dialogSdk = g_TeXTs_DialogSDK_Interface;
    if (skipRank_ != -1 && skipRank_ == txdRank) {
        skipRank_ = -1;
        FlowEvent event;  // (tools)
        event.kind = FlowEvent::kDialog;
        event.a = kDialogSkippedOnce;  // skipped once: the rank was the one to skip (+0xEC)
        event.c = txdRank;
        flowLogAdd(event);

        return;
    }

    if (!(priority_ < priority || priority == 0)) {
        FlowEvent event;
        event.kind = FlowEvent::kDialog;
        event.a = kDialogLineRefused;  // refused: a line of a higher priority plays
        event.b = priority;
        event.c = txdRank;
        flowLogAdd(event);

        return;
    }

    if (!random) {
        if (txdRank != -1) dialogSdk->entrySelect(cursor, txdRank, sub);  // vt+0x30 for sub −1, else vt+0x2C
    } else {
        // DAT_1035C010's step modulo |the file's count| ([I] a count of 0 divides by zero in the DLL:
        // none in the data; the first entry here)
        const i32 count = i32(cursor->count);
        const i32 randomEntry = count ? i32(g_zd_Random.step()) % std::abs(count) : 0;
        dialogSdk->entrySelect(cursor, randomEntry, sub);
    }

    u32 lines[kEntryLinesCapacity] = {};
    const u32 lineCount = dialogSdk->entryLinesGet(cursor, lines);  // vt+0x34 into +0x74
    if (lineCount == 0) return;

    // (the loop's counter never moves: the line taken is the last of the entry's)
    const u32 line = lines[lineCount - 1];
    linePlay(line);  // 0x102988A0
    line_ = line;
    priority_ = priority;
    FlowEvent event;  // (tools)
    event.kind = FlowEvent::kDialog;
    event.a = kDialogLinePlayed;
    event.b = priority;
    event.c = i32(line);
    if (const char* lineText = dialogSdk->lineTextGet(line))
        std::snprintf(event.text, sizeof(event.text), "%s", lineText);
    flowLogAdd(event);
    // (the lines' list emptied)
}

void DialogManager::scriptPlay(OBJ* owner, OBJ* speaker, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298490's body
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    m_TextOwner = owner ? aiFunctions.OBJ_ObjRefGet(owner) : nullptr;  // (0x1002F9A0 on +0xD0)
    if (speaker) speakerSet(speaker);
    MDF* txt = owner ? aiFunctions.OBJ_MDFGet(owner, kTextModifierClass, 0) : nullptr;
    if (!txt) return;
    TeXTs::TextCursor cursor;
    g_TeXTs_DialogSDK_Interface->fileGet(txt, rank, &cursor);  // vt+0x20
    play(txt, &cursor, random, txdRank, sub, priority);
}

void DialogManager::ownerPlay(OBJ* owner, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298830
    if (!owner) return;
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(owner, kTextModifierClass, 0);
    if (!txt) return;
    TeXTs::TextCursor cursor;
    g_TeXTs_DialogSDK_Interface->fileGet(txt, rank, &cursor);  // vt+0x20
    play(txt, &cursor, random, txdRank, sub, priority);
}

void DialogManager::cineLinePlay(u32 lineKey, f32 cueDuration) {
    // 0x10298420: the A423B612 cue stock supplied by 0x841960.
    if (!cine_) cineEnd();
    cine_ = true;
    cineTimer_ = cueDuration;
    const SLibSound* voice = g_TeXTs_DialogSDK_Interface->lineVoiceGet(lineKey);
    cineTimer2_ = g_slib_ai->soundDurationGet(voice);
    linePlay(lineKey);
}

namespace {
i32 playDialog(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_PlayDialog (0x10297E90 -> 0x10298490) {m_TextOwner, m_Random, m_Rank, m_TxdRank, m_TxdSubRank,
    // m_Speaker, m_priority}: the text owner kept (+0xD0), the speaker when it resolves (+0xE8), the
    // owner's TXT modifier's file m_Rank (TeXTs vt+0x20) and its line played; 0. The SCR stock holds
    // m_Rank at +0, m_Random at +4 (not 0), m_TxdRank at +8, m_TxdSubRank at +0xC, m_priority at
    // +0x10, the text owner at +0x28 and the speaker at +0x2C (0x102984BD..0x102984EF)
    auto* manager = dynamic_cast<DialogManager*>(instance);
    if (const auto stock = methodStock(params); !stock.empty()) {
        if (manager)
            manager->scriptPlay(stockObject(stock, kPlayTextOwnerOffset), stockObject(stock, kPlaySpeakerOffset),
                                i32(stockWord(stock, kPlayRankOffset)), stockWord(stock, kPlayRandomOffset) != 0,
                                i32(stockWord(stock, kPlayTxdRankOffset)), i32(stockWord(stock, kPlayTxdSubRankOffset)),
                                i32(stockWord(stock, kPlayPriorityOffset)));

        return 0;
    }

    const reflx::View* values = methodParams(params);
    if (!manager || !values) return 0;
    manager->scriptPlay(paramObject(*values, "m_TextOwner"), paramObject(*values, "m_Speaker"),
                        values->i32Field("m_Rank").value_or(0), values->boolField("m_Random").value_or(false),
                        values->i32Field("m_TxdRank").value_or(0), values->i32Field("m_TxdSubRank").value_or(-1),
                        values->i32Field("m_priority").value_or(0));

    return 0;
}

i32 playCineDialog(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x10297E60 -> 0x10298420 reads only the 0x8C-byte cue stock. A
    // reflected ai::Trigger view does not start a line on this path.
    const auto stock = methodStock(params);
    auto* manager = dynamic_cast<DialogManager*>(instance);
    if (manager && !stock.empty())
        manager->cineLinePlay(stockWord(stock, kCueLineKeyOffset), stockFloat(stock, kCueDurationOffset));

    return 0;
}

reflx::Method dialogManagerMethods[] = {
    {"Exec_PlayDialog", 0, 0, &playDialog},
    {"Exec_PlayCineDialog", 0, 0, &playCineDialog},
};
}  // namespace

void DialogManager::methodsRegister() { Rabbids::methodsRegister(kClassName, dialogManagerMethods); }

// rabbids::DialogManager's line: its voice, the Prepper radio's click, static and end around a radio
// speaker's line, and its subtitle (docs/gameplay/flow/dialogues.md 3).
namespace {
// 0x10298660: the speaker's type by the line's output (0x10301720's comparisons, in its order); one it
// doesn't name gets 2, CB-DRC's
i32 speakerType(const char* output) {
    // The type is the index in this list (0 AnsweringMachine ... 2 CB-DRC ... 12 Voice)
    static const char* const kNames[] = {
        "AnsweringMachine", "AudioLog",   "CB-DRC", "HP-SAFEHOUSE", "Megaphone", "Megaphone_Multi", "Narrator", "Other",
        "PA System",        "PlaySchool", "Radio",  "TubeSpkr",     "Voice"};
    for (i32 i = 0; i < i32(std::size(kNames)); i++)
        if (std::strcmp(output, kNames[i]) == 0) return i;

    return kSpeakerTypeCbDrc;
}
}  // namespace

i32 DialogManager::speakerBank(const char* output) const {
    // 0x10298620: m_dialogSpecificBank's m_ID for the speaker's type, −1 without one
    const i32 type = speakerType(output);
    for (const SpecificBank& bank : m_dialogSpecificBank)
        if (bank.type == type) return bank.id;

    return -1;
}

void DialogManager::linePlay(u32 line) {
    // 0x102988A0
    if (line == 0) return;  // (DAT_10397C98, the null key)
    TeXTs::DialogSDK* dialogSdk = g_TeXTs_DialogSDK_Interface;
    const SLibSound* voice = dialogSdk->lineVoiceGet(line);  // vt+0x5C
    if (!voice) return;
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    g_slib_ai->instanceStop(voice_);  // vt+0x68
    g_slib_ai->instanceStop(radioStatic_);
    radioState_ = 0;

    // A radio speaker (the line's LYN_Output, vt+0x50) outside a cinematic: the radio's click (item 1 of
    // the speaker's bank of SND_PrepperVoice_Radio's kit, 0x1003A4C0), the voice paused until it's over
    const char* output = dialogSdk->lineOutputGet(line);
    if (!cine_ && output) {
        radioBank_ = speakerBank(output);
        OBJ* radio = radio_ ? aiFunctions.SCR_ObjRefResolve(radio_) : nullptr;
        if (radioBank_ >= 0 && radio) {
            radioClick_ = soundKitItemPlay(aiFunctions.OBJ_MDFGet(radio, kSoundKitClass, 0), u32(radioBank_),
                                           kRadioClickItem, nullptr, true);
            if (radioClick_ != 0) radioState_ = kRadioClickPlays;
        }
    }

    // The voice (slib::ai vt+0x64; the flags 3 and the line's bit 7, which slib::ai doesn't read)
    voice_ = g_slib_ai->play(voice, kVoiceFlags | (line & kLineVoiceFlagBit), nullptr);
    if (radioState_ == kRadioClickPlays) g_slib_ai->instancePause(voice_);  // vt+0x6C

    // At the speaker (its object's vt+0x18; vt+0x9C), which is then let go
    if (OBJ* speaker = speaker_ ? aiFunctions.SCR_ObjRefResolve(speaker_) : nullptr) {
        const Gear::Vec3 position = speaker->posGet();
        g_slib_ai->instancePosSet(voice_, &position);
        speaker_ = nullptr;
    }

    const char* text = dialogSdk->lineTextGet(line);  // vt+0x4C
    const f32 duration = g_slib_ai->soundDurationGet(voice);  // vt+0x34
    const Universe* universe = Universe::instance();

    if (universe && !universe->subtitlesOff()) subtitleAdd(text, duration);  // 0x10298D60 unless +0x10D5
    voiceLeft_ = duration;  // +0x100
}

void DialogManager::radioEnd() {
    // 0x10298BF0: with the radio and a bank, the static stopped and the bank's item 2 played (snk::Interface
    // vt+0x10, slib::ai vt+0xEC, vt+0x64 with the kit as the owner)
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    OBJ* radio = radio_ ? aiFunctions.SCR_ObjRefResolve(radio_) : nullptr;
    if (!radio || radioBank_ < 0) return;
    MDF* kit = aiFunctions.OBJ_MDFGet(radio, kSoundKitClass, 0);
    g_slib_ai->instanceStop(radioStatic_);
    if (!kit) return;
    if (const SLibSound* end = g_slib_ai->bankItemGet(g_snk_Interface->kitBankGet(kit, u32(radioBank_)), kRadioEndItem))
        g_slib_ai->play(end, kVoiceFlags, kit);
}

// rabbids::DialogManager's subtitles (docs/gameplay/flow/dialogues.md 4): each line's shown on the HUD
// at once and kept with its time; the HUD's hidden when the last one's time is over.
namespace {
// 0x102DBCF0(0) and the manager's +0x10C8: player 0's slot is active and holds its player. That is the slot
// the game flow makes before the new game's loading cinematic (0x1019CDE0, the menu's ready state 0x101AC6C0:
// 0x102DC630 sets the active byte and 0x102D92C0 makes the 0x468-byte player at once), long before its actor
// is spawned, so the intro film's voice reaches the HUD (0x10298D60). `slot(0)` would need the actor.
bool player0() {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager && playerManager->player(0);
}

void subtitleLog(i32 kind, const char* text) {
    FlowEvent event;  // (tools)
    event.kind = FlowEvent::kDialog;
    event.a = kind;
    if (text) std::snprintf(event.text, sizeof(event.text), "%s", text);
    flowLogAdd(event);
}
}  // namespace

void DialogManager::subtitleAdd(const char* text, f32 duration) {
    // 0x10298D60
    if (m_Subtitles_Display && player0()) {
        hudSubtitle(true, text, duration);  // 0x1012ED30(1, ...)
        subtitleLog(kDialogSubtitleShown, text);
    }

    const f32 time =
        m_Subtitles_Max_Duration <= duration ? m_Long_Subtitles_Overtime + duration : m_Subtitles_Overtime * duration;
    subtitles_.push_front({text, time});  // 0x10299750
}

void DialogManager::subtitlesExpire() {
    // 0x10298E10: from the front, each one whose time is over erased (0x10299480), the HUD's subtitle
    // hidden when none is left
    for (auto it = subtitles_.begin(); it != subtitles_.end();) {
        if (0.0f < it->time) {
            ++it;
            continue;
        }

        it = subtitles_.erase(it);
        if (subtitles_.empty() && player0()) {
            hudSubtitle(false, "", 0.0f);
            subtitleLog(kDialogSubtitleHidden, nullptr);
        }
    }
}

void DialogManager::subtitlesCount(f32 dt) {
    // 0x10299000
    for (Subtitle& subtitle : subtitles_) subtitle.time = subtitle.time < 0.0f ? 0.0f : subtitle.time - dt;
}

void DialogManager::cineUpdate(f32 dt) {
    // 0x10298370 (MTH_FloatMin)
    if (!cine_) return;
    if (std::min(cineTimer2_, cineTimer_) <= 0.0f) {
        cineEnd();
        return;
    }

    cineTimer_ = cineTimer_ - std::min(cineTimer_, dt);
}

void DialogManager::cineEnd() {
    // 0x10298CC0
    subtitles_.clear();  // 0x10299270
    if (player0()) hudSubtitle(false, "", 0.0f);
    g_slib_ai->instanceStop(voice_);
    cineTimer_ = cineTimer2_ = -1.0f;
    cine_ = false;
}

Dialog::Dialog(const reflx::View& values) {
    // 0x1017AE70 and the reflected fields (0x1017AF00)
    Tuning tuning(values, kClassName);
    m_RandomSpeech = tuning.readBool("m_RandomSpeech");
    m_RandomSpeech_Delay = tuning.readFloat("m_RandomSpeech_Delay");
    m_RandomSpeech_TxtRank = tuning.readInt("m_RandomSpeech_TxtRank");
    m_RandomSpeech_TxdRank = tuning.readInt("m_RandomSpeech_TxdRank");
}

void Dialog::reset() {
    // 0x1017ACD0
    timer_ = m_RandomSpeech_Delay;
    entries_.clear();
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    TeXTs::DialogSDK* dialogSdk = g_TeXTs_DialogSDK_Interface;
    u32 genderFile = 0;  // (local_c: the last TXT modifier's)
    i32 rank = 0;

    for (i64 i = 0, n = aiFunctions.OBJ_MdfCountGet(object); i < n; i++) {
        MDF* modifier = aiFunctions.OBJ_MdfByRankGet(object, i);
        if (!modifier || aiFunctions.MDF_GetType(modifier) != kTextModifierClass) continue;
        const u32 fileCount = dialogSdk->fileCountGet(modifier);  // vt+0x24
        PlayerManager* playerManager = PlayerManager::instance();
        if (const Player* player = playerManager ? playerManager->slot(0) : nullptr; player && fileCount)
            genderFile = u32(player->characterWoman()) % fileCount;
        Entry entry;
        entry.txt = modifier;
        entry.rank = rank++;
        entries_.push_back(entry);  // 0x1017AC50
    }

    for (Entry& entry : entries_) dialogSdk->fileGet(entry.txt, i32(genderFile), &entry.cursor);  // vt+0x20
}

void Dialog::update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x1017A7C0)
    if (!m_RandomSpeech) return;
    if (timer_ <= 0.0f) {
        timer_ = m_RandomSpeech_Delay;
        play(m_RandomSpeech_TxtRank, true, m_RandomSpeech_TxdRank, -1, 0);
        return;
    }

    timer_ = timer_ - dt;
}

void Dialog::play(i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x1017A940: the first entry of that rank, when it's enabled ([I] without the manager, nothing:
    // the DLL calls through its null global)
    for (Entry& entry : entries_) {
        if (entry.rank != rank) continue;
        if (entry.enabled)
            if (DialogManager* manager = DialogManager::instance())
                manager->play(entry.txt, &entry.cursor, random, txdRank, sub, priority);

        return;
    }
}

namespace {
i32 dialogPlay(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_Dialog_Play (0x1017A6C0 -> 0x1017A800) {m_Rank, m_UseRandom, m_TxdRank, m_TxdSubRank, m_Speaker,
    // m_priority}: during the held missions (DialogManager::heldMissionsActive), refused while the flow
    // holds the dialogues or a voice plays (0x10298800); the speaker given to the manager (+0xE8, none
    // without one), then the line (0x1017A940); 0
    auto* dialog = dynamic_cast<Dialog*>(instance);
    if (!dialog) return 0;
    DialogManager* manager = DialogManager::instance();
    if (DialogManager::heldMissionsActive()) {
        if (DialogManager::flowHoldsDialogues()) return 0;
        if (manager && manager->voicePlaying()) return 0;
    }

    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    if (manager) manager->speakerSet(paramObject(*values, "m_Speaker"));
    dialog->play(values->i32Field("m_Rank").value_or(0), values->boolField("m_UseRandom").value_or(false),
                 values->i32Field("m_TxdRank").value_or(0), values->i32Field("m_TxdSubRank").value_or(-1),
                 values->i32Field("m_priority").value_or(0));

    return 0;
}

reflx::Method dialogMethods[] = {
    {"Exec_Dialog_Play", 0, 0, &dialogPlay},
};
}  // namespace

void Dialog::methodsRegister() { Rabbids::methodsRegister(kClassName, dialogMethods); }

StringStruct::StringStruct(const reflx::View& values, const char* name) {
    // A struct field (or a one-element array of it, as the obstacle's texts are stored)
    reflx::View structValues = values.structField(name);
    if (!structValues.valid() && values.arraySize(name) > 0) structValues = values.element(name, 0);
    Tuning tuning(structValues, name);
    owner = tuning.readKey("m_String_TxtOwner");
    txtRank = tuning.readInt("m_String_TxtRank");
    txdRank = tuning.readInt("m_String_TxdRank");
    subRank = tuning.readInt("m_String_TxdSubRank");
}

std::string StringStruct::text() const {
    // 0x10010D10
    if (!owner) return {};
    return textOf(g_ai_EngineInterface->objectGet(owner), txtRank, txdRank, subRank);
}

std::string StringStruct::textOf(OBJ* ownerObject, i32 txtRank, i32 txdRank, i32 subRank) {
    // 0x10010D10
    if (!ownerObject) return {};
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(ownerObject, kTextModifierClass, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return {};
    if (txdRank == -1) return "MISSING OASIS ID";
    const char* line = g_TeXTs_DialogSDK_Interface->lineGet(txt, txtRank, txdRank, subRank);

    return line ? line : "";
}

u32 StringStruct::user0() const {
    // 0x10010C50: vt+0x20, then vt+0x30 (vt+0x2C with a sub-entry) when the rank isn't −1, then
    // vt+0x3C. [I] With a rank of −1 the exe asks vt+0x3C of the file's iterator as vt+0x20 left
    // it; taken as no entry
    if (!owner) return 0;
    OBJ* ownerObject = g_ai_EngineInterface->objectGet(owner);
    if (!ownerObject) return 0;
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(ownerObject, kTextModifierClass, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return 0;
    if (txdRank == -1) return kNoEntry;

    return g_TeXTs_DialogSDK_Interface->entryUser0Get(txt, txtRank, txdRank, subRank);
}

}  // namespace Rabbids
