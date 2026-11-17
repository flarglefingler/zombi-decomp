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

// DialogManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   dialog_manager.cpp             (no class of its own)
//   dialog_manager_line.cpp        (no class of its own)
//   dialog_manager_subtitles.cpp   (no class of its own)
//   Dialog.cpp                     (no class of its own)
//   StringStruct.cpp               (no class of its own)

namespace Rabbids {

namespace {
DialogManager* g_instance = nullptr;  // DAT_1038EAFC

constexpr u32 kRadioObject = 0xC2D02887;  // SND_PrepperVoice_Radio.obj (_kit_NPC)
}  // namespace

DialogManager* DialogManager::instance() { return g_instance; }

DialogManager::DialogManager(const reflx::View& values) {
    // 0x10297EC0 and the reflected fields (0x10299A40)
    g_instance = this;
    Tuning t(values, kClassName);
    m_Subtitles_Display = t.b("m_Subtitles_Display");
    m_Subtitles_Overtime = t.f("m_Subtitles_Overtime");
    m_Subtitles_Max_Duration = t.f("m_Subtitles_Max_Duration");
    m_Long_Subtitles_Overtime = t.f("m_Long_Subtitles_Overtime");
    for (size_t i = 0, n = values.arraySize("m_dialogSpecificBank"); i < n; i++) {
        const reflx::View b = values.element("m_dialogSpecificBank", i);
        m_dialogSpecificBank.push_back({b.i32Field("m_type").value_or(0), b.i32Field("m_ID").value_or(0)});
    }
}

DialogManager::~DialogManager() {
    if (g_instance == this) g_instance = nullptr;
}

void DialogManager::reset() {
    // 0x102997E0
    subtitles_.clear();  // 0x10299270 on +0x60 (and the lines' list +0x74 emptied)
    cineTimer_ = cineTimer2_ = -1.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The radio's object (ai::EngineInterface vt+0x18), its handle (+0x104) and the sound helper on it
    OBJ* radio = g_ai_EngineInterface->objectGet(kRadioObject);
    radio_ = radio ? ai.OBJ_ObjRefGet(radio) : nullptr;
    if (OBJ* r = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr) radioSounds_.init(r);  // 0x10039B30 on +0x88
    cineFlagCC_ = false;
    m_TextOwner = nullptr;
    line_ = 0xFFFFFFFFu;
    priority_ = 0;
    voiceLeft_ = 0;  // (+0xFC and +0x100)
    radioState_ = 0;
    radioClick_ = 0;
    skipRank_ = -1;
}

bool DialogManager::heldMissionsActive() {
    MissionManager* mm = MissionManager::instance();
    if (!mm) return false;
    auto active = [mm](u32 index) {
        const s_mission* m = mm->missionAt(index);
        return m && mm->missionActive(m->enumID);
    };

    return active(0x13) || active(0x12);
}

bool DialogManager::flowHoldsDialogues() {
    Universe* u = Universe::instance();
    if (!u) return false;
    const GameFlow& gf = u->gameFlow();
    return (gf.flags() & 0x200) != 0 || gf.firePlayers() == 0x240;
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
    // 0x102992D0: nothing while the game flow's flag 0x10 is up
    Universe* u = Universe::instance();
    if (u && (u->gameFlow().flags() & 0x10)) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SND_InstanceIsPlaying(voice_) == 0) {
        if (line_ != 0xFFFFFFFFu) {
            FlowEvent e;
            e.kind = FlowEvent::kDialog;
            e.a = 0;
            e.c = i32(line_);
            flowLogAdd(e);
        }

        line_ = 0xFFFFFFFFu;
        priority_ = 0;
    }

    cineUpdate(dt);  // 0x10298370

    // More than three subtitles kept: the oldest dropped (+0x70)
    if (subtitles_.size() > 3) subtitles_.pop_back();
    subtitlesExpire();   // 0x10298E10
    subtitlesCount(dt);  // 0x10299000
    OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
    switch (radioState_) {
        case 1:
            // The click over: the voice resumed (slib::ai vt+0x70) and the static (item 3) started
            if (ai.SND_InstanceIsPlaying(radioClick_) != 0) return;
            radioState_ = 2;
            radioClick_ = 0;
            g_slib_ai->instanceResume(voice_);
            if (radioBank_ >= 0 && radio)
                radioStatic_ =
                    soundKitItemPlay(ai.OBJ_MDFGet(radio, 0x16, 0), u32(radioBank_), 3, nullptr, true);  // 0x1003A4C0

            return;
        case 2:
            // The voice's time over (+0x100): the helper's tracked sound stopped (0x1003A4B0)
            if (voiceLeft_ <= 0.0f) {
                radioSounds_.trackedStop();
                radioState_ = 3;
                return;
            }

            voiceLeft_ = voiceLeft_ - dt;
            return;
        case 3:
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
    TeXTs::DialogSDK* sdk = g_TeXTs_DialogSDK_Interface;
    if (skipRank_ != -1 && skipRank_ == txdRank) {
        skipRank_ = -1;
        FlowEvent e;  // (tools)
        e.kind = FlowEvent::kDialog;
        e.a = 6;  // skipped once: the rank was the one to skip (+0xEC)
        e.c = txdRank;
        flowLogAdd(e);

        return;
    }

    if (!(priority_ < priority || priority == 0)) {
        FlowEvent e;
        e.kind = FlowEvent::kDialog;
        e.a = 2;  // refused: a line of a higher priority plays
        e.b = priority;
        e.c = txdRank;
        flowLogAdd(e);

        return;
    }

    if (!random) {
        if (txdRank != -1) sdk->entrySelect(cursor, txdRank, sub);  // vt+0x30 for sub −1, else vt+0x2C
    } else {
        // DAT_1035C010's step modulo |the file's count| ([I] a count of 0 divides by zero in the DLL:
        // none in the data; the first entry here)
        const i32 count = i32(cursor->count);
        const i32 r = count ? i32(g_zd_Random.step()) % std::abs(count) : 0;
        sdk->entrySelect(cursor, r, sub);
    }

    u32 lines[4] = {};
    const u32 n = sdk->entryLinesGet(cursor, lines);  // vt+0x34 into +0x74
    if (n == 0) return;

    // (the loop's counter never moves: the line taken is the last of the entry's)
    const u32 line = lines[n - 1];
    linePlay(line);  // 0x102988A0
    line_ = line;
    priority_ = priority;
    FlowEvent e;  // (tools)
    e.kind = FlowEvent::kDialog;
    e.a = 1;
    e.b = priority;
    e.c = i32(line);
    if (const char* t = sdk->lineTextGet(line)) std::snprintf(e.text, sizeof(e.text), "%s", t);
    flowLogAdd(e);
    // (the lines' list emptied)
}

void DialogManager::scriptPlay(OBJ* owner, OBJ* speaker, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298490's body
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    m_TextOwner = owner ? ai.OBJ_ObjRefGet(owner) : nullptr;  // (0x1002F9A0 on +0xD0)
    if (speaker) speakerSet(speaker);
    MDF* txt = owner ? ai.OBJ_MDFGet(owner, 8, 0) : nullptr;
    if (!txt) return;
    TeXTs::TextCursor cursor;
    g_TeXTs_DialogSDK_Interface->fileGet(txt, rank, &cursor);  // vt+0x20
    play(txt, &cursor, random, txdRank, sub, priority);
}

void DialogManager::ownerPlay(OBJ* owner, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298830
    if (!owner) return;
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(owner, 8, 0);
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
i32 playDialog(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_PlayDialog (0x10297E90 -> 0x10298490) {m_TextOwner, m_Random, m_Rank, m_TxdRank, m_TxdSubRank,
    // m_Speaker, m_priority}: the text owner kept (+0xD0), the speaker when it resolves (+0xE8), the
    // owner's TXT modifier's file m_Rank (TeXTs vt+0x20) and its line played; 0. The SCR stock holds
    // m_Rank at +0, m_Random at +4 (not 0), m_TxdRank at +8, m_TxdSubRank at +0xC, m_priority at
    // +0x10, the text owner at +0x28 and the speaker at +0x2C (0x102984BD..0x102984EF)
    auto* m = dynamic_cast<DialogManager*>(instance);
    if (const auto stock = methodStock(p); !stock.empty()) {
        if (m)
            m->scriptPlay(stockObject(stock, 0x28), stockObject(stock, 0x2c), i32(stockWord(stock, 0)),
                          stockWord(stock, 4) != 0, i32(stockWord(stock, 8)), i32(stockWord(stock, 0xc)),
                          i32(stockWord(stock, 0x10)));

        return 0;
    }

    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;
    m->scriptPlay(paramObject(*v, "m_TextOwner"), paramObject(*v, "m_Speaker"), v->i32Field("m_Rank").value_or(0),
                  v->boolField("m_Random").value_or(false), v->i32Field("m_TxdRank").value_or(0),
                  v->i32Field("m_TxdSubRank").value_or(-1), v->i32Field("m_priority").value_or(0));

    return 0;
}

i32 playCineDialog(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x10297E60 -> 0x10298420 reads only the 0x8C-byte cue stock. A
    // reflected ai::Trigger view does not start a line on this path.
    const auto stock = methodStock(p);
    auto* manager = dynamic_cast<DialogManager*>(instance);
    if (manager && !stock.empty()) manager->cineLinePlay(stockWord(stock, 0), stockFloat(stock, 0x14));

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
    static const char* const kNames[] = {
        "AnsweringMachine", "AudioLog",   "CB-DRC", "HP-SAFEHOUSE", "Megaphone", "Megaphone_Multi", "Narrator", "Other",
        "PA System",        "PlaySchool", "Radio",  "TubeSpkr",     "Voice"};
    for (i32 i = 0; i < i32(std::size(kNames)); i++)
        if (std::strcmp(output, kNames[i]) == 0) return i;

    return 2;
}
}  // namespace

i32 DialogManager::speakerBank(const char* output) const {
    // 0x10298620: m_dialogSpecificBank's m_ID for the speaker's type, −1 without one
    const i32 type = speakerType(output);
    for (const SpecificBank& b : m_dialogSpecificBank)
        if (b.type == type) return b.id;

    return -1;
}

void DialogManager::linePlay(u32 line) {
    // 0x102988A0
    if (line == 0) return;  // (DAT_10397C98, the null key)
    TeXTs::DialogSDK* sdk = g_TeXTs_DialogSDK_Interface;
    const SLibSound* voice = sdk->lineVoiceGet(line);  // vt+0x5C
    if (!voice) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    g_slib_ai->instanceStop(voice_);  // vt+0x68
    g_slib_ai->instanceStop(radioStatic_);
    radioState_ = 0;

    // A radio speaker (the line's LYN_Output, vt+0x50) outside a cinematic: the radio's click (item 1 of
    // the speaker's bank of SND_PrepperVoice_Radio's kit, 0x1003A4C0), the voice paused until it's over
    const char* output = sdk->lineOutputGet(line);
    if (!cine_ && output) {
        radioBank_ = speakerBank(output);
        OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
        if (radioBank_ >= 0 && radio) {
            radioClick_ = soundKitItemPlay(ai.OBJ_MDFGet(radio, 0x16, 0), u32(radioBank_), 1, nullptr, true);
            if (radioClick_ != 0) radioState_ = 1;
        }
    }

    // The voice (slib::ai vt+0x64; the flags 3 and the line's bit 7, which slib::ai doesn't read)
    voice_ = g_slib_ai->play(voice, 3u | (line & 0x80u), nullptr);
    if (radioState_ == 1) g_slib_ai->instancePause(voice_);  // vt+0x6C

    // At the speaker (its object's vt+0x18; vt+0x9C), which is then let go
    if (OBJ* speaker = speaker_ ? ai.SCR_ObjRefResolve(speaker_) : nullptr) {
        const Gear::Vec3 p = speaker->posGet();
        g_slib_ai->instancePosSet(voice_, &p);
        speaker_ = nullptr;
    }

    const char* text = sdk->lineTextGet(line);  // vt+0x4C
    const f32 duration = g_slib_ai->soundDurationGet(voice);  // vt+0x34
    const Universe* u = Universe::instance();

    if (u && !u->subtitlesOff()) subtitleAdd(text, duration);  // 0x10298D60 unless +0x10D5
    voiceLeft_ = duration;  // +0x100
}

void DialogManager::radioEnd() {
    // 0x10298BF0: with the radio and a bank, the static stopped and the bank's item 2 played (snk::Interface
    // vt+0x10, slib::ai vt+0xEC, vt+0x64 with the kit as the owner)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
    if (!radio || radioBank_ < 0) return;
    MDF* kit = ai.OBJ_MDFGet(radio, 0x16, 0);
    g_slib_ai->instanceStop(radioStatic_);
    if (!kit) return;
    if (const SLibSound* end = g_slib_ai->bankItemGet(g_snk_Interface->kitBankGet(kit, u32(radioBank_)), 2))
        g_slib_ai->play(end, 3, kit);
}

// rabbids::DialogManager's subtitles (docs/gameplay/flow/dialogues.md 4): each line's shown on the HUD
// at once and kept with its time; the HUD's hidden when the last one's time is over.
namespace {
// 0x102DBCF0(0) and the manager's +0x10C8: player 0
bool player0() {
    PlayerManager* pm = PlayerManager::instance();
    return pm && pm->slot(0);
}

void subtitleLog(i32 a, const char* text) {
    FlowEvent e;  // (tools)
    e.kind = FlowEvent::kDialog;
    e.a = a;
    if (text) std::snprintf(e.text, sizeof(e.text), "%s", text);
    flowLogAdd(e);
}
}  // namespace

void DialogManager::subtitleAdd(const char* text, f32 duration) {
    // 0x10298D60
    if (m_Subtitles_Display && player0()) {
        hudSubtitle(true, text, duration);  // 0x1012ED30(1, ...)
        subtitleLog(3, text);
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
            subtitleLog(4, nullptr);
        }
    }
}

void DialogManager::subtitlesCount(f32 dt) {
    // 0x10299000
    for (Subtitle& s : subtitles_) s.time = s.time < 0.0f ? 0.0f : s.time - dt;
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
    Tuning t(values, kClassName);
    m_RandomSpeech = t.b("m_RandomSpeech");
    m_RandomSpeech_Delay = t.f("m_RandomSpeech_Delay");
    m_RandomSpeech_TxtRank = t.i("m_RandomSpeech_TxtRank");
    m_RandomSpeech_TxdRank = t.i("m_RandomSpeech_TxdRank");
}

void Dialog::reset() {
    // 0x1017ACD0
    timer_ = m_RandomSpeech_Delay;
    entries_.clear();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    TeXTs::DialogSDK* sdk = g_TeXTs_DialogSDK_Interface;
    u32 file = 0;  // (local_c: the last TXT modifier's)
    i32 rank = 0;

    for (i64 i = 0, n = ai.OBJ_MdfCountGet(object); i < n; i++) {
        MDF* m = ai.OBJ_MdfByRankGet(object, i);
        if (!m || ai.MDF_GetType(m) != 8) continue;
        const u32 count = sdk->fileCountGet(m);  // vt+0x24
        PlayerManager* pm = PlayerManager::instance();
        if (const Player* p = pm ? pm->slot(0) : nullptr; p && count) file = u32(p->characterWoman()) % count;
        Entry e;
        e.txt = m;
        e.rank = rank++;
        entries_.push_back(e);  // 0x1017AC50
    }

    for (Entry& e : entries_) sdk->fileGet(e.txt, i32(file), &e.cursor);  // vt+0x20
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
    for (Entry& e : entries_) {
        if (e.rank != rank) continue;
        if (e.enabled)
            if (DialogManager* m = DialogManager::instance()) m->play(e.txt, &e.cursor, random, txdRank, sub, priority);
        return;
    }
}

namespace {
i32 dialogPlay(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_Dialog_Play (0x1017A6C0 -> 0x1017A800) {m_Rank, m_UseRandom, m_TxdRank, m_TxdSubRank, m_Speaker,
    // m_priority}: during the held missions (DialogManager::heldMissionsActive), refused while the flow
    // holds the dialogues or a voice plays (0x10298800); the speaker given to the manager (+0xE8, none
    // without one), then the line (0x1017A940); 0
    auto* d = dynamic_cast<Dialog*>(instance);
    if (!d) return 0;
    DialogManager* m = DialogManager::instance();
    if (DialogManager::heldMissionsActive()) {
        if (DialogManager::flowHoldsDialogues()) return 0;
        if (m && m->voicePlaying()) return 0;
    }

    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    if (m) m->speakerSet(paramObject(*v, "m_Speaker"));
    d->play(v->i32Field("m_Rank").value_or(0), v->boolField("m_UseRandom").value_or(false),
            v->i32Field("m_TxdRank").value_or(0), v->i32Field("m_TxdSubRank").value_or(-1),
            v->i32Field("m_priority").value_or(0));

    return 0;
}

reflx::Method dialogMethods[] = {
    {"Exec_Dialog_Play", 0, 0, &dialogPlay},
};
}  // namespace

void Dialog::methodsRegister() { Rabbids::methodsRegister(kClassName, dialogMethods); }

StringStruct::StringStruct(const reflx::View& values, const char* name) {
    // A struct field (or a one-element array of it, as the obstacle's texts are stored)
    reflx::View v = values.structField(name);
    if (!v.valid() && values.arraySize(name) > 0) v = values.element(name, 0);
    Tuning t(v, name);
    owner = t.key("m_String_TxtOwner");
    txtRank = t.i("m_String_TxtRank");
    txdRank = t.i("m_String_TxdRank");
    subRank = t.i("m_String_TxdSubRank");
}

std::string StringStruct::text() const {
    // 0x10010D10
    if (!owner) return {};
    return textOf(g_ai_EngineInterface->objectGet(owner), txtRank, txdRank, subRank);
}

std::string StringStruct::textOf(OBJ* o, i32 txtRank, i32 txdRank, i32 subRank) {
    // 0x10010D10
    if (!o) return {};
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(o, 8, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return {};
    if (txdRank == -1) return "MISSING OASIS ID";
    const char* s = g_TeXTs_DialogSDK_Interface->lineGet(txt, txtRank, txdRank, subRank);

    return s ? s : "";
}

u32 StringStruct::user0() const {
    // 0x10010C50: vt+0x20, then vt+0x30 (vt+0x2C with a sub-entry) when the rank isn't −1, then
    // vt+0x3C. [I] With a rank of −1 the exe asks vt+0x3C of the file's iterator as vt+0x20 left
    // it; taken as no entry
    if (!owner) return 0;
    OBJ* o = g_ai_EngineInterface->objectGet(owner);
    if (!o) return 0;
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(o, 8, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return 0;
    if (txdRank == -1) return 0xFFFFFFFFu;

    return g_TeXTs_DialogSDK_Interface->entryUser0Get(txt, txtRank, txdRank, subRank);
}

}  // namespace Rabbids
