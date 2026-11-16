// rabbids::HumanPuppetFPS's list-4000 spawn (vt+0x58, 0x100746F0): the effect the first-person grab's
// crunch animations (FPS_GRBD_STD_Crunch, FPS_GRBD_STD_FirstCrunch) signal. docs/player.md, The
// survivor's puppets.
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Effects/sfx_manager.h"

namespace rabbids {

void HumanPuppetFPS::effectSpawnSignal(i32 id) {
    // 0x100746F0: nothing without the SFX manager (the AI manager's +0x4C), nor for another id than
    // 0x69. The manager's template of that type (0x1028E7A0) at Neck (0x8023796D): the bone's world
    // matrix (SKL_GlobalGet), a frame whose Z is its Y axis (0x102FFCF0) at its position, linked to
    // the bone (0x102728D0, can be destroyed) -- the third person's 0x1007DA00 for its type 100
    constexpr i32 kCrunchEffect = 0x69;
    constexpr u32 kNeck = 0x8023796D;
    if (id != kCrunchEffect) return;
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;
    const u32 tpl = sfx->templateGet(id);
    if (!tpl) return;
    core::Mat4 b;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, i64(i32(kNeck)), &b);  // (the key's high dword is −1 here)
    core::Mat4 m = frameFromZ({b.m[4], b.m[5], b.m[6]});
    m.m[12] = b.m[12];
    m.m[13] = b.m[13];
    m.m[14] = b.m[14];
    effectSpawn(tpl, kNeck, &m, true);
}

}  // namespace rabbids
