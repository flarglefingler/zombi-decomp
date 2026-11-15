// The views manager's display modes (0x102E0040): a view's displays (lynutils::DisplayInterface)
// and flags (CAM_ViewFlagsSet) by its kind and the mode the layout gives it. docs/player.md,
// Camera, The views.
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/viewport_manager.h"

namespace rabbids {

void ViewportManager::displayModeSet(zd_View& v, u32 mode) {
    // 0x102E0040. The displays by the view's kind: the TV's 0x100, the GamePad's 0x200, the second
    // GamePad view's 0x200 (0x400, both, in mode 6, as the TV view's), none for kind 3
    u32 displays = 0, displays2 = 0;
    if (v.kind == 0)
        displays = mode == 6 ? 0x400 : 0x100;
    else if (v.kind == 1)
        displays = 0x200;
    else if (v.kind == 2)
        displays = mode == 6 ? 0x400 : 0x200;

    if (mode <= 7) {
        // The flags (CAM_ViewFlagsSet's set and clear) by the kind and the manager's +0x8C & 6: mode
        // 0 always (0x80, 0x800); the others (0x80, 0x800) for the TV's with +0x8C & 6 of 4 and the
        // others' without it, the GamePad's main (0x800, 0x80) with it and a GamePad pad (io::Interface
        // vt+0x18 ≥ 0), else (0, 0x880). A kind past 3 has none
        if (0 <= v.kind && v.kind <= 3) {
            const u32 f = flags & 6;
            bool on;
            if (mode == 0)
                on = true;
            else if (v.kind == 0)
                on = f == 4;
            else
                on = f == 0;
            if (on)
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0x80, 0x800);
            else if (v.kind == 2 && g_io_Interface && -1 < g_io_Interface->zd_DrcPadIndex())
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0x800, 0x80);
            else
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0, 0x880);
        }

        // The mode's displays: 0 and 1 every display (−1, both words); 2 | 0x20; 3 | 0x10; 4 as they
        // are; 5 | 0x10 with the game flags' bit 6 (+0x10CC's +0x84), else | 0x100000 ([I] the game
        // flags are 0: docs/deviations.md T18); 6 the second word 0x200000; 7 | 0x40
        switch (mode) {
            case 0:
            case 1:
                displays = 0xFFFFFFFFu;
                displays2 = 0xFFFFFFFFu;
                break;
            case 2:
                displays |= 0x20;
                break;
            case 3:
                displays |= 0x10;
                break;
            case 5:
                displays |= 0x100000;
                break;
            case 6:
                displays2 = 0x200000;
                break;
            case 7:
                displays |= 0x40;
                break;
            default:
                break;
        }
    }

    displays |= (1u << (u32(v.index) & 0x1F)) & 0xF;

    // With the game manager (the AI manager's +0x44): 0x10000 unless its 0x10288CB0 allows, 0x20000
    // unless its 0x10288C60 does
    if (const GameManager* gm = GameManager::instance()) {
        if (!gm->zd_Allows2A()) displays2 |= 0x10000;
        if (!gm->zd_Allows2C()) displays2 |= 0x20000;
    }

    g_lynutils_DisplayInterface->zd_ViewDisplaySet(u32(v.index), displays, 0xFFFFFFFFu);    // vt+0x18
    g_lynutils_DisplayInterface->zd_ViewDisplay2Set(u32(v.index), displays2, 0xFFFFFFFFu);  // vt+0x1C
    g_lynutils_DisplayInterface->zd_ViewDisplayOnSet(u32(v.index), true);                   // vt+0x40
}

}  // namespace rabbids
