// rabbids::BunnyActor's explosive zombie: its zone object's copy (the take's and the start's), the
// paf receiver's trigger (0x10097F20's branch), the explosion (0x10096150) and the gas leak (vt+0x50's
// part, 0x10094640). docs/gameplay/zombie_types.md 6.

#include <cmath>

#include "rabbids/behaviours/bunny/behaviour_hit_reaction.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/projectiles/effect_base.h"

namespace rabbids {

namespace {
constexpr u32 kSpine = 0x530EC1CB, kHead = 0x07C159A2, kNeck = 0x8023796D;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;

// 0x102DB610's first: the first valid player (a slot with a state of 0 and an actor)
PlayableActor* firstPlayer() {
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return nullptr;
    for (int i = 0; i < 4; i++)
        if (zd_Player* p = pm->slot(i); p && p->state == 0 && p->actor) return p->actor;
    return nullptr;
}
}  // namespace

void BunnyActor::explosiveZoneMake() {
    // 0x100994A0 / 0x1009B4D0: a copy of m_Explosif_EffectZoneObj (+0x4CC, OBJ_Duplicate) into
    // +0xD28 (0x1000B810) when the template resolves and +0xD28 holds no live copy. The copy isn't
    // applied (its control flags lack 0x4) until it explodes
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = explosifZoneObj_ ? g_ai_EngineInterface->zd_ObjectGet(explosifZoneObj_) : nullptr;
    if (!model) return;
    if (explosiveZone_ && ai.SCR_ObjRefResolve(explosiveZone_)) return;
    zd_OBJ* copy = ai.OBJ_Duplicate(model);
    explosiveZone_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
}

bool BunnyActor::explosiveTrigger(zd_Paf& paf) {
    // 0x10097F20's branch (0x10098026..0x10098157): the paf's bone (Spine, or the records' most hit,
    // 0x102668E0, with a puppet and not a push); a body or limb hit (m_Explosif_ExplodeOnMembersShoot
    // +0x4D4 lets the forearms and legs count) that isn't a push (unless m_Explosif_ExplodeOnPush
    // +0x4D5), a melee weapon's hit (the bat, the nailed bat, the shovel) but a kick (0x8020), an
    // explosion (0x1000) or fire (0x200): the object the paf carries (+0x50) destroyed, the
    // explosion, and the paf turned into a kill (0x80000)
    if (!explosive_) return false;
    u32 bone = kSpine;
    if (enemyPuppet() && !(paf.type & 0x8000)) bone = zd_PafBone(paf.parts);
    bool ok = bone != kHead && bone != kNeck;
    if (!explodeOnMembersShoot_)
        ok = ok && bone != kLeftForeArm && bone != kRightForeArm && bone != kLeftLeg && bone != kRightLeg;
    if (!explodeOnPush_) ok = ok && !(paf.type & 0x8000) && paf.weaponType != 9;
    const bool melee = paf.weaponType == 6 || paf.weaponType == 0x15 || paf.weaponType == 0x16;
    const u32 t = paf.type;
    if (!(((t >> 12) | (t >> 9)) & 1) && !(t != 0x8020 && (melee || ok))) return false;
    if (paf.f50) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (zd_OBJ* o = ai.SCR_ObjRefResolve(paf.f50)) ai.OBJ_DestroyRequest(o);
    }
    explode();  // 0x10096150
    paf.type = 0x80000;
    return true;
}

void BunnyActor::explode() {
    // 0x10096150: once (not with +0xD27), with a live copy in +0xD28
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* zone = explosiveZone_ ? ai.SCR_ObjRefResolve(explosiveZone_) : nullptr;
    if (!zone || exploded_) return;
    // (the puppet's CharacterVFX's stuck projectiles destroyed, 0x102697F0: [I] its list is
    // empty, no weapon sticks here)
    const core::Vec3 p = object->zd_PosGet();  // vt+0x18
    zone->zd_PosSet(&p);                       // vt+0x1C
    // Its AI (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C), an Effect_Explosion: applied (vt+0x58:
    // the offset (0, 0, 1), an empty record (0x1003B670), deleting its projectile, no owner, weapon
    // type −1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Base* fx = instanceOf<Effect_Base>(zone)) {
        fx->apply({0.0f, 0.0f, 1.0f}, zd_WeaponPafRecord{}, true, nullptr, -1, nullptr, 0, true);
        fx->start();
    }
    exploded_ = true;  // +0xD27
}

void BunnyActor::gasLeakUpdate() {
    // vt+0x50's part (0x10094640, after 0x102531D0 and 0x1009AFF0): with a valid player whose game
    // player (+0x328) is set, the distance between their objects (3D); an explosive with a puppet
    // hisses (0x10097D50) unless decaying (+0xE8B: [I] the decay isn't mirrored), exploded or the
    // player at m_Explosif_DistanceToStopSound (+0x4E4) or beyond
#pragma clang fp contract(off)
    PlayableActor* pa = firstPlayer();
    if (!pa || !pa->player()) return;
    const core::Vec3 a = object->zd_PosGet(), b = pa->object->zd_PosGet();
    const f32 dy = a.y - b.y;
    const f32 d = std::sqrt((a.x - b.x) * (a.x - b.x) + dy * dy + (a.z - b.z) * (a.z - b.z));
    if (!explosive_) return;
    auto* bp = dynamic_cast<BunnyPuppet*>(body());  // vt+0xA4
    if (!bp) return;
    bp->gasLeakSet(!(exploded_ || explosifStopSound_ <= d));
}

}  // namespace rabbids
