#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Abi/AiFunctionTable.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"

// BunnyActorDamage (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_actor_damage.cpp             (no class of its own)
//   bunny_actor_finish_him.cpp         (no class of its own)
//   bunny_actor_gamer_tag.cpp          (no class of its own)
//   bunny_actor_player_zombie.cpp      (no class of its own)

namespace Rabbids {

// rabbids::BunnyActor's damage: what a zombie does with a paf (vt+0x160, 0x10097F20), the hit
// behaviour it picks (vt+0x120, 0x10095BF0), the reaction a hit plays (vt+0x140, 0x10096850), the
// melee combo's stance (0x10096E90) and a headshot's rage (0x10098340). docs/gameplay/melee.md 5.3.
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
    // (+0xD26: BunnyActorSpecials.cpp, which may turn the paf into a kill) and the tank's weak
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

// rabbids::BunnyActor's part in the player's finishing blow (docs/gameplay/melee.md 6): its
// m_finishHimCallback (+0x660, an InteractiveCallback of template type 6), set up by the reset,
// offered each frame by the eye-point update, and its five delegates: the test, the last test, the
// begin (the freeze), the use (the zombie's reaction) and the end (the kill).
namespace {
constexpr u32 kHead = 0x07C159A2;
constexpr i32 kFinishHimGeneric = 0x1000003;
}  // namespace

bool BunnyActor::finishHimOffered() const { return m_finishHimCallback && m_finishHimCallback->enabled(); }

void BunnyActor::finishHimReset() {
    // 0x1009B940's part: the callback's modifier the actor's (+0x680 = +0x20), its object
    // (0x1015E270), its reset (vt+0x10), then its delegates (+0x168..+0x1A8: this and the method).
    // The loot's (+0xE5C, 0x10093150: the object's rabbids::AI_InteractiveObjectCallback).
    loot_ = instanceOf<AI_InteractiveObjectCallback>(object);
    InteractiveCallback& cb = *m_finishHimCallback;
    cb.objectSet(object, modifier);
    cb.reset();
    cb.testSet([this](Player* p) { return finishHimTest(p); });          // 0x10095720
    cb.lastTestSet([this](Player* p) { return finishHimLastTest(p); });  // 0x10097AE0
    cb.beginCheckSet([this](Player*) { return finishHimBegin(); });      // 0x10098AD0
    cb.activationSet([this] { finishHimUse(); });                          // 0x10099080
    cb.endSet([this](bool) { finishHimEnd(); });                            // 0x100991A0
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
    InteractiveCallback& cb = *m_finishHimCallback;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
    Gear::Vec3 point = eye();                          // vt+0x5C

    point.z = point.z + 0.2f;
    cb.pointHeightSet(0.0f);
    cb.baseSet(point, sight);
    bool on = false;
    if (BaseEnemy_Puppet* p = body()) {
        on = (!p->category(0) && !p->category(3)) || (stuck() && stuckType() == 2);
        const bool alive = 0.0f < health() || reviving();
        on = on && alive;
        on = on && !p->effects().boneCut(kHead);
        on = on && !cb.inUse();  // 0x10161CB0

        // vt+0x18C (0x10254EC0): m_DeathDuration (+0x228) within the time since the death (+0x2F4)
        const bool deathOver = this->deathOver();
        const bool e8b = decaying_; // 0x10095F60
        on = on && !deathOver && !e8b && !d2e() && (armoured() & 1) == 0;
        if (on) {
            Gear::Vec3 down{0.0f * -0.5f, 0.0f * -0.5f, 1.0f * -0.5f};
            if (p->actions().action() == 0x71) down = {-0.0f, -0.0f, -1.0f};
            Gear::Vec3 head;
            ai.SKL_GlobalTranslationGet(p->skeleton(), i64(kHead), &head);  // the actor's +0xE9C
            physics::Interface& phys = *g_physics_Interface;
            physics::QueryParams* params = phys.queryParamsNew();
            physics::Ray* ray = phys.rayNew();

            ray->set(&head, &down);
            params->ignoreObject(p->object);
            physics::World* world = phys.worldGet(0);
            ray->commit();
            params->commit();
            physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
            phys.queriesRun(0);
            on = result && result->countGet() != 0;
            if (on) {
                const physics::CastHit* hit = result->hitGet(0);
                point = hit->position;
                point.z = point.z + 0.2f;
                cb.baseSet(point, sight);
            }

            if (result) phys.resultRelease(result);  // 0x1003C1F0
            phys.queryParamsRelease(params);
            phys.rayRelease(ray);
        }
    }

    virucideCallbackRefresh(lootRefresh(point, on));
    cb.enable(on);
}

bool BunnyActor::finishHimTest(Player* player) const {
    // 0x10095720: with a player's actor, not in a crouch area's interaction (vt+0x134) and its
    // position within 0.5 m of the zombie's in height (0x1019A150)
    if (!player || !player->actor) return true;
    if (player->actor->inCrouchArea()) return false;
    const f32 pz = player->actor->object->posGet().z;

    return std::fabs(object->posGet().z - pz) <= 0.5f;
}

bool BunnyActor::finishHimLastTest(Player* player) const {
    // 0x10097AE0: nothing (query mask 0x800) between the zombie's position 0.5 m up and the
    // player's actor's 0.5 m up (a ray from the one along the difference of their positions)
    if (!player) return true;
    const Gear::Vec3 P = player->actor ? player->actor->object->posGet() : Gear::Vec3{};  // 0x1019A150
    const Gear::Vec3 Z = object->posGet();
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();
    const Gear::Vec3 delta{P.x - Z.x, P.y - Z.y, P.z - Z.z};
    const Gear::Vec3 origin{Z.x, Z.y, Z.z + 0.5f};

    ray->set(&origin, &delta);
    params->queryMaskSet(0x800, 0);
    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);
    const bool hit = result && result->hasHit();  // vt+0x10
    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);

    return !hit;
}

bool BunnyActor::finishHimBegin() {
    // 0x10098AD0: the brain frozen (its 0x10096320: state 8, behaviour 0x59), the puppet's soft
    // collision off (vt+0xE0 -> 0x10012C80(0))
    if (controller_) controller_->finishHimFreeze();
    if (BaseEnemy_Puppet* p = body()) p->softColGet()->applySet(false);

    return true;
}

void BunnyActor::finishHimUse() {
    // 0x10099080: with the generic action 0x1000003 in the puppet's category (0x1025BCF0: 439
    // Interaction_FinishHim, 115 crawling), behaviour 0x3E (0x10092E90) plays it once (0x10091DB0:
    // b2, no sound), started directly and let go
    const Puppet* p = puppet();
    if (!p || p->genericLookup(kFinishHimGeneric) == -1) return;
    std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(0x3E);
    std::unique_ptr<BehaviourPlayGeneric> b;
    if (auto* t = dynamic_cast<BehaviourPlayGeneric*>(made.get())) {
        made.release();
        b.reset(t);
    } else {
        b = std::make_unique<BehaviourPlayGeneric>();
    }

    b->configure(kFinishHimGeneric, false, true, -1);
    BehaviourHandle h;
    startDirect(h, std::move(b));
}

void BunnyActor::finishHimEnd() {
    // 0x100991A0, the blow's end (the player's behaviour 0x53 over, done or aborted): the head
    // smashed when it's still on (CharacterVFX's cut set, 0x10266D00; the puppet's vt+0x5C(1),
    // 0x100861D0), +0x2C4 cleared; with a player (0x102DB610), a paf of type 0x800000 (it kills
    // outright: 0x1025FDE0) from the first player's actor, straight down, the zombie's health as
    // its damage, at the puppet's position, weapon type 9, one empty record (0x1001D380(0)),
    // through behaviour 9 (the table's or 0x103243DC; 0x10262730(paf, 0): not animated) started
    // directly; then the brain released (0x100990E0)
    BaseEnemy_Puppet* p = body();
    if (p && !p->effects().boneCut(kHead)) p->effectSignal(1);
    reviveSet(false);
    Entity* sender = nullptr;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && !sender; i++)
            if (Player* pl = pm->slot(i); pl && pl->state == 0 && pl->actor) sender = pl->actor;

    if (sender && p) {
        DamageInfo paf;
        paf.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        paf.type = 0x800000;
        paf.dir = {-0.0f, -0.0f, -1.0f};
        paf.damage = healthOf(false);  // 0x10255200(0)
        paf.impulse = 0.0f;
        paf.pos = p->object->posGet();
        paf.weaponType = 9;
        paf.sender = sender->handle();
        paf.parts.push_back(DamageInfoBodyPart{});
        std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(9);
        std::unique_ptr<BehaviourHitReactionRagdoll> b;
        if (auto* t = dynamic_cast<BehaviourHitReactionRagdoll*>(made.get())) {
            made.release();
            b.reset(t);
        } else {
            b = std::make_unique<BehaviourHitReactionRagdoll>();
        }

        b->initRagdoll(paf, false);
        BehaviourHandle h;
        startDirect(h, std::move(b));
    }

    if (controller_) controller_->finishHimRelease();
}

// The former survivor's name tag: rabbids::BunnyActor +0xE7C..+0xE88 and +0xEB4 (docs/gameplay/zombie_actor_fields.md 7).
// The spawner (0x102373B0) stores the survivor's index, score and name; the actor's vt+0x50 tail
// (0x10094640) makes the HUD's tag once and positions it at the zombie's head every frame; the teardown
// (0x10097E10) removes it. Rabbids/UserInterface/Hud/hud_gamertag.cpp is the HUD's side (and why nothing is drawn in
// the shipped data).
namespace {
constexpr f32 kAboveEye = 0.2f;  // 0x10094640: the tag's point above the zombie's eye
constexpr i32 kLayout = 2;  // 0x10125570's layout: 1280 x 720
constexpr i32 kFrame = 2;  // 0x10096440(2, 1): the tag's movie clip plays from its frame 2
constexpr i64 kDrcView = 2;  // 0x1000E540: the view a HUD on the GamePad's screen draws in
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
    if (0.0f < ahead && lineOfSight(player, 3.1415927f) && owner && owner->view) {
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
    for (u32 i = 0; players && i < 4 && !local; i++) {
        const Player* p = players->player(i);
        local = p && p->state == 0 && p->actor;
    }

    Hud* hud = gameHud();
    if (!local || !hud) return;
    hud->gamerTagRemove(gamerTagId_, false);  // 0x1012FBC0
    gamerTag_ = nullptr;
}

namespace {
constexpr i32 kBugOutBag = 0x214;             // the little backpack
constexpr i32 kPistolDiscoveryRank = 0x8F;    // PlayerItemDiscovery.txd: the pistol's first-time line
constexpr i32 kCountMaxFromTemplate = -1;     // Inventory::add takes the item template's maximum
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
    gamerTagId_ = id;      // +0xE7C
    gamerTagScore_ = score;  // +0xE80
    gamerTagName_ = name;    // +0xE84
    fakePlayerZombie_ = fake;
    if (fake) {
        stuckSet(true, 1);

        // 0x10098870: the maximum health 100, the health that × the difficulty's coefficient
        maxHealth_ = 100.0f;
        healthSet(healthCoefficient() * maxHealth_, false, true);
    }

    if (AI_InteractiveObjectCallback* c = instanceOf<AI_InteractiveObjectCallback>(object)) {
        std::vector<AI_InteractiveObjectCallback::Saved> saved;
        for (const PlayerZombieLootItem& item : items) saved.push_back({item.type, item.count});
        c->lootTypeSet(9);
        c->load(saved, 0, fake, false);
    }
}

i32 BunnyActor::playerZombieLootTake() {
    // 0x10097C80: John Doe's bug-out bag (0x214) and every entry of his loot given to the first game
    // player's actor (0x102DB610(…, 4): a player of state 0 with an actor), whose inventory adds each
    // (0x100DC1E0 -> Inventory 0x1024A1C0(type, count, countMax, 1): the item seen with its notice, so
    // the Prepper's first-time line for it) and taken out of the loot (0x10178060(0)). The puppet's
    // class-0x45 Shape_Manager (0x100717C0) hides body part 8 via 0x1027B7F0(8, 0). After the bag, the
    // dialogue manager is told to skip the next play of rank 0x8F once (+0xEC, 0x10097CD7: the pistol's
    // line of PlayerItemDiscovery.txd, which the entries' pistol would start). The tools' handover of
    // a real former survivor's loot (--loot-zombie) takes the same path
    if (Puppet* body = puppet_ ? puppet_->puppetOfKind(0) : nullptr)
        if (body->object)
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(8, false);
    PlayerManager* players = PlayerManager::instance();
    const PlayableActor* first = nullptr;
    for (u32 i = 0; players && i < 4 && !first; i++) {
        const Player* player = players->player(i);
        if (player && player->state == 0 && player->actor) first = player->actor;
    }

    Inventory* inventory = first ? first->inventory() : nullptr;
    if (!inventory) return 0;
    i32 taken = inventory->add(kBugOutBag, 1, 1, true);
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->skipRankSet(kPistolDiscoveryRank);
    if (AI_InteractiveObjectCallback* c = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object))
        for (i32 n = c->entryCount(); n != 0; n--) {
            const AI_InteractiveObjectCallback::Item item = c->item(0);
            if (item.type >= 0 && item.count != 0)
                taken += inventory->add(item.type, item.count, kCountMaxFromTemplate, true);
            c->remove(0);
        }

    return taken;
}

}  // namespace Rabbids
