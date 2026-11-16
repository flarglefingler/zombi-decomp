// rabbids::HumanPuppetThird's effects: list 4000's spawns (vt+0x58, 0x1007DA00) and the FX items'
// reset (vt+0x1C4, 0x1007EB30). docs/player.md, The survivor's puppets.
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/HumanPuppetThird/human_puppet_third.h"
#include "Rabbids/Effects/sfx_manager.h"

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

void HumanPuppetThird::humanEffectsReset() {
    // 0x1007EB30: each of m_FXItemsList's three entries that runs (+0x24) stopped as 0x1007EAB0
    // stops one
    for (i32 i = 0; i < i32(fxItems_.size()); i++) fxItemStop(i);
}

void HumanPuppetThird::fxItemStop(i32 i) {
    // 0x1007EAB0: its channel off (0x102742D0(channel, 0, 0x7F)), each kept effect let go
    // (0x10272820), the list emptied, +0x24 cleared
    if (i < 0 || i >= i32(fxItems_.size()) || !fxItems_[size_t(i)].running) return;
    FXItem& item = fxItems_[size_t(i)];
    if (item.channel != 0) channelSet(item.channel, false, 0x7F);
    for (OBJRef*& ref : item.spawned) effectDestroy(ref);
    item.spawned.clear();
    item.running = false;
}

void HumanPuppetThird::fxItemStart(i32 i) {
    // 0x1007E9E0: vt+0x1C4 first (every running item stopped), then the channel on and each
    // spawner's effect: the template (its +0, the object's reference) on the bone (+8), no
    // matrix, destroyable with autokill (+0xC; 0x102728D0), kept (+0x18) without it
    humanEffectsReset();
    if (i < 0 || i >= i32(fxItems_.size())) return;
    FXItem& item = fxItems_[size_t(i)];
    if (item.channel != 0) channelSet(item.channel, true, 0x7F);
    for (const FXSpawner& s : item.spawners) {
        OBJRef* ref = effectSpawn(s.obj, s.bone, nullptr, s.autokill);
        if (!s.autokill) item.spawned.push_back(ref);
    }

    item.running = true;
}

void HumanPuppetThird::fxRainPhase(bool light, bool heavy) {
    // 0x1007E8C0: each of item 1's kept effects (+0x630, count +0x634): its first particle system's
    // (class 10) emitters, ID 1 (PAR_SubFX_Geti 0x3F) on with `light`, the others with `heavy`
    const auto& ai = *g_AIFunctionTable;
    for (OBJRef* ref : fxItems_[1].spawned) {
        OBJ* o = ref ? ai.SCR_ObjRefResolve(ref) : nullptr;
        MDF* par = o ? ai.OBJ_MDFGet(o, 10, 0) : nullptr;
        if (!par) continue;
        const i64 n = ai.MDF_Geti(par, 0x32, 0);
        for (i64 e = 0; e < n; e++) {
            const i64 sub = ai.MDF_Geti(par, 0x33, e);
            ai.PAR_SubFX_Seti(sub, 0x3A, 0, (ai.PAR_SubFX_Geti(sub, 0x3F, 0) == 1 ? light : heavy) ? 1 : 0);
        }
    }
}

}  // namespace rabbids
