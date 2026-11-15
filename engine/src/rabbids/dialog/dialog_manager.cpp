#include "rabbids/dialog/dialog_manager.h"

#include <cstdio>
#include <cstdlib>

#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/random.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
DialogManager* g_instance = nullptr;  // DAT_1038EAFC

constexpr u32 kRadioObject = 0xC2D02887;  // SND_PrepperVoice_Radio.obj (_kit_NPC)
}  // namespace

DialogManager* DialogManager::instance() { return g_instance; }

DialogManager::DialogManager(const reflx::View& values) {
    // 0x10297EC0 and the reflected fields (0x10299A40)
    g_instance = this;
    Tuning t(values, kClassName);
    subtitlesDisplay_ = t.b("m_Subtitles_Display");
    subtitlesOvertime_ = t.f("m_Subtitles_Overtime");
    subtitlesMaxDuration_ = t.f("m_Subtitles_Max_Duration");
    longSubtitlesOvertime_ = t.f("m_Long_Subtitles_Overtime");
    for (size_t i = 0, n = values.arraySize("m_dialogSpecificBank"); i < n; i++) {
        const reflx::View b = values.element("m_dialogSpecificBank", i);
        specificBanks_.push_back({b.i32Field("m_type").value_or(0), b.i32Field("m_ID").value_or(0)});
    }
}

DialogManager::~DialogManager() {
    if (g_instance == this) g_instance = nullptr;
}

void DialogManager::zd_Reset() {
    // 0x102997E0
    subtitles_.clear();  // 0x10299270 on +0x60 (and the lines' list +0x74 emptied)
    cineTimer_ = cineTimer2_ = -1.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The radio's object (ai::EngineInterface vt+0x18), its handle (+0x104) and the sound helper on it
    zd_OBJ* radio = g_ai_EngineInterface->zd_ObjectGet(kRadioObject);
    radio_ = radio ? ai.OBJ_ObjRefGet(radio) : nullptr;
    if (zd_OBJ* r = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr) radioSounds_.init(r);  // 0x10039B30 on +0x88
    cineFlagCC_ = false;
    textOwner_ = nullptr;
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
    const zd_GameFlow& gf = u->gameFlow();
    return (gf.flags() & 0x200) != 0 || gf.firePlayers() == 0x240;
}

bool DialogManager::voicePlaying() const {
    // 0x10298800
    return g_AIFunctionTable->SND_InstanceIsPlaying(voice_) != 0;
}

void DialogManager::speakerSet(zd_OBJ* speaker) {
    // 0x1000B810 on +0xE8
    speaker_ = speaker ? g_AIFunctionTable->OBJ_ObjRefGet(speaker) : nullptr;
}

void DialogManager::zd_Update(f32 dt) {
    // 0x102992D0: nothing while the game flow's flag 0x10 is up
    Universe* u = Universe::instance();
    if (u && (u->gameFlow().flags() & 0x10)) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SND_InstanceIsPlaying(voice_) == 0) {
        if (line_ != 0xFFFFFFFFu) {
            zd_FlowEvent e;
            e.kind = zd_FlowEvent::kDialog;
            e.a = 0;
            e.c = i32(line_);
            zd_FlowLogAdd(e);
        }

        line_ = 0xFFFFFFFFu;
        priority_ = 0;
    }

    cineUpdate(dt);  // 0x10298370

    // More than three subtitles kept: the oldest dropped (+0x70)
    if (subtitles_.size() > 3) subtitles_.pop_back();
    subtitlesExpire();   // 0x10298E10
    subtitlesCount(dt);  // 0x10299000
    zd_OBJ* radio = radio_ ? ai.SCR_ObjRefResolve(radio_) : nullptr;
    switch (radioState_) {
        case 1:
            // The click over: the voice resumed (slib::ai vt+0x70) and the static (item 3) started
            if (ai.SND_InstanceIsPlaying(radioClick_) != 0) return;
            radioState_ = 2;
            radioClick_ = 0;
            g_slib_ai->zd_InstanceResume(voice_);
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

void DialogManager::play(zd_MDF* txt, TeXTs::zd_TextCursor* cursor, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298AA0 (nothing without the TXT modifier) -> 0x10298AC0
    if (!txt) return;
    TeXTs::DialogSDK* sdk = g_TeXTs_DialogSDK_Interface;
    if (skipRank_ != -1 && skipRank_ == txdRank) {
        skipRank_ = -1;
        zd_FlowEvent e;  // (tools)
        e.kind = zd_FlowEvent::kDialog;
        e.a = 6;  // skipped once: the rank was the one to skip (+0xEC)
        e.c = txdRank;
        zd_FlowLogAdd(e);

        return;
    }

    if (!(priority_ < priority || priority == 0)) {
        zd_FlowEvent e;
        e.kind = zd_FlowEvent::kDialog;
        e.a = 2;  // refused: a line of a higher priority plays
        e.b = priority;
        e.c = txdRank;
        zd_FlowLogAdd(e);

        return;
    }

    if (!random) {
        if (txdRank != -1) sdk->zd_EntrySelect(cursor, txdRank, sub);  // vt+0x30 for sub −1, else vt+0x2C
    } else {
        // DAT_1035C010's step modulo |the file's count| ([I] a count of 0 divides by zero in the DLL:
        // none in the data; the first entry here)
        const i32 count = i32(cursor->count);
        const i32 r = count ? i32(g_zd_Random.step()) % std::abs(count) : 0;
        sdk->zd_EntrySelect(cursor, r, sub);
    }

    u32 lines[4] = {};
    const u32 n = sdk->zd_EntryLinesGet(cursor, lines);  // vt+0x34 into +0x74
    if (n == 0) return;

    // (the loop's counter never moves: the line taken is the last of the entry's)
    const u32 line = lines[n - 1];
    linePlay(line);  // 0x102988A0
    line_ = line;
    priority_ = priority;
    zd_FlowEvent e;  // (tools)
    e.kind = zd_FlowEvent::kDialog;
    e.a = 1;
    e.b = priority;
    e.c = i32(line);
    if (const char* t = sdk->zd_LineTextGet(line)) std::snprintf(e.text, sizeof(e.text), "%s", t);
    zd_FlowLogAdd(e);
    // (the lines' list emptied)
}

void DialogManager::scriptPlay(zd_OBJ* owner, zd_OBJ* speaker, i32 rank, bool random, i32 txdRank, i32 sub,
                               i32 priority) {
    // 0x10298490's body
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    textOwner_ = owner ? ai.OBJ_ObjRefGet(owner) : nullptr;  // (0x1002F9A0 on +0xD0)
    if (speaker) speakerSet(speaker);
    zd_MDF* txt = owner ? ai.OBJ_MDFGet(owner, 8, 0) : nullptr;
    if (!txt) return;
    TeXTs::zd_TextCursor cursor;
    g_TeXTs_DialogSDK_Interface->zd_FileGet(txt, rank, &cursor);  // vt+0x20
    play(txt, &cursor, random, txdRank, sub, priority);
}

void DialogManager::ownerPlay(zd_OBJ* owner, i32 rank, bool random, i32 txdRank, i32 sub, i32 priority) {
    // 0x10298830
    if (!owner) return;
    zd_MDF* txt = g_AIFunctionTable->OBJ_MDFGet(owner, 8, 0);
    if (!txt) return;
    TeXTs::zd_TextCursor cursor;
    g_TeXTs_DialogSDK_Interface->zd_FileGet(txt, rank, &cursor);  // vt+0x20
    play(txt, &cursor, random, txdRank, sub, priority);
}

void DialogManager::cineLinePlay(u32 lineKey, f32 cueDuration) {
    // 0x10298420: the A423B612 cue stock supplied by 0x841960.
    if (!cine_) cineEnd();
    cine_ = true;
    cineTimer_ = cueDuration;
    const zd_SLIB_Sound* voice = g_TeXTs_DialogSDK_Interface->zd_LineVoiceGet(lineKey);
    cineTimer2_ = g_slib_ai->zd_SoundDurationGet(voice);
    linePlay(lineKey);
}

namespace {
i32 playDialog(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

i32 playCineDialog(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // 0x10297E60 -> 0x10298420 reads only the 0x8C-byte cue stock. A
    // reflected ai::Trigger view does not start a line on this path.
    const auto stock = methodStock(p);
    auto* manager = dynamic_cast<DialogManager*>(instance);
    if (manager && !stock.empty()) manager->cineLinePlay(stockWord(stock, 0), stockFloat(stock, 0x14));

    return 0;
}

reflx::zd_Method g_methods[] = {
    {"Exec_PlayDialog", 0, 0, &playDialog},
    {"Exec_PlayCineDialog", 0, 0, &playCineDialog},
};
}  // namespace

void DialogManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
