#include "Rabbids/UserInterface/Dialogue/dialog.h"

#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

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

reflx::Method g_methods[] = {
    {"Exec_Dialog_Play", 0, 0, &dialogPlay},
};
}  // namespace

void Dialog::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
