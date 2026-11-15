// sharedLib::TriggerExec's dialogue exec: a line's voice played straight through slib::ai, beside
// the dialogue manager's own voice (docs/gameplay/flow/dialogues.md 3, Exec_DialDirectPlay).

#include <cstdio>

#include "rabbids/flow/flow_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib::exec {

i32 dialDirectPlay(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001B550 -> 0x1001F5D0. The trigger's parameters (class 0xBB722C47, copied by 0x10019AA0:
    // TXDOwner at +0, TXDRank at +8); without them the owner stays null (0x1001C590's defaults)
    // and nothing plays. Always 1.
    const reflx::View* v = rabbids::methodParams(p);
    zd_OBJ* owner = v ? rabbids::paramObject(*v, "TXDOwner") : nullptr;
    const i32 txdRank = v ? v->i32Field("TXDRank").value_or(0) : 0;

    TeXTs::DialogSDK* sdk = rabbids::g_TeXTs_DialogSDK_Interface;
    if (!sdk) return 1;

    // The owner's TXT modifier (component class 8)
    zd_MDF* txt = owner ? rabbids::g_AIFunctionTable->OBJ_MDFGet(owner, 8, 0) : nullptr;
    if (!txt) return 1;

    // Its first text file (vt+0x20, file 0), the entry of that rank (vt+0x30) and its lines (vt+0x34)
    TeXTs::zd_TextCursor cursor;
    sdk->zd_FileGet(txt, 0, &cursor);
    sdk->zd_EntrySelect(&cursor, txdRank, -1);
    u32 lines[4] = {};
    const u32 count = sdk->zd_EntryLinesGet(&cursor, lines);
    if (count == 0) return 1;

    // The first line's voice (vt+0x5C), played with the flags 3 and neither owner nor position
    // (slib::ai vt+0x64). The dialogue manager isn't told: its voice isn't stopped, the instance
    // isn't kept, Test_IsDialogFinished doesn't see it, and there's no subtitle, radio click or
    // speaker. [I] The DLL's flags word is the stock's address with bits 2..6 cleared and bits 0
    // and 1 set (0x1001F693); only the 3 is passed, the engine's play not mirroring the flags
    // (docs/deviations.md T85 (9)).
    const u32 line = lines[0];
    const zd_SLIB_Sound* voice = sdk->zd_LineVoiceGet(line);
    rabbids::g_slib_ai->zd_Play(voice, 3u, nullptr);

    zd_FlowEvent e;  // (tools)
    e.kind = zd_FlowEvent::kDialog;
    e.a = 5;
    e.c = i32(line);
    if (const char* text = sdk->zd_LineTextGet(line)) std::snprintf(e.text, sizeof(e.text), "%s", text);
    rabbids::zd_FlowLogAdd(e);

    return 1;
}

}  // namespace sharedLib::exec
