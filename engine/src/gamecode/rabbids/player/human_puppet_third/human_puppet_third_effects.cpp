// rabbids::HumanPuppetThird's effects: list 4000's spawns (vt+0x58, 0x1007DA00) and the FX items'
// reset (vt+0x1C4, 0x1007EB30). docs/player.md, The survivor's puppets.
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/human_puppet_third/human_puppet_third.h"
#include "rabbids/vfx/sfx_manager.h"

namespace rabbids {

void HumanPuppetThird::effectSpawnSignal(i32 id) {
    // 0x1007DA00: nothing without the SFX manager (the AI manager's +0x4C). 100: its template of
    // that type (0x1028E7A0) at Neck (0x8023796D), 0x6D at 0x8F39FA4E: the bone's world matrix
    // (SKL_GlobalGet), a frame whose Z is its Y axis (0x102FFCF0) at its position, linked to the
    // bone (0x102728D0, can be destroyed)
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;
    u32 bone = 0;
    if (id == 100)
        bone = 0x8023796D;
    else if (id == 0x6D)
        bone = 0x8F39FA4E;
    else
        return;
    const u32 tpl = sfx->templateGet(id);
    if (!tpl) return;
    core::Mat4 b;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, i64(u64(bone)), &b);
    core::Mat4 m = frameFromZ({b.m[4], b.m[5], b.m[6]});
    m.m[12] = b.m[12];
    m.m[13] = b.m[13];
    m.m[14] = b.m[14];
    effectSpawn(tpl, bone, &m, true);
}

void HumanPuppetThird::effectsReset() {
    // 0x1007EB30 (and 0x1007EAB0 for one): each of m_FXItemsList's three entries that runs (+0x24)
    // stopped: its channel off (0x102742D0(channel, 0, 0x7F)), each of its effects let go
    // (0x10272820), the list emptied. [I] What starts them is the playable actor's (0x100E5300's,
    // 0x100E1260's), which isn't mirrored: none runs, so this does nothing (T82)
}

}  // namespace rabbids
