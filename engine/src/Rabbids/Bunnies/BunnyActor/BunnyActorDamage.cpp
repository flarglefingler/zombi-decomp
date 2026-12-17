#include <cmath>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Abi/AiFunctionTable.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"

// BunnyActorDamage: what a rabbids::BunnyActor (a zombie) does when it is hit, and the jobs that hang on its damage
// and its death. Four parts, all members of BunnyActor (no class of its own):
//   - the damage: the paf received (vt+0x160), the hit behaviour (vt+0x120), the reaction a hit plays (vt+0x140),
//     the melee combo's stance and a headshot's rage (docs/gameplay/melee.md 5.3);
//   - the finishing blow: the callback the player's finishing blow is offered through (docs/gameplay/melee.md 6);
//   - the former survivor's name tag on the HUD (docs/gameplay/zombie_actor_fields.md 7);
//   - the former survivor's zombie: its record, its death and its loot (T93).
// Was: bunny_actor_damage.cpp, bunny_actor_finish_him.cpp, bunny_actor_gamer_tag.cpp, bunny_actor_player_zombie.cpp
// (wave 4.2). Each part keeps its own comments, addresses and markers below.

namespace Rabbids {

// rabbids::BunnyActor's damage: what a zombie does with a paf (vt+0x160, 0x10097F20), the hit
// behaviour it picks (vt+0x120, 0x10095BF0), the reaction a hit plays (vt+0x140, 0x10096850), the
// melee combo's stance (0x10096E90) and a headshot's rage (0x10098340). docs/gameplay/melee.md 5.3.
namespace {
// The paf's weapon type (DamageInfo::weaponType)
constexpr i32 kWeaponTypeNone = -1;       // the paf has no weapon
constexpr i32 kWeaponTypeCrossbow = 4;    // the crossbow's bolt
constexpr i32 kWeaponTypeBat = 6;         // the bat
constexpr i32 kWeaponTypeBoots = 9;       // the boots' push (docs/gameplay/melee.md)
constexpr i32 kWeaponTypeMelee15 = 0x15;  // [I] a melee weapon besides the bat (the three of `melee`)
constexpr i32 kWeaponTypeMelee16 = 0x16;  // [I] the same

// The paf's type (DamageInfo::type)
constexpr u32 kPafKick = 0x8020;            // a kick
constexpr u32 kPafPushBits1 = 0x8002;       // [I] a push (the one the zombies' id-1 part sends: BunnyActor.cpp)
constexpr u32 kPafPushBits2 = 0x8004;       // [I] a push (the zombies' other one: BunnyActor.cpp)
constexpr u32 kPafPushBits3 = 0x8008;       // [I] a push, the third the hit reaction tells apart
constexpr u32 kPafPushBits4 = 0x8010;       // [I] a push, the fourth (ZombieEnvironmentGrabs.cpp's push)
constexpr u32 kPafExplosion = 0x1000;       // bit 12: rabbids::Effect_Explosion's paf
constexpr u32 kPafBurnBit = 9;              // bit 9 (0x200): a burn tick
constexpr u32 kPafKillOutright = 0x800000;  // [V] 0x1025FDE0: kills outright (the finishing blow's paf)

constexpr i32 kEntityTypePlayer = 0x15;  // Entity::type() of the player (the zombies 9)

// The puppet's categories (vt+0x120; Puppet::category answers for the category or one of its ancestors)
constexpr i32 kCategoryStanding = 0;         // the neutral category: a zombie on its feet
constexpr i32 kCategoryClimbing = 3;         // the climbing category (a ladder)
constexpr i32 kCategoryGround = 6;           // docs/gameplay/melee.md 5.3: a zombie on the ground (a sleeper)
constexpr i32 kCategoryHitComboLow = 0x22;   // the melee combo's stance under m_Melee_HitCombo_PercentLife[1]
constexpr i32 kCategoryHitComboHigh = 0x23;  // the melee combo's stance under m_Melee_HitCombo_PercentLife[0]

// The generic actions a hit reaction picks (0x10096850; the table is BunnyPuppet's generic actions)
constexpr i32 kGenericKickFront = 0x80025;      // the kick's reaction (+1 from behind); also a hit on a ladder
constexpr i32 kGenericPush28 = 0x80028;         // [I] a push's reaction
constexpr i32 kGenericPush2A = 0x8002A;         // [I] a push's reaction
constexpr i32 kGenericMeleeFront = 0x8002E;     // [I] a melee hit from the front
constexpr i32 kGenericMeleeBack = 0x80045;      // [I] a melee hit from behind
constexpr i32 kGenericArmouredMelee = 0x80052;  // [I] an armoured standing zombie's melee hit (+1 from behind)
constexpr i32 kGenericStuckHeavy = 0x80043;     // [I] a stuck zombie's hit, level above 1
constexpr i32 kGenericStuckLight = 0x80030;     // [I] a stuck zombie's hit, level 1
constexpr i32 kGenericDeath = 0x100011;         // the death (BunnyActor::deathGeneric; +2 from behind)
constexpr i32 kGenericExplosionHit = 0x100019;  // [I] the reaction to a paf with kPafExplosion's bit (+1 from behind)
constexpr i32 kGenericStuckDead = 0x100020;  // [I] a stuck zombie's death

// The sound items of the zombie's kit (0x10096850's sounds)
constexpr i32 kSoundAlive = 0x14;  // a hit that leaves it alive (+4 for a burn)
constexpr i32 kSoundArmour = 0x19;  // an armoured hit (+1 for a headshot)
constexpr i32 kSoundDead = 0x28;  // a hit that kills (+4 for a burn)
constexpr i32 kSoundPushed = 0x33;  // pushed
constexpr i32 kSoundHeadshot = 0x50;  // a headshot
constexpr i32 kSoundHeadCut = 0x51;  // a cut head
constexpr i32 kSoundHeadshotMelee = 0x53;  // a headshot of a living zombie by a melee weapon
constexpr i32 kSoundBurnStep = 4;  // a burn's item is the other one's +4

// The sound's switches (0x10096850): the variable 0 takes the weapon's category, the pushed sound's variable 8 the
// attacker's weapon's
constexpr i32 kSwitchVariableWeapon = 0;
constexpr i32 kSwitchVariableAttacker = 8;  // the attacker's weapon in use (+0xDE0, its m_WeaponType +0x278)
constexpr i32 kSwitchBullet = 0;  // a bullet's weapon category
constexpr i32 kSwitchCrossbow = 1;  // the crossbow's (weapon type 4)
constexpr i32 kSwitchMelee = 2;  // a melee weapon's
constexpr i32 kSwitchWeaponType8 = 3;  // weapon type 8's
constexpr i32 kSwitchPush = 4;  // the push's

constexpr u32 kArmourHead = 1;  // m_Armored's bit 0 (+0x4F8): the helmet

constexpr u32 kPlayerSlots = 4;  // the player manager's slots looked through for a local player (0x102DB610(..., 4))

constexpr i32 kMotionClass = 0x44;  // the MOTION component's class (OBJ_MDFGet)

bool melee(i32 weaponType) {
    return weaponType == kWeaponTypeBat || weaponType == kWeaponTypeMelee15 || weaponType == kWeaponTypeMelee16;
}

// 0x10096850's switch of the weapon type (the sound's switch 0, its value). The case labels are the DLL's weapon
// types (the bullets' 1, 2, 3, 0xB..0x14; the crossbow's 4; the melee ones 6, 0x15, 0x16; 8; the push's 9:
// docs/gameplay/firearms.md)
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
            return kSwitchBullet;
        case kWeaponTypeCrossbow:
            return kSwitchCrossbow;
        case kWeaponTypeBat:
        case kWeaponTypeMelee15:
        case kWeaponTypeMelee16:
            return kSwitchMelee;
        case 8:
            return kSwitchWeaponType8;
        case kWeaponTypeBoots:
            return kSwitchPush;
        default:
            return -1;
    }
}

// 0x10096850: a push's generic action by the paf's type; the first two follow the side of the hit, the next two not
i32 pushGeneric(u32 pafType, bool back) {
    if (pafType == kPafPushBits2) return i32(back) + kGenericPush2A;
    if (pafType == kPafPushBits1) return i32(back) + kGenericPush28;
    if (pafType == kPafPushBits3) return kGenericPush2A;
    if (pafType == kPafPushBits4) return kGenericPush28;

    return i32(back) + kGenericKickFront;
}

// 0x10096850: the generic action of a hit on a zombie that is not stuck, by what hit it (the reaction's generic
// is -1 when none of them applies)
i32 hitGenericOfLiveZombie(const BunnyActor& zombie, const DamageInfo& paf, const HitReaction& reaction,
                           BaseEnemy_Puppet* body, bool back) {
    const i32 weaponType = paf.weaponType;
    i32 generic = reaction.generic;

    if (paf.type == kPafKick) {
        generic = kGenericKickFront;
    } else if (!body->category(kCategoryClimbing)) {
        if (weaponType == kWeaponTypeNone && !zombie.jammer()) {
            generic = reaction.dead ? i32(back) * 2 + kGenericDeath : -1;
        } else if (paf.type & kPafExplosion) {
            generic = i32(back) + kGenericExplosionHit;
        } else if (!reaction.dead && weaponType == kWeaponTypeBoots) {
            // A push or a kick, by its type
            generic = pushGeneric(paf.type, back);
        } else if (!reaction.dead && melee(weaponType)) {
            // A melee hit: the combo's (the stance picks it), or an armoured standing one's
            const auto* bunnyPuppet = dynamic_cast<const BunnyPuppet*>(body);
            if (!reaction.armour || !body->category(kCategoryStanding) || (bunnyPuppet && bunnyPuppet->hatEjected()))
                generic = back ? kGenericMeleeBack : kGenericMeleeFront;
            else
                generic = i32(back) + kGenericArmouredMelee;
        } else if (!(zombie.jammer() && reaction.dead)) {
            generic = body->hitGeneric(
                {reaction.level, i32(back), reaction.bone, reaction.dead, reaction.fall});  // 0x100CEEF0
        }
    } else {
        generic = i32(back) + kGenericKickFront;  // on a ladder
    }

    return generic;
}

// 0x10096850: the pushed sound's switch by the attacker's playable actor's weapon in use (+0xDE0, its m_WeaponType
// +0x278); the weapon types are the DLL's (docs/gameplay/firearms.md): a table, its case labels keep the DLL's numbers
void attackerWeaponSwitch(const DamageInfo& paf, HitReaction& reaction) {
    Entity* attacker = paf.sender.get();  // 0x1025C1C0
    Entity* attackerActor = attacker ? attacker->actorGet() : nullptr;  // vt+0xAC
    auto* playable = attackerActor ? dynamic_cast<PlayableActor*>(attackerActor->playableGet()) : nullptr;  // vt+0x12C

    if (playable && playable->weaponInUse()) {
        switch (playable->weaponInUse()->weaponType()) {
            case 1:
            case 0xD:
            case 0xE:
                reaction.switchValue = 1;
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
                reaction.switchValue = 2;
                break;
            case 6:
            case 8:
            case 0x15:
            case 0x16:
                reaction.switchValue = 3;
                break;
            case 9:
                reaction.switchValue = 0;
                break;
            case 0x11:
                reaction.switchValue = 4;
                break;
            default:
                break;
        }
    }
}

// 0x10096850: the sound a hit plays, with its switch
void hitSound(const DamageInfo& paf, HitReaction& reaction, bool decapitated) {
    const i32 weaponType = paf.weaponType;

    // The sounds (the zombie's kit): a headshot 0x53 (alive, by a melee weapon) or 0x50, with the
    // weapon's switch; armour 0x19 / 0x1A; a cut head 0x51; dead 0x28 (a burn 0x2C); pushed 0x33 with
    // the attacker's weapon's switch 8; alive 0x14 (0x18)
    const bool burn = (paf.type >> kPafBurnBit) & 1;
    if (reaction.headshot) {
        reaction.switchValue = weaponSwitch(weaponType);
        reaction.sound = (!reaction.dead && melee(weaponType)) ? kSoundHeadshotMelee : kSoundHeadshot;
        reaction.switchVariable = kSwitchVariableWeapon;
    }

    if (reaction.armour && !burn) {
        reaction.switchValue = weaponSwitch(weaponType);
        reaction.switchVariable = kSwitchVariableWeapon;
        reaction.sound = i32(reaction.headshot) + kSoundArmour;
        return;
    }

    if (decapitated) {
        reaction.sound = kSoundHeadCut;
        return;
    }

    if (reaction.dead && !reaction.headshot) {
        reaction.sound = i32(burn) * kSoundBurnStep + kSoundDead;
        return;
    }

    if (weaponType == kWeaponTypeBoots) {
        if (paf.type != kPafPushBits2 && paf.type != kPafPushBits1 && paf.type != kPafPushBits3 &&
            paf.type != kPafPushBits4) {
            reaction.sound = kSoundPushed;
            reaction.switchValue = -1;
            reaction.switchVariable = kSwitchVariableAttacker;
            attackerWeaponSwitch(paf, reaction);
        }
    } else if (!reaction.headshot) {
        reaction.sound = i32(burn) * kSoundBurnStep + kSoundAlive;
    }
}
}  // namespace

void BunnyActor::pafReceive(const DamageInfo& paf) {
    // 0x10097F20. A radar jammer (+0x478), or a zombie whose puppet (vt+0x94(0)) is on the ground
    // (category 6: a sleeper), keeps a player sender's (type 0x15) object reference as its
    // attacker (+0x410, OBJ_ObjRefGet), the target 0x10258260 falls back on; the explosive's trigger
    // (+0xD26: BunnyActorSpecials.cpp, which may turn the paf into a kill) and the tank's weak
    // point (+0xE94: [I] not mirrored, no tank in the data; docs/gameplay/zombie_types.md 6.2,
    // 11.1). Then the ActorDetector's 0x10258810: the dispatch (0x10255510) and the detector's
    // learning, not made for a push (0x8002 or 0x8004 bits) while its own puppet is in a push window
    // (+0xA64 ≥ 0), nor a jammer's while her teleport (behaviour 0x50) runs (0x1025DA10)
    const Puppet* firstPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (m_RadarJammer_Enabled || (firstPuppet && firstPuppet->category(kCategoryGround))) {
        Entity* sender = paf.sender.get();  // 0x1025C1C0
        if (sender && sender->type() == kEntityTypePlayer) attacker_ = g_AIFunctionTable->OBJ_ObjRefGet(sender->object);
    }

    const auto* bunnyPuppet = dynamic_cast<const BunnyPuppet*>(enemyPuppet());  // vt+0xA4
    const bool dispatch =
        !(m_RadarJammer_Enabled && isRunning(kBehaviourJammerTeleport)) &&
        !(bunnyPuppet && 0 <= bunnyPuppet->pushedId() &&
          ((paf.type & kPafPushBits1) == kPafPushBits1 || (paf.type & kPafPushBits2) == kPafPushBits2));
    DamageInfo received = paf;  // (the receiver changes the paf it's handed)

    explosiveTrigger(received);
    if (!dispatch) return;
    pafDispatch(received);
    attackerLearn(received);
}

std::unique_ptr<Behaviour> BunnyActor::hitBehaviour(const DamageInfo& paf) {
    // 0x10095BF0
    hitReceived_ = true;
    return Actor::hitBehaviour(paf);  // 0x10254630
}

void BunnyActor::hitAction(const DamageInfo& paf, HitReaction& reaction) {
    // 0x10096850
    reaction.generic = -1;
    reaction.sound = -1;
    bool decapitated = false;
    if (reaction.cut && reaction.dead && reaction.headshot) {
        decapitated = true;

        // 0x10096850: release the hanging body's visual attachment as well as its MOTION constraint.
        const auto& ai = *g_AIFunctionTable;
        if (OBJ* constraint = g_ai_EngineInterface->levelObjectGet(tuning_.constraint)) {
            if (MDF* motion = ai.OBJ_MDFGet(constraint, kMotionClass, 0)) ai.MDF_ControlApplySet(motion, 0);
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
    const bool back = !reaction.front;

    if (!stuck()) {
        if (body) reaction.generic = hitGenericOfLiveZombie(*this, paf, reaction, body, back);
    } else if (reaction.dead) {
        reaction.generic = kGenericStuckDead;
    } else if (1 < reaction.level) {
        reaction.generic = kGenericStuckHeavy;
    } else {
        reaction.generic = kGenericStuckLight;
    }

    hitSound(paf, reaction, decapitated);
}

i32 BunnyActor::meleeComboCategory() const {
    // 0x10096E90
    const Puppet* currentPuppet = puppet_;  // vt+0x94(0)
    if (!currentPuppet || !currentPuppet->category(kCategoryStanding) ||
        currentPuppet->category(kCategoryHitComboLow) || currentPuppet->category(kCategoryHitComboHigh))
        return -1;
    const f32 health = healthOf(false);  // 0x10255200(0)
    const f32 maxLife = maxHealth();  // 0x10255240(0)
    if (!(0.0f < maxLife)) return -1;
    const f32 ratio = health / maxLife;
    if (ratio < m_Melee_HitCombo_PercentLife[0]) return kCategoryHitComboHigh;  // +0xC08
    if (ratio < m_Melee_HitCombo_PercentLife[1]) return kCategoryHitComboLow;  // +0xC0C

    return -1;
}

void BunnyActor::rageHeadshot() {
    // 0x10098340: the speed category's settings (− 1, at least 0)
    const i32 settingsIndex = speedCategory_ - 1 < 0 ? 0 : speedCategory_ - 1;
    const f32 headshotsToEnrage = rageSettings_[settingsIndex].headshotsToEnrage;  // +0xC58 + i × 0x14
    if (0.0f < headshotsToEnrage) rage_ = 1.0f / headshotsToEnrage + rage_;  // +0xE40
}

void BunnyActor::hitRecord(const BehaviourHitReaction& reaction) {
    lastHit_.count++;
    lastHit_.bone = reaction.bone();
    lastHit_.damage = reaction.damageApplied();
    lastHit_.level = reaction.level();
    lastHit_.down = reaction.down();
    lastHit_.headshot = reaction.headshot();
    lastHit_.behaviour = reaction.id();
    lastHit_.generic = reaction.reaction();
    lastHit_.fall = reaction.fall();
    lastHit_.front = reaction.front();
}

// rabbids::BunnyActor's part in the player's finishing blow (docs/gameplay/melee.md 6): its
// m_finishHimCallback (+0x660, an InteractiveCallback of template type 6), set up by the reset,
// offered each frame by the eye-point update, and its five delegates: the test, the last test, the
// begin (the freeze), the use (the zombie's reaction) and the end (the kill).
namespace {
constexpr u32 kHead = 0x07C159A2;  // the Head bone's hash
constexpr i32 kFinishHimGeneric = 0x1000003;

constexpr i32 kActionLongHeadRay = 0x71;  // [I] the action in which the Head's ray goes 1 m down, not 0.5 m
constexpr i32 kStuckTypeUnderShutter = 2;  // BunnyActor::stuckType() 2: under a shutter
constexpr u32 kFinishHimSightQueryMask = 0x800;  // 0x10097AE0: the physics query mask of the sight test
constexpr f32 kFinishHimPointLift = 0.2f;  // 0x1009A930: the callback's point is 0.2 m above the eye / the hit
constexpr f32 kFinishHimHeightTolerance = 0.5f;  // 0x10095720: the height difference the blow allows
constexpr f32 kFinishHimSightLift = 0.5f;  // 0x10097AE0: the sight test's ray starts 0.5 m up
}  // namespace

bool BunnyActor::finishHimOffered() const { return m_finishHimCallback && m_finishHimCallback->enabled(); }

void BunnyActor::finishHimReset() {
    // 0x1009B940's part: the callback's modifier the actor's (+0x680 = +0x20), its object
    // (0x1015E270), its reset (vt+0x10), then its delegates (+0x168..+0x1A8: this and the method).
    // The loot's (+0xE5C, 0x10093150: the object's rabbids::AI_InteractiveObjectCallback).
    loot_ = instanceOf<AI_InteractiveObjectCallback>(object);
    InteractiveCallback& callback = *m_finishHimCallback;
    callback.objectSet(object, modifier);
    callback.reset();
    callback.testSet([this](Player* player) { return finishHimTest(player); });  // 0x10095720
    callback.lastTestSet([this](Player* player) { return finishHimLastTest(player); });  // 0x10097AE0
    callback.beginCheckSet([this](Player*) { return finishHimBegin(); });  // 0x10098AD0
    callback.activationSet([this] { finishHimUse(); });  // 0x10099080
    callback.endSet([this](bool) { finishHimEnd(); });  // 0x100991A0
    finishHimRefresh();  // 0x1009A930, the reset's last call but the health's
}

void BunnyActor::finishHimRefresh() {
    // 0x1009A930's part: the callback's base direction the object's sight (+0x87C = cb+0x21C), its
    // base point the eye 0.2 m up (+0x888 = cb+0x228), its point's height 0 (+0x838 = cb+0x1D8).
    // Offered (+0x701 = cb+0xA1) with the puppet down (not in category 0 or 3, or a stuck zombie
    // (+0xE78) under a shutter, +0xE74 2), alive (+0x1B4 > 0, or vt+0x180), its head on
    // (CharacterVFX's cut set, 0x10266D00), the callback not in use (+0xA0), its death not over
    // (vt+0x18C), +0xE8B and +0xD2E clear, no helmet (+0x4F8 bit 0), and a ray from the Head bone
    // 0.5 m down (1 m in action 0x71) hitting something, the base point then the hit 0.2 m up.
    // (The fake player zombie's parts, +0xE79: not mirrored, never set.)
    InteractiveCallback& callback = *m_finishHimCallback;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
    Gear::Vec3 point = eye();  // vt+0x5C

    point.z = point.z + kFinishHimPointLift;
    callback.pointHeightSet(0.0f);
    callback.baseSet(point, sight);
    bool offered = false;
    if (BaseEnemy_Puppet* enemyBody = body()) {
        offered = (!enemyBody->category(kCategoryStanding) && !enemyBody->category(kCategoryClimbing)) ||
                  (stuck() && stuckType() == kStuckTypeUnderShutter);
        // (ours, co-op: a guest's copy of a zombie the host's states call dead, coop.md 12.23)
        const bool alive = (0.0f < health() || reviving()) && !CoopLink::replicaDead(*this);
        offered = offered && alive && CoopLink::replicaCanFinish(*this);
        offered = offered && !enemyBody->effects().boneCut(kHead);
        offered = offered && !callback.inUse();  // 0x10161CB0

        // vt+0x18C (0x10254EC0): m_DeathDuration (+0x228) within the time since the death (+0x2F4)
        const bool deathOver = this->deathOver();
        const bool decaying = decaying_;  // 0x10095F60
        offered = offered && !deathOver && !decaying && !d2e() && (armoured() & kArmourHead) == 0;
        if (offered) {
            Gear::Vec3 down{0.0f * -0.5f, 0.0f * -0.5f, 1.0f * -0.5f};
            if (enemyBody->actions().action() == kActionLongHeadRay) down = {-0.0f, -0.0f, -1.0f};
            Gear::Vec3 head;
            ai.SKL_GlobalTranslationGet(enemyBody->skeleton(), i64(kHead), &head);  // the actor's +0xE9C
            physics::Interface& physicsInterface = *g_physics_Interface;
            physics::QueryParams* params = physicsInterface.queryParamsNew();
            physics::Ray* ray = physicsInterface.rayNew();

            ray->set(&head, &down);
            params->ignoreObject(enemyBody->object);
            physics::World* world = physicsInterface.worldGet(0);
            ray->commit();
            params->commit();
            physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);
            physicsInterface.queriesRun(0);
            offered = result && result->countGet() != 0;
            if (offered) {
                const physics::CastHit* hit = result->hitGet(0);
                point = hit->position;
                point.z = point.z + kFinishHimPointLift;
                callback.baseSet(point, sight);
            }

            if (result) physicsInterface.resultRelease(result);  // 0x1003C1F0
            physicsInterface.queryParamsRelease(params);
            physicsInterface.rayRelease(ray);
        }
    }

    virucideCallbackRefresh(lootRefresh(point, offered));
    callback.enable(offered);
}

bool BunnyActor::finishHimTest(Player* player) const {
    // 0x10095720: with a player's actor, not in a crouch area's interaction (vt+0x134) and its
    // position within 0.5 m of the zombie's in height (0x1019A150)
    if (!player || !player->actor) return true;
    if (player->actor->inCrouchArea()) return false;
    const f32 playerHeight = player->actor->object->posGet().z;

    return std::fabs(object->posGet().z - playerHeight) <= kFinishHimHeightTolerance;
}

bool BunnyActor::finishHimLastTest(Player* player) const {
    // 0x10097AE0: nothing (query mask 0x800) between the zombie's position 0.5 m up and the
    // player's actor's 0.5 m up (a ray from the one along the difference of their positions)
    if (!player) return true;
    const Gear::Vec3 playerPosition = player->actor ? player->actor->object->posGet() : Gear::Vec3{};  // 0x1019A150
    const Gear::Vec3 zombiePosition = object->posGet();
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();
    physics::Ray* ray = physicsInterface.rayNew();
    const Gear::Vec3 delta{playerPosition.x - zombiePosition.x, playerPosition.y - zombiePosition.y,
                           playerPosition.z - zombiePosition.z};
    const Gear::Vec3 origin{zombiePosition.x, zombiePosition.y, zombiePosition.z + kFinishHimSightLift};

    ray->set(&origin, &delta);
    params->queryMaskSet(kFinishHimSightQueryMask, 0);
    physics::World* world = physicsInterface.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);
    physicsInterface.queriesRun(0);
    const bool hit = result && result->hasHit();  // vt+0x10
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.rayRelease(ray);

    return !hit;
}

bool BunnyActor::finishHimBegin() {
    // 0x10098AD0: the brain frozen (its 0x10096320: state 8, behaviour 0x59), the puppet's soft
    // collision off (vt+0xE0 -> 0x10012C80(0)). Ours (co-op, coop.md 12.23): on a guest the brain and the blow are the host's (told
    // here); the soft collision is let go here too, so the player is pulled onto the head
    if (CoopLink::finishForward(*this, false)) {
        if (BaseEnemy_Puppet* enemyBody = body()) enemyBody->softColGet()->applySet(false);
        return true;
    }

    if (controller_) controller_->finishHimFreeze();
    if (BaseEnemy_Puppet* enemyBody = body()) enemyBody->softColGet()->applySet(false);

    return true;
}

void BunnyActor::finishHimUse() {
    // 0x10099080: with the generic action 0x1000003 in the puppet's category (0x1025BCF0: 439
    // Interaction_FinishHim, 115 crawling), behaviour 0x3E (0x10092E90) plays it once (0x10091DB0:
    // b2, no sound), started directly and let go
    if (CoopLink::guest()) return;  // ours (co-op): the host's zombie plays it, and its action comes with its state

    const Puppet* currentPuppet = puppet();
    if (!currentPuppet || currentPuppet->genericLookup(kFinishHimGeneric) == -1) return;
    std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(kBehaviourPlayGeneric);
    std::unique_ptr<BehaviourPlayGeneric> behaviour;
    if (auto* typed = dynamic_cast<BehaviourPlayGeneric*>(made.get())) {
        made.release();
        behaviour.reset(typed);
    } else {
        behaviour = std::make_unique<BehaviourPlayGeneric>();
    }

    behaviour->configure(kFinishHimGeneric, false, true, -1);
    BehaviourHandle handle;
    startDirect(handle, std::move(behaviour));
}

void BunnyActor::finishHimEnd() {
    // 0x100991A0, the blow's end (the player's behaviour 0x53 over, done or aborted): the head
    // smashed when it's still on (CharacterVFX's cut set, 0x10266D00; the puppet's vt+0x5C(1),
    // 0x100861D0), +0x2C4 cleared; with a player (0x102DB610), a paf of type 0x800000 (it kills
    // outright: 0x1025FDE0) from the first player's actor, straight down, the zombie's health as
    // its damage, at the puppet's position, weapon type 9, one empty record (0x1001D380(0)),
    // through behaviour 9 (the table's or 0x103243DC; 0x10262730(paf, 0): not animated) started
    // directly; then the brain released (0x100990E0)
    BaseEnemy_Puppet* enemyBody = body();
    if (enemyBody && !enemyBody->effects().boneCut(kHead)) enemyBody->effectSignal(1);
    reviveSet(false);
    // Ours (co-op, coop.md 12.23): on a guest the head is smashed here at once, the kill is the host's
    if (CoopLink::finishForward(*this, true)) return;
    Entity* sender = nullptr;
    if (PlayerManager* players = PlayerManager::instance()) {
        for (u32 i = 0; i < kPlayerSlots && !sender; i++) {
            Player* player = players->slot(i);
            if (player && player->state == 0 && player->actor) sender = player->actor;
        }
    }

    if (sender && enemyBody) {
        DamageInfo paf;
        paf.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        paf.type = kPafKillOutright;
        paf.dir = {-0.0f, -0.0f, -1.0f};
        paf.damage = healthOf(false);  // 0x10255200(0)
        paf.impulse = 0.0f;
        paf.pos = enemyBody->object->posGet();
        paf.weaponType = kWeaponTypeBoots;
        paf.sender = sender->handle();
        paf.parts.push_back(DamageInfoBodyPart{});
        std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(kBehaviourHitReactionRagdoll);
        std::unique_ptr<BehaviourHitReactionRagdoll> behaviour;
        if (auto* typed = dynamic_cast<BehaviourHitReactionRagdoll*>(made.get())) {
            made.release();
            behaviour.reset(typed);
        } else {
            behaviour = std::make_unique<BehaviourHitReactionRagdoll>();
        }

        behaviour->initRagdoll(paf, false);
        BehaviourHandle handle;
        startDirect(handle, std::move(behaviour));
    }

    if (controller_) controller_->finishHimRelease();
}

// The former survivor's name tag: rabbids::BunnyActor +0xE7C..+0xE88 and +0xEB4 (docs/gameplay/zombie_actor_fields.md 7).
// The spawner (0x102373B0) stores the survivor's index, score and name; the actor's vt+0x50 tail
// (0x10094640) makes the HUD's tag once and positions it at the zombie's head every frame; the teardown
// (0x10097E10) removes it. Rabbids/UserInterface/Hud/HudLogs.cpp is the HUD's side (and why nothing is drawn in
// the shipped data).
namespace {
constexpr f32 kAboveEye = 0.2f;  // 0x10094640: the tag's point above the zombie's eye
constexpr i32 kLayout = 2;  // 0x10125570's layout: 1280 x 720
constexpr i32 kFrame = 2;  // 0x10096440(2, 1): the tag's movie clip plays from its frame 2
constexpr i64 kDrcView = 2;  // 0x1000E540: the view a HUD on the GamePad's screen draws in
constexpr f32 kSightAnglePi = 3.1415927f;  // 0x10097AB0(π): the line of sight with no angle
}  // namespace

void BunnyActor::gamerTagUpdate(PlayableActor& player, f32 dt) {
    // 0x10094640 from `if (+0xE7A == 0) return`: the HUD's FIRe player must be drawn (vt+0x2C)
    if (!playerZombie_) return;
    Hud* hud = gameHud();
    if (!hud || !g_FIRe_FIRe_Interface || !g_FIRe_FIRe_Interface->playerDrawnGet(hud->firePlayer())) return;

    // Made once: the survivor's name (empty when none), score and whether a network identity is held
    // (0x10097A70: never offline, T93), the element's own movie element made (vt+0x14)
    if (!gamerTag_) {
        const bool identity = false;
        gamerTag_ = hud->gamerTagAdd(gamerTagId_, gamerTagName_, gamerTagScore_, identity,
                                     g_AIFunctionTable->OBJ_ObjRefGet(object));  // 0x1012D2F0
        gamerTag_->elementCreate();
    }

    // The zombie in front of the player (its vector from the player's object along the player's sight)
    const Gear::Vec3 zombie = object->posGet();
    const Gear::Vec3 at = player.object->posGet();
    const Gear::Vec3 sight = player.object->sightGet();
    const f32 ahead = sight.y * (zombie.y - at.y) + sight.x * (zombie.x - at.x) + sight.z * (zombie.z - at.z);
    Player* owner = player.player();
    bool shown = false;

    // ... that it sees (the line of sight with no angle, 0x10097AB0(π)), the player's view known
    if (0.0f < ahead && lineOfSight(player, kSightAnglePi) && owner && owner->view) {
        // Its point at its eye (vt+0x5C), 0.2 above, in the HUD's view (0 or 2, 0x1000E540)
        Gear::Vec3 point = eye();
        point.z += kAboveEye;
        Gear::Vec3 screen{};
        g_AIFunctionTable->CAM_View3Dto2D(hud->hudOnDrc() ? kDrcView : 0, &point, &screen);
        if (0.0f < screen.x && screen.x < 1.0f && 0.0f < screen.y && screen.y < 1.0f) {
            gamerTag_->visibleSet(true);  // 0x10098A80
            gamerTag_->positionSetRatio(screen.x, screen.y, kLayout, false);
            if (!gamerTagShown_) {
                gamerTag_->framePlaySet(kFrame, true);  // 0x10096440
                gamerTagShown_ = true;
            }

            shown = true;
        }
    }

    if (!shown) {
        gamerTagShown_ = false;
        gamerTag_->visibleSet(false);
    }

    gamerTag_->update(dt);  // vt+0x10
}

void BunnyActor::gamerTagRemove() {
    // 0x10097E10: a former survivor's zombie with the first local player (0x102DB610) and the HUD
    if (!playerZombie_) return;
    PlayerManager* players = PlayerManager::instance();
    bool local = false;
    for (u32 i = 0; players && i < kPlayerSlots && !local; i++) {
        const Player* player = players->player(i);
        local = player && player->state == 0 && player->actor;
    }

    Hud* hud = gameHud();
    if (!local || !hud) return;
    hud->gamerTagRemove(gamerTagId_, false);  // 0x1012FBC0
    gamerTag_ = nullptr;
}

namespace {
constexpr i32 kBugOutBag = 0x214;  // the little backpack
constexpr i32 kPistolDiscoveryRank = 0x8F;  // PlayerItemDiscovery.txd: the pistol's first-time line
constexpr i32 kCountMaxFromTemplate = -1;  // Inventory::add takes the item template's maximum
constexpr i32 kLootTypePlayerZombie = 9;  // 0x102373B0: the body's loot type that carries the saved items
constexpr f32 kFakePlayerZombieHealth = 100.0f;  // 0x10098870: the fake John Doe's maximum health
constexpr i32 kBugOutBagBodyPart = 8;  // [I] the Shape_Manager's body part hidden once the bag is taken
}  // namespace

void BunnyActor::playerCorpseSearched() {
    // 0x10099060: the ordinary death hook skips a scripted dead stance (+0xE8A).
    // Opening/closing its loot instead retires that former survivor's saved record.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::damageDone(Actor*, f32, bool) {
    // 0x10097F00: the three arguments are ignored; the same two actor flags gate retirement.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::pafBatchEnd(f32) {
    // 0x100974E0: retire an already-dead survivor after receiving a PAF as well as after a search.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::playerZombieKilled() {
    // 0x10098600. Offline actors have no network identity (+0xC98..+0xCA0 are -1, T93).
    if (playerZombieKilled_) return;
    playerZombieKilled_ = true;
    const GameFlow* flow = GameFlow::instance();
    if (!playerZombie_ || (flow && flow->lifeEnded())) return;
    if (Universe* universe = Universe::instance()) universe->saves().lastZombieClear();
    if (DRCManager* drc = DRCManager::instance())
        if (APPMacroMap* map = drc->macroMap()) map->zombiePlaceSet(true);
}

void BunnyActor::playerZombieRecordSet(bool fake, const std::vector<PlayerZombieLootItem>& items, i32 id, i32 score,
                                       const std::string& name) {
    // 0x102373B0: the fake John Doe takes 0x10098870's 100-health stuck-zombie path; the body's
    // loot (0x10093150) becomes type 9 with the saved item/count pairs (0x10178170(items, player 0,
    // the fake, the identity's flag): the flag set when the bunny's +0xC98 & +0xC9C and +0xCA0
    // aren't −1, which turns a weapon into its ammunition; [I] those fields aren't mirrored, −1, so
    // the weapons stay (T93)
    playerZombie_ = true;  // +0xE7A, on both paths
    gamerTagId_ = id;  // +0xE7C
    gamerTagScore_ = score;  // +0xE80
    gamerTagName_ = name;  // +0xE84
    fakePlayerZombie_ = fake;
    if (fake) {
        stuckSet(true, 1);

        // 0x10098870: the maximum health 100, the health that × the difficulty's coefficient
        maxHealth_ = kFakePlayerZombieHealth;
        healthSet(healthCoefficient() * maxHealth_, false, true);
    }

    if (AI_InteractiveObjectCallback* lootCallback = instanceOf<AI_InteractiveObjectCallback>(object)) {
        std::vector<AI_InteractiveObjectCallback::Saved> saved;
        for (const PlayerZombieLootItem& item : items) saved.push_back({item.type, item.count});
        lootCallback->lootTypeSet(kLootTypePlayerZombie);
        lootCallback->load(saved, 0, fake, false);
    }
}

i32 BunnyActor::playerZombieLootTake() {
    // Capture the whole handoff before removing any entries. Co-op always grants
    // to the local survivor, even if a remote actor becomes available first.
    if (CoopLink::active() && fakePlayerZombie()) {
        auto* loot = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object);
        std::vector<CoopLink::BagItem> items;
        for (i32 i = 0; loot && i < loot->entryCount(); ++i) {
            const auto item = loot->item(i);
            if (item.type >= 0 && item.count != 0) items.push_back({item.type, item.count});
        }
        if (items.empty()) return 0;
        CoopLink::bagTaken(items, true);
        playerZombieLootEmpty();
        return i32(items.size());
    }

    // 0x10097C80: John Doe's bug-out bag (0x214) and every entry of his loot given to the first game
    // player's actor (0x102DB610(…, 4): a player of state 0 with an actor), whose inventory adds each
    // (0x100DC1E0 -> Inventory 0x1024A1C0(type, count, countMax, 1): the item seen with its notice, so
    // the Prepper's first-time line for it) and taken out of the loot (0x10178060(0)). The puppet's
    // class-0x45 Shape_Manager (0x100717C0) hides body part 8 via 0x1027B7F0(8, 0). After the bag, the
    // dialogue manager is told to skip the next play of rank 0x8F once (+0xEC, 0x10097CD7: the pistol's
    // line of PlayerItemDiscovery.txd, which the entries' pistol would start). The tools' handover of
    // a real former survivor's loot (--loot-zombie) takes the same path
    if (Puppet* bodyPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr)
        if (bodyPuppet->object)
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(bodyPuppet->object))
                shapes->partsShow(kBugOutBagBodyPart, false);
    PlayerManager* players = PlayerManager::instance();
    const PlayableActor* firstActor = nullptr;
    for (u32 i = 0; players && i < kPlayerSlots && !firstActor; i++) {
        const Player* player = players->player(i);
        if (player && player->state == 0 && player->actor) firstActor = player->actor;
    }

    Inventory* inventory = firstActor ? firstActor->inventory() : nullptr;
    if (!inventory) return 0;
    i32 taken = inventory->add(kBugOutBag, 1, 1, true);
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->skipRankSet(kPistolDiscoveryRank);
    std::vector<CoopLink::BagItem> given;  // ours (co-op): what the others are given too
    if (AI_InteractiveObjectCallback* lootCallback = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object))
        for (i32 remaining = lootCallback->entryCount(); remaining != 0; remaining--) {
            const AI_InteractiveObjectCallback::Item item = lootCallback->item(0);
            if (item.type >= 0 && item.count != 0) {
                taken += inventory->add(item.type, item.count, kCountMaxFromTemplate, true);
                given.push_back({item.type, item.count});
            }
            lootCallback->remove(0);
        }
    CoopLink::bagTaken(given, false);  // ours (co-op, coop.md 12.45)

    return taken;
}

void BunnyActor::playerZombieLootEmpty() {
    // Ours (co-op): what the take leaves (0x10097C80): the bag's body part hidden and the loot's entries gone
    if (Puppet* bodyPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr)
        if (bodyPuppet->object)
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(bodyPuppet->object))
                shapes->partsShow(kBugOutBagBodyPart, false);
    if (AI_InteractiveObjectCallback* lootCallback = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object))
        while (lootCallback->entryCount() != 0) lootCallback->remove(0);
}

}  // namespace Rabbids
