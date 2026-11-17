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

// sharedLib::TriggerExec's execs that show or drive something on screen, a family of the class (hash
// 0x719E1ED3, registration 0x10027890): the dialogue's direct voice (Exec_DialDirectPlay 0x1001F5D0,
// docs/gameplay/flow/dialogues.md 3), a script's text on the screen (Exec_DisplayText 0x1001F880,
// docs/gameplay/flow/scripts.md 2), the minimap's execs (docs/gameplay/minimap.md 6), the scanner's
// pickables (docs/gameplay/scanner.md 7) and a sewer shortcut's lock (docs/gameplay/flow/macro_map.md 5).
// Was: trigger_exec_dialog.cpp (the dialogue's voice), trigger_exec_display_text.cpp (the text on screen),
// trigger_exec_minimap.cpp (the minimap's execs), trigger_exec_scanner.cpp (the scanner pickables' execs),
// trigger_exec_shortcuts.cpp (the shortcut's lock).

// sharedLib::TriggerExec's dialogue exec: a line's voice played straight through slib::ai, beside
// the dialogue manager's own voice (docs/gameplay/flow/dialogues.md 3, Exec_DialDirectPlay).
namespace sharedLib::exec {

namespace {

// OBJ_MDFGet's type argument for the TXT modifier (component class 8)
constexpr i64 kTxtModifierClass = 8;

// The most lines a text entry holds (ai TeXTs entryLinesGet's output: "at most 4")
constexpr u32 kEntryLineCapacity = 4;

// The flags the voice is played with: 3 [I] (docs/deviations.md T85 (9), see dialDirectPlay)
constexpr u32 kDirectPlayFlags = 3u;

// The flow log's dialogue event: a line "plays direct" (tools, FlowEvent::kDialog's a 5)
constexpr i32 kDialogPlaysDirect = 5;

}  // namespace

i32 dialDirectPlay(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B550 -> 0x1001F5D0. The trigger's parameters (class 0xBB722C47, copied by 0x10019AA0:
    // TXDOwner at +0, TXDRank at +8); without them the owner stays null (0x1001C590's defaults)
    // and nothing plays. Always 1.
    const reflx::View* values = Rabbids::methodParams(params);
    OBJ* owner = values ? Rabbids::paramObject(*values, "TXDOwner") : nullptr;
    const i32 txdRank = values ? values->i32Field("TXDRank").value_or(0) : 0;

    TeXTs::DialogSDK* sdk = Rabbids::g_TeXTs_DialogSDK_Interface;
    if (!sdk) return 1;

    // The owner's TXT modifier (component class 8)
    MDF* txtModifier = owner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(owner, kTxtModifierClass, 0) : nullptr;
    if (!txtModifier) return 1;

    // Its first text file (vt+0x20, file 0), the entry of that rank (vt+0x30) and its lines (vt+0x34)
    TeXTs::TextCursor cursor;
    sdk->fileGet(txtModifier, 0, &cursor);
    sdk->entrySelect(&cursor, txdRank, -1);
    u32 lines[kEntryLineCapacity] = {};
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
    Rabbids::g_slib_ai->play(voice, kDirectPlayFlags, nullptr);

    FlowEvent event;  // (tools)
    event.kind = FlowEvent::kDialog;
    event.a = kDialogPlaysDirect;
    event.c = i32(line);
    if (const char* text = sdk->lineTextGet(line)) std::snprintf(event.text, sizeof(event.text), "%s", text);
    Rabbids::flowLogAdd(event);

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
constexpr size_t kStockViewport = 0x00;
constexpr size_t kStockTime = 0x14;

// UTF-8's lead bytes (a byte at or above the value starts a sequence of that many bytes) and the payload
// bits each keeps; a continuation byte (10xxxxxx) keeps its low 6 bits
constexpr u8 kLeadByte4 = 0xF0;      // 11110xxx: three continuation bytes follow
constexpr u8 kLeadByte3 = 0xE0;      // 1110xxxx: two follow
constexpr u8 kLeadByte2 = 0xC0;      // 110xxxxx: one follows
constexpr u8 kLeadPayload4 = 0x07;   // the 3 payload bits of a four-byte lead
constexpr u8 kLeadPayload3 = 0x0F;   // the 4 of a three-byte lead
constexpr u8 kLeadPayload2 = 0x1F;   // the 5 of a two-byte lead
constexpr u8 kContinuationPayload = 0x3F;
constexpr int kContinuationBits = 6;

// UTF-16's surrogate pairs (a code point from 0x10000 up): 0xD800 + the high 10 bits, then 0xDC00 + the low 10
constexpr u32 kSupplementaryBase = 0x10000;
constexpr u32 kHighSurrogateBase = 0xD800;
constexpr u32 kLowSurrogateBase = 0xDC00;
constexpr int kSurrogateBits = 10;
constexpr u32 kSurrogatePayload = 0x3FF;

// DisplayParams' m_StringToDisplay is UTF-16 in the file; the view hands it back as UTF-8
std::u16string wide(const std::string& utf8) {
    std::u16string out;
    for (size_t i = 0; i < utf8.size();) {
        const u8 lead = u8(utf8[i]);
        u32 codePoint = lead;
        size_t extra = 0;  // the continuation bytes after the lead

        if (lead >= kLeadByte4) {
            codePoint = lead & kLeadPayload4;
            extra = 3;
        } else if (lead >= kLeadByte3) {
            codePoint = lead & kLeadPayload3;
            extra = 2;
        } else if (lead >= kLeadByte2) {
            codePoint = lead & kLeadPayload2;
            extra = 1;
        }

        for (size_t k = 1; k <= extra && i + k < utf8.size(); ++k) {
            codePoint = (codePoint << kContinuationBits) | (u8(utf8[i + k]) & kContinuationPayload);
        }

        i += extra + 1;
        if (codePoint >= kSupplementaryBase) {
            codePoint -= kSupplementaryBase;
            out.push_back(char16_t(kHighSurrogateBase + (codePoint >> kSurrogateBits)));
            out.push_back(char16_t(kLowSurrogateBase + (codePoint & kSurrogatePayload)));
        } else {
            out.push_back(char16_t(codePoint));
        }
    }

    return out;
}
}  // namespace

i32 displayText(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B610 -> 0x1001F880, DisplayParams (0x42312DD8, 0xC bytes, registration 0x10025A30):
    // m_Display +0 (an integer: the viewport), m_StringToDisplay +4, m_timedisplay +8 (a float). The SCR
    // stock gives the viewport and the time and no text (an empty one); without parameters 0. The text
    // goes to the screen's middle (0.5, 0.5, 0) through STR_DisplayViewport_W for that many seconds,
    // whose number STR_InsText_W takes to put "/jxcyc//S2.0/" (centred both ways, scale 2) in front of
    // it. Always 1.
    i32 viewport = 0;
    u32 timeBits = 0;
    std::u16string text;

    if (const auto stock = methodStock(params); !stock.empty()) {
        viewport = i32(stockWord(stock, kStockViewport));
        timeBits = stockWord(stock, kStockTime);
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        viewport = values->i32Field("m_Display").value_or(0);
        text = wide(values->stringField("m_StringToDisplay").value_or(std::string{}));
        timeBits = std::bit_cast<u32>(values->f32Field("m_timedisplay").value_or(0.0f));
    }

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const Gear::Vec3 middle{0.5f, 0.5f, 0.0f};
    const i64 number = aiTable.STR_DisplayViewport_W(text.c_str(), &middle, i64(timeBits), i64(viewport));

    aiTable.STR_InsText_W(number, 0, u"/jxcyc//S2.0/");
    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the minimap: a floor plan's visibility and the minimap's
// (docs/gameplay/flow/scripts.md 2; docs/gameplay/minimap.md 6).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 miniMapNavGeoGhostVisibleSet(ai::Model*, const reflx::MethodParams* params) {
    // 0x10021140 (sharedLib::TriggerExec::s_MiniMap_NavGeoGhost_VisibleSet {navGeoGhost +0, visible +8},
    // decoded by 0x1001AB80): the object's rabbids::NavGeometryGhost (0x1001B050) visible or not
    // (0x1010BFE0); with the DRC manager's minimap (0x102AAB80(0xB)) on the ghost's floor (its +0x3E4
    // the ghost's m_FloorID), the object rendered or not (vt+0x74); 1
    const reflx::View* values = methodParams(params);
    if (!values) return 1;
    OBJ* object = paramObject(*values, "navGeoGhost");
    const bool visible = values->boolField("visible").value_or(false);
    NavGeometryGhost* ghost = object ? instanceOf<NavGeometryGhost>(object) : nullptr;

    if (!ghost) return 1;
    ghost->visibleSet(visible);
    const DRCManager* drcManager = DRCManager::instance();
    const auto* map =
        drcManager ? dynamic_cast<const MiniMap*>(drcManager->application(DRCManager::kMiniMap)) : nullptr;

    if (map && ghost->floor() == map->floor()) object->controlRenderSet(visible);

    return 1;
}

i32 miniMapVisibilitySet(ai::Model*, const reflx::MethodParams* params) {
    // 0x100212F0 (sharedLib::TriggerExec::s_MiniMap_VisibilitySet {m_visible +0}, decoded by 0x1001AC80):
    // with the DRC manager's application 11 (0x102AABF0), its visibility (0x101E85B0); 1, 0 without
    // parameters
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const bool visible = values->boolField("m_visible").value_or(false);
    if (DRCManager* drcManager = DRCManager::instance())
        if (auto* map = dynamic_cast<MiniMap*>(drcManager->applicationAt(DRCManager::kMiniMap)))
            map->visibleSet(visible);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's execs on the scanner's pickables: a minimap objective's floor and a scan
// state's reset (docs/gameplay/flow/scripts.md 2; docs/gameplay/scanner.md 7).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 miniMapObjectiveSetFloorId(ai::Model*, const reflx::MethodParams* params) {
    // 0x10021240 {m_miniMap_Objective +0x28, m_floor_ID +0} (decoded by 0x1001AC00): the object's
    // rabbids::MiniMap_Objective (0x1001AFB0) on that floor (0x101F0720); 1, 0 without one. (The struct
    // path, param[2] 0xA423B612, would pass m_floor_ID != 0 as the floor (setne): not taken)
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    OBJ* object = paramObject(*values, "m_miniMap_Objective");
    MiniMap_Objective* objective = object ? instanceOf<MiniMap_Objective>(object) : nullptr;
    if (!objective) return 0;
    objective->floorSet(values->i32Field("m_floor_ID").value_or(0));

    return 1;
}

i32 resetScanState(ai::Model*, const reflx::MethodParams* params) {
    // 0x10021FD0 (sharedLib::TriggerExec::ResetScanState {m_Object +0x28}, decoded by 0x1001A500): the
    // object's ScannerPickable (0x1001B0F0) back to none (0x101E0800(0, 1)) and a candidate again (+0xC3
    // cleared); 1, 0 without one
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    OBJ* object = paramObject(*values, "m_Object");
    ScannerPickable* pickable = object ? instanceOf<ScannerPickable>(object) : nullptr;
    if (!pickable) return 0;
    pickable->stateSet(ScannerPickable::kNone, true);
    pickable->retiredSet(false);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's exec on the sewer shortcuts: a shortcut locked for the mission
// (docs/gameplay/flow/macro_map.md 5).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {
// The SCR stock's word 0 (0xA423B612): the shortcut's id
constexpr size_t kStockShortcutId = 0;
}  // namespace

i32 shortcutLoadingLocking(ai::Model*, const reflx::MethodParams* params) {
    // 0x10022AF0 (sharedLib::TriggerExec::ShortcutLoadingLockingParam {m_ShortcutId}, decoded by
    // 0x1001A680): the save manager read first (0x101BB530, its result unused); with the game manager,
    // the shortcut locked (0x101B3370); 1, 0 without parameters
    // (From the SCR stock, 0xA423B612: its word 0 the id)
    i32 id = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        id = i32(stockWord(stock, kStockShortcutId));
    } else if (const reflx::View* values = methodParams(params)) {
        id = enumValue(*values, "m_ShortcutId");
    } else {
        return 0;
    }

    if (GameManager* gameManager = GameManager::instance()) gameManager->shortcutLock(id);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
