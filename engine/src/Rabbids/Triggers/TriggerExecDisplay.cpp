#include <cstdio>
#include <bit>
#include <string>

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Triggers/TriggerExec.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Managers/GameManager.h"

// TriggerExecDisplay (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   trigger_exec_dialog.cpp           (no class of its own)
//   trigger_exec_display_text.cpp     (no class of its own)
//   trigger_exec_minimap.cpp          (no class of its own)
//   trigger_exec_scanner.cpp          (no class of its own)
//   trigger_exec_shortcuts.cpp        (no class of its own)

// sharedLib::TriggerExec's dialogue exec: a line's voice played straight through slib::ai, beside
// the dialogue manager's own voice (docs/gameplay/flow/dialogues.md 3, Exec_DialDirectPlay).
namespace sharedLib::exec {

i32 dialDirectPlay(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001B550 -> 0x1001F5D0. The trigger's parameters (class 0xBB722C47, copied by 0x10019AA0:
    // TXDOwner at +0, TXDRank at +8); without them the owner stays null (0x1001C590's defaults)
    // and nothing plays. Always 1.
    const reflx::View* v = Rabbids::methodParams(p);
    OBJ* owner = v ? Rabbids::paramObject(*v, "TXDOwner") : nullptr;
    const i32 txdRank = v ? v->i32Field("TXDRank").value_or(0) : 0;

    TeXTs::DialogSDK* sdk = Rabbids::g_TeXTs_DialogSDK_Interface;
    if (!sdk) return 1;

    // The owner's TXT modifier (component class 8)
    MDF* txt = owner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(owner, 8, 0) : nullptr;
    if (!txt) return 1;

    // Its first text file (vt+0x20, file 0), the entry of that rank (vt+0x30) and its lines (vt+0x34)
    TeXTs::TextCursor cursor;
    sdk->fileGet(txt, 0, &cursor);
    sdk->entrySelect(&cursor, txdRank, -1);
    u32 lines[4] = {};
    const u32 count = sdk->entryLinesGet(&cursor, lines);
    if (count == 0) return 1;

    // The first line's voice (vt+0x5C), played with the flags 3 and neither owner nor position
    // (slib::ai vt+0x64). The dialogue manager isn't told: its voice isn't stopped, the instance
    // isn't kept, Test_IsDialogFinished doesn't see it, and there's no subtitle, radio click or
    // speaker. [I] The DLL's flags word is the stock's address with bits 2..6 cleared and bits 0
    // and 1 set (0x1001F693); only the 3 is passed, the engine's play not mirroring the flags
    // (docs/deviations.md T85 (9)).
    const u32 line = lines[0];
    const SLibSound* voice = sdk->lineVoiceGet(line);
    Rabbids::g_slib_ai->play(voice, 3u, nullptr);

    FlowEvent e;  // (tools)
    e.kind = FlowEvent::kDialog;
    e.a = 5;
    e.c = i32(line);
    if (const char* text = sdk->lineTextGet(line)) std::snprintf(e.text, sizeof(e.text), "%s", text);
    Rabbids::flowLogAdd(e);

    return 1;
}

}  // namespace sharedLib::exec

// sharedLib::TriggerExec's Exec_DisplayText (0x1001B610 -> 0x1001F880): a script's text on the
// screen for a while (docs/gameplay/flow/scripts.md 2, Exec_DisplayText).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {
// The SCR stock (0x1001F880): the viewport at +0 and the time at +0x14; it carries no text
constexpr size_t kStockViewport = 0x00, kStockTime = 0x14;

// DisplayParams' m_StringToDisplay is UTF-16 in the file; the view hands it back as UTF-8
std::u16string wide(const std::string& utf8) {
    std::u16string out;
    for (size_t i = 0; i < utf8.size();) {
        const u8 c = u8(utf8[i]);
        u32 cp = c;
        size_t extra = 0;

        if (c >= 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else if (c >= 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if (c >= 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        }

        for (size_t k = 1; k <= extra && i + k < utf8.size(); ++k) cp = (cp << 6) | (u8(utf8[i + k]) & 0x3F);
        i += extra + 1;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(char16_t(0xD800 + (cp >> 10)));
            out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(char16_t(cp));
        }
    }

    return out;
}
}  // namespace

i32 displayText(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001B610 -> 0x1001F880, DisplayParams (0x42312DD8, 0xC bytes, registration 0x10025A30):
    // m_Display +0 (an integer: the viewport), m_StringToDisplay +4, m_timedisplay +8 (a float). The SCR
    // stock gives the viewport and the time and no text (an empty one); without parameters 0. The text
    // goes to the screen's middle (0.5, 0.5, 0) through STR_DisplayViewport_W for that many seconds,
    // whose number STR_InsText_W takes to put "/jxcyc//S2.0/" (centred both ways, scale 2) in front of
    // it. Always 1.
    i32 viewport = 0;
    u32 timeBits = 0;
    std::u16string text;

    if (const auto stock = methodStock(p); !stock.empty()) {
        viewport = i32(stockWord(stock, kStockViewport));
        timeBits = stockWord(stock, kStockTime);
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        viewport = v->i32Field("m_Display").value_or(0);
        text = wide(v->stringField("m_StringToDisplay").value_or(std::string{}));
        timeBits = std::bit_cast<u32>(v->f32Field("m_timedisplay").value_or(0.0f));
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 middle{0.5f, 0.5f, 0.0f};
    const i64 number = ai.STR_DisplayViewport_W(text.c_str(), &middle, i64(timeBits), i64(viewport));

    ai.STR_InsText_W(number, 0, u"/jxcyc//S2.0/");
    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the minimap: a floor plan's visibility and the minimap's
// (docs/gameplay/flow/scripts.md 2; docs/gameplay/minimap.md 6).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 miniMapNavGeoGhostVisibleSet(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021140 (sharedLib::TriggerExec::s_MiniMap_NavGeoGhost_VisibleSet {navGeoGhost +0, visible +8},
    // decoded by 0x1001AB80): the object's rabbids::NavGeometryGhost (0x1001B050) visible or not
    // (0x1010BFE0); with the DRC manager's minimap (0x102AAB80(0xB)) on the ghost's floor (its +0x3E4
    // the ghost's m_FloorID), the object rendered or not (vt+0x74); 1
    const reflx::View* v = methodParams(p);
    if (!v) return 1;
    OBJ* o = paramObject(*v, "navGeoGhost");
    const bool visible = v->boolField("visible").value_or(false);
    NavGeometryGhost* ghost = o ? instanceOf<NavGeometryGhost>(o) : nullptr;

    if (!ghost) return 1;
    ghost->visibleSet(visible);
    const DRCManager* drc = DRCManager::instance();
    const auto* map = drc ? dynamic_cast<const MiniMap*>(drc->application(DRCManager::kMiniMap)) : nullptr;
    if (map && ghost->floor() == map->floor()) o->controlRenderSet(visible);

    return 1;
}

i32 miniMapVisibilitySet(ai::Model*, const reflx::MethodParams* p) {
    // 0x100212F0 (sharedLib::TriggerExec::s_MiniMap_VisibilitySet {m_visible +0}, decoded by 0x1001AC80):
    // with the DRC manager's application 11 (0x102AABF0), its visibility (0x101E85B0); 1, 0 without
    // parameters
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const bool visible = v->boolField("m_visible").value_or(false);
    if (DRCManager* drc = DRCManager::instance())
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->visibleSet(visible);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the scanner's pickables: a minimap objective's floor and a scan
// state's reset (docs/gameplay/flow/scripts.md 2; docs/gameplay/scanner.md 7).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 miniMapObjectiveSetFloorId(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021240 {m_miniMap_Objective +0x28, m_floor_ID +0} (decoded by 0x1001AC00): the object's
    // rabbids::MiniMap_Objective (0x1001AFB0) on that floor (0x101F0720); 1, 0 without one. (The struct
    // path, param[2] 0xA423B612, would pass m_floor_ID != 0 as the floor (setne): not taken)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_miniMap_Objective");
    MiniMap_Objective* m = o ? instanceOf<MiniMap_Objective>(o) : nullptr;
    if (!m) return 0;
    m->floorSet(v->i32Field("m_floor_ID").value_or(0));

    return 1;
}

i32 resetScanState(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021FD0 (sharedLib::TriggerExec::ResetScanState {m_Object +0x28}, decoded by 0x1001A500): the
    // object's ScannerPickable (0x1001B0F0) back to none (0x101E0800(0, 1)) and a candidate again (+0xC3
    // cleared); 1, 0 without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_Object");
    ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;
    if (!s) return 0;
    s->stateSet(ScannerPickable::kNone, true);
    s->retiredSet(false);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's exec on the sewer shortcuts: a shortcut locked for the mission
// (docs/gameplay/flow/macro_map.md 5).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 shortcutLoadingLocking(ai::Model*, const reflx::MethodParams* p) {
    // 0x10022AF0 (sharedLib::TriggerExec::ShortcutLoadingLockingParam {m_ShortcutId}, decoded by
    // 0x1001A680): the save manager read first (0x101BB530, its result unused); with the game manager,
    // the shortcut locked (0x101B3370); 1, 0 without parameters
    // (From the SCR stock, 0xA423B612: its word 0 the id)
    i32 id = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        id = i32(stockWord(stock, 0));
    } else if (const reflx::View* v = methodParams(p)) {
        id = enumValue(*v, "m_ShortcutId");
    } else {
        return 0;
    }

    if (GameManager* gm = GameManager::instance()) gm->shortcutLock(id);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
