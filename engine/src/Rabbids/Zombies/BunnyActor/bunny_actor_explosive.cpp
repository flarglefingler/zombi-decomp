// rabbids::BunnyActor's explosive zombie: its zone object's copy (the take's and the start's), the
// paf receiver's trigger (0x10097F20's branch), the explosion (0x10096150) and the gas leak (vt+0x50's
// part, 0x10094640). docs/gameplay/zombie_types.md 6.

#include <cmath>

#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/effect_base.h"

namespace rabbids {

namespace {
constexpr u32 kSpine = 0x530EC1CB, kHead = 0x07C159A2, kNeck = 0x8023796D;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;

}  // namespace

void BunnyActor::explosiveZoneMake() {
    // 0x100994A0 / 0x1009B4D0: a copy of m_Explosif_EffectZoneObj (+0x4CC, OBJ_Duplicate) into
    // +0xD28 (0x1000B810) when the template resolves and +0xD28 holds no live copy. The copy isn't
    // applied (its control flags lack 0x4) until it explodes
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_Explosif_EffectZoneObj ? g_ai_EngineInterface->objectGet(m_Explosif_EffectZoneObj) : nullptr;
    if (!model) return;
    if (explosiveZone_ && ai.SCR_ObjRefResolve(explosiveZone_)) return;
    OBJ* copy = ai.OBJ_Duplicate(model);
    explosiveZone_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
}

bool BunnyActor::explosiveTrigger(DamageInfo& paf) {
    // 0x10097F20's branch (0x10098026..0x10098157): the paf's bone (Spine, or the records' most hit,
    // 0x102668E0, with a puppet and not a push); a body or limb hit (m_Explosif_ExplodeOnMembersShoot
    // +0x4D4 lets the forearms and legs count) that isn't a push (unless m_Explosif_ExplodeOnPush
    // +0x4D5), a melee weapon's hit (the bat, the nailed bat, the shovel) but a kick (0x8020), an
    // explosion (0x1000) or fire (0x200): the object the paf carries (+0x50) destroyed, the
    // explosion, and the paf turned into a kill (0x80000)
    if (!explosive_) return false;
    u32 bone = kSpine;
    if (enemyPuppet() && !(paf.type & 0x8000)) bone = pafBone(paf.parts);
    bool ok = bone != kHead && bone != kNeck;
    if (!m_Explosif_ExplodeOnMembersShoot)
        ok = ok && bone != kLeftForeArm && bone != kRightForeArm && bone != kLeftLeg && bone != kRightLeg;
    if (!m_Explosif_ExplodeOnPush) ok = ok && !(paf.type & 0x8000) && paf.weaponType != 9;
    const bool melee = paf.weaponType == 6 || paf.weaponType == 0x15 || paf.weaponType == 0x16;
    const u32 t = paf.type;
    if (!(((t >> 12) | (t >> 9)) & 1) && !(t != 0x8020 && (melee || ok))) return false;
    if (paf.f50) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (OBJ* o = ai.SCR_ObjRefResolve(paf.f50)) ai.OBJ_DestroyRequest(o);
    }

    explode();  // 0x10096150
    paf.type = 0x80000;
    return true;
}

void BunnyActor::explode() {
    // 0x10096150: once (not with +0xD27), with a live copy in +0xD28
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* zone = explosiveZone_ ? ai.SCR_ObjRefResolve(explosiveZone_) : nullptr;
    if (!zone || exploded_) return;

    // (the puppet's CharacterVFX's stuck projectiles destroyed, 0x102697F0: [I] its list is
    // empty, no weapon sticks here)
    const core::Vec3 p = object->posGet();  // vt+0x18
    zone->posSet(&p);                       // vt+0x1C

    // Its AI (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C), an Effect_Explosion: applied (vt+0x58:
    // the offset (0, 0, 1), an empty record (0x1003B670), deleting its projectile, no owner, weapon
    // type −1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Base* fx = instanceOf<Effect_Base>(zone)) {
        fx->apply({0.0f, 0.0f, 1.0f}, WeaponPafRecord{}, true, nullptr, -1, nullptr, 0, true);
        fx->effectStart();
    }

    exploded_ = true;  // +0xD27
}

void BunnyActor::gasLeakUpdate(f32 d) {
    // vt+0x50's part (0x10094640): an explosive with a puppet hisses (0x10097D50) unless decaying
    // (+0xE8B, 0x10095F60), exploded or the player at m_Explosif_DistanceToStopSound
    // (+0x4E4) or beyond
    if (!explosive_) return;
    auto* bp = dynamic_cast<BunnyPuppet*>(body());  // vt+0xA4
    if (!bp) return;
    bp->gasLeakSet(!(decaying_ || exploded_ || m_Explosif_DistanceToStopSound <= d));
}

}  // namespace rabbids
