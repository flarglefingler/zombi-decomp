// The first-person puppet's lower body (HumanPuppetFPS vt+0x54, 0x10074860, after the base's
// signals): the survivor's outfit has a lower body (the legs), which the first-person set-up
// hides (Shape_Manager 0x1027B7F0(2, 0)); an animation shows it while it crosses a signal of list
// 6000 that begins (flag 1), and hides it again at one that ends (flag 2); without such a signal,
// the action's custom flag 0x10 shows it, and its absence hides it. docs/player.md, The
// first-person body.

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

namespace Rabbids {

namespace {
constexpr i64 kLowerBodySignals = 6000;
constexpr u32 kBodyPartLowerBody = 2;
}  // namespace

void HumanPuppetFPS::lowerBodyUpdate() {
    // 0x10074860, after FUN_10071D10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();  // +0xE4
    bool show = false, hide = false;

    if (!kit || ai.ACT_CurNumSignalsGet(kit, kLowerBodySignals) <= 0) {
        if (actions_.customFlags() & 0x10) {  // vt+0x118
            if (lowerBodyShown_) return;
            show = true;
        } else {
            hide = lowerBodyShown_;
        }
    } else {
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kLowerBodySignals, 0));
        if (flags & 1) {
            show = true;
        } else {
            hide = (flags & 2) != 0;
        }
    }

    if (!show && !hide) return;

    // vt+0x94(0) is this puppet; its object's Shape_Manager (0x100717C0)
    Shape_Manager* shapes = instanceOf<Shape_Manager>(object);
    if (!shapes) return;
    shapes->partsShow(kBodyPartLowerBody, show);  // 0x1027B7F0(2, 1 / 0)
    lowerBodyShown_ = show;                           // +0x824
}

}  // namespace Rabbids
