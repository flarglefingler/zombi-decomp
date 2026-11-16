// rabbids::BunnyActor's damage: what a zombie does with a paf (vt+0x160, 0x10097F20), the hit
// behaviour it picks (vt+0x120, 0x10095BF0), the reaction a hit plays (vt+0x140, 0x10096850), the
// melee combo's stance (0x10096E90) and a headshot's rage (0x10098340). docs/gameplay/melee.md 5.3.

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {
bool melee(i32 weaponType) { return weaponType == 6 || weaponType == 0x15 || weaponType == 0x16; }

// 0x10096850's switch of the weapon type (the sound's switch 0, its value)
i32 weaponSwitch(i32 weaponType) {
    switch (weaponType) {
        case 1:
        case 2:
        case 3:
        case 0xB:
        case 0xC:
        case 0xD:
        case 0xE:
        case 0xF:
        case 0x10:
        case 0x11:
        case 0x12:
        case 0x13:
        case 0x14:
            return 0;
        case 4:
            return 1;
        case 6:
        case 0x15:
        case 0x16:
            return 2;
        case 8:
            return 3;
        case 9:
            return 4;
        default:
            return -1;
    }
}
}  // namespace

void BunnyActor::pafReceive(const DamageInfo& paf) {
    // 0x10097F20. A radar jammer (+0x478), or a zombie whose puppet (vt+0x94(0)) is on the ground
    // (category 6: a sleeper), keeps a player sender's (type 0x15) object reference as its
    // attacker (+0x410, OBJ_ObjRefGet), the target 0x10258260 falls back on; the explosive's trigger
    // (+0xD26: bunny_actor_explosive.cpp, which may turn the paf into a kill) and the tank's weak
    // point (+0xE94: [I] not mirrored, no tank in the data; docs/gameplay/zombie_types.md 6.2,
    // 11.1). Then the ActorDetector's 0x10258810: the dispatch (0x10255510) and the detector's
    // learning, not made for a push (0x8002 or 0x8004 bits) while its own puppet is in a push window
    // (+0xA64 ≥ 0), nor a jammer's while her teleport (behaviour 0x50) runs (0x1025DA10)
    const Puppet* first = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (m_RadarJammer_Enabled || (first && first->category(6))) {
        Entity* s = paf.sender.get();  // 0x1025C1C0
        if (s && s->type() == 0x15) attacker_ = g_AIFunctionTable->OBJ_ObjRefGet(s->object);
    }

    const auto* bp = dynamic_cast<const BunnyPuppet*>(enemyPuppet());  // vt+0xA4
    const bool dispatch =
        !(m_RadarJammer_Enabled && isRunning(0x50)) &&
        !(bp && 0 <= bp->pushedId() && ((paf.type & 0x8002) == 0x8002 || (paf.type & 0x8004) == 0x8004));
    DamageInfo p = paf;  // (the receiver changes the paf it's handed)

    explosiveTrigger(p);
    if (!dispatch) return;
    pafDispatch(p);
    attackerLearn(p);
}

std::unique_ptr<Behaviour> BunnyActor::hitBehaviour(const DamageInfo& paf) {
    // 0x10095BF0
    hitReceived_ = true;
    return Actor::hitBehaviour(paf);  // 0x10254630
}

void BunnyActor::hitAction(const DamageInfo& paf, HitReaction& r) {
    // 0x10096850
    r.generic = -1;
    r.sound = -1;
    bool decap = false;
    if (r.cut && r.dead && r.headshot) {
        decap = true;

        // 0x10096850: release the hanging body's visual attachment as well as its MOTION constraint.
        const auto& ai = *g_AIFunctionTable;
        if (OBJ* constraint = g_ai_EngineInterface->levelObjectGet(tuning_.constraint)) {
            if (MDF* motion = ai.OBJ_MDFGet(constraint, 0x44, 0)) ai.MDF_ControlApplySet(motion, 0);
            if (loot_) loot_->bodyDetached();
            if (m_Constraint) {
                ai.OBJ_ControlRenderSet(m_Constraint, 0);
                if (auto* puppet = dynamic_cast<BunnyPuppet*>(enemyPuppet())) puppet->ropeSet(nullptr);
            }

            m_Constraint = nullptr;
            if (puppet_) puppet_->stopGenericAction(puppet_->actions().generic());
            deathCallbacksRun();  // vt+0x1B0 -> 0x10254210
        }
    }

    auto* body = dynamic_cast<BaseEnemy_Puppet*>(enemyPuppet());  // vt+0xA4
    const bool back = !r.front;
    const i32 wt = paf.weaponType;

    if (!stuck()) {
        if (body) {
            if (paf.type == 0x8020) {
                r.generic = 0x80025;
            } else if (!body->category(3)) {
                if (wt == -1 && !jammer()) {
                    r.generic = r.dead ? i32(back) * 2 + 0x100011 : -1;
                } else if (paf.type & 0x1000) {
                    r.generic = i32(back) + 0x100019;
                } else if (!r.dead && wt == 9) {
                    // A push or a kick, by its type
                    if (paf.type == 0x8004)
                        r.generic = i32(back) + 0x8002A;
                    else if (paf.type == 0x8002)
                        r.generic = i32(back) + 0x80028;
                    else if (paf.type == 0x8008)
                        r.generic = 0x8002A;
                    else if (paf.type == 0x8010)
                        r.generic = 0x80028;
                    else
                        r.generic = i32(back) + 0x80025;
                } else if (!r.dead && melee(wt)) {
                    // A melee hit: the combo's (the stance picks it), or an armoured standing one's
                    const auto* bp = dynamic_cast<const BunnyPuppet*>(body);
                    if (!r.armour || !body->category(0) || (bp && bp->hatEjected()))
                        r.generic = back ? 0x80045 : 0x8002E;
                    else
                        r.generic = i32(back) + 0x80052;
                } else if (!(jammer() && r.dead)) {
                    r.generic = body->hitGeneric({r.level, i32(back), r.bone, r.dead, r.fall});  // 0x100CEEF0
                }
            } else {
                r.generic = i32(back) + 0x80025;  // on a ladder
            }
        }
    } else {
        r.generic = r.dead ? 0x100020 : (1 < r.level ? 0x80043 : 0x80030);
    }

    // The sounds (the zombie's kit): a headshot 0x53 (alive, by a melee weapon) or 0x50, with the
    // weapon's switch; armour 0x19 / 0x1A; a cut head 0x51; dead 0x28 (a burn 0x2C); pushed 0x33 with
    // the attacker's weapon's switch 8; alive 0x14 (0x18)
    const bool burn = (paf.type >> 9) & 1;
    if (r.headshot) {
        r.switchValue = weaponSwitch(wt);
        r.sound = (!r.dead && melee(wt)) ? 0x53 : 0x50;
        r.switchVariable = 0;
    }

    if (r.armour && !burn) {
        r.switchValue = weaponSwitch(wt);
        r.switchVariable = 0;
        r.sound = i32(r.headshot) + 0x19;
        return;
    }

    if (decap) {
        r.sound = 0x51;
        return;
    }

    if (r.dead && !r.headshot) {
        r.sound = i32(burn) * 4 + 0x28;
        return;
    }

    if (wt == 9) {
        if (paf.type != 0x8004 && paf.type != 0x8002 && paf.type != 0x8008 && paf.type != 0x8010) {
            r.sound = 0x33;
            r.switchValue = -1;
            r.switchVariable = 8;

            // By the attacker's playable actor's weapon in use (+0xDE0, its m_WeaponType +0x278)
            Entity* attacker = paf.sender.get();  // 0x1025C1C0
            Entity* a = attacker ? attacker->actorGet() : nullptr;              // vt+0xAC
            auto* pa = a ? dynamic_cast<PlayableActor*>(a->playableGet()) : nullptr;  // vt+0x12C

            if (pa && pa->weaponInUse()) {
                switch (pa->weaponInUse()->weaponType()) {
                    case 1:
                    case 0xD:
                    case 0xE:
                        r.switchValue = 1;
                        break;
                    case 2:
                    case 3:
                    case 4:
                    case 0xB:
                    case 0xC:
                    case 0xF:
                    case 0x10:
                    case 0x12:
                    case 0x13:
                    case 0x14:
                        r.switchValue = 2;
                        break;
                    case 6:
                    case 8:
                    case 0x15:
                    case 0x16:
                        r.switchValue = 3;
                        break;
                    case 9:
                        r.switchValue = 0;
                        break;
                    case 0x11:
                        r.switchValue = 4;
                        break;
                    default:
                        break;
                }
            }
        }
    } else if (!r.headshot) {
        r.sound = i32(burn) * 4 + 0x14;
    }
}

i32 BunnyActor::meleeComboCategory() const {
    // 0x10096E90
    const Puppet* p = puppet_;  // vt+0x94(0)
    if (!p || !p->category(0) || p->category(0x22) || p->category(0x23)) return -1;
    const f32 h = healthOf(false), max = maxHealth();  // 0x10255200(0), 0x10255240(0)
    if (!(0.0f < max)) return -1;
    const f32 ratio = h / max;
    if (ratio < m_Melee_HitCombo_PercentLife[0]) return 0x23;  // +0xC08
    if (ratio < m_Melee_HitCombo_PercentLife[1]) return 0x22;  // +0xC0C

    return -1;
}

void BunnyActor::rageHeadshot() {
    // 0x10098340: the speed category's settings (− 1, at least 0)
    const i32 i = speedCategory_ - 1 < 0 ? 0 : speedCategory_ - 1;
    const f32 n = rageSettings_[i].headshotsToEnrage;  // +0xC58 + i × 0x14
    if (0.0f < n) rage_ = 1.0f / n + rage_;  // +0xE40
}

void BunnyActor::hitRecord(const BehaviourHitReaction& b) {
    lastHit_.count++;
    lastHit_.bone = b.bone();
    lastHit_.damage = b.damageApplied();
    lastHit_.level = b.level();
    lastHit_.down = b.down();
    lastHit_.headshot = b.headshot();
    lastHit_.behaviour = b.id();
    lastHit_.generic = b.reaction();
    lastHit_.fall = b.fall();
    lastHit_.front = b.front();
}

}  // namespace rabbids
