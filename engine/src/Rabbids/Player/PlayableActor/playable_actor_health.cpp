// rabbids::PlayableActor's health: what it receives (vt+0x160, 0x100E16D0), the heartbeat and the
// fall's damage of its frame (0x100DB340), its death's start (vt+0x1A8, 0x100DD790).
// docs/gameplay/melee.md 7; docs/player.md, Heartbeat.

#include "Rabbids/Behaviours/behaviour_death.h"
#include "Rabbids/Behaviours/Player/behaviour_player_hit_explosion.h"
#include "Rabbids/Behaviours/Player/behaviour_player_hit_third.h"
#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Puppet/human_puppet.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr i32 kHeartbeat = 0x22;     // 34 MC_Fol_HeartBeat_NoMoreLife (the effects kit)
constexpr i32 kEffectsKit = 0;
constexpr u32 kFallType = 0x400000;  // the fall's paf type
constexpr f32 kHitIndicatorTime = 2.0f;  // 0x100E187A: the seconds a hit's mark stays
}  // namespace

void PlayableActor::heartbeat() {
    // 0x100DB340's start: dead, or health / max (0x10255200, 0x10255240) at 0.2 or more: the list
    // stopped when it holds an item (0x1025C080); otherwise, when it holds none, item 34 into it
    // (vt+0x98). The player's play time at slot +0x448 counts only while alive.
    if (player_ && 0.0f < healthOf(false)) player_->playTime += g_AIFunctionTable->TIME_GetDT();
    if (healthOf(false) <= 0.0f || 0.2f <= healthOf(false) * (1.0f / maxHealth())) {
        if (-1 < heartbeat_.item) soundListStop(heartbeat_);
        return;
    }

    if (heartbeat_.item < 0) playSound(kHeartbeat, heartbeat_, -1, -1, kEffectsKit);
}

void PlayableActor::refill() {
    // 0x1001E290 (the same body as the script method 0x10021F30's on the local player)
    healthSet(maxHealth(), false, false);  // vt+0xE0(0x10255240(0), 0, 0)
    battery_ = 99.0f;                      // +0xEC0
    torchCountSet(99);                     // 0x100E2650 (99.0 truncated)
}

f32 PlayableActor::fallDamageOf(f32 height) const {
    // 0x100E77D0: the curve's damage; none in the protected state (0x101242B0: m_CheatMode_God or the
    // first-person puppet ignoring pafs); with m_CheatMode_Buddha (+0x106C) at most the health less 1
    if (height < 0.0f) height = 0.0f;
    const f32 damage = evalCurve(m_Fall_DamageFromHeight, height, 0.0f);  // 0x10011490
    if (cheatProtected(puppet_ ? puppet()->puppetOfKind(0) : nullptr)) return 0.0f;
    if (cheatBuddha()) {
        const f32 spare = std::max(healthOf(false) - 1.0f, 0.0f);  // 0x10255200(0)
        if (spare - damage < 0.0f) return spare;
    }

    return damage;
}

f32 PlayableActor::ladderGrabFallDamage(f32 bottomZ) const {
    // 0x100A4800: multiply the puppet's world Z before subtracting the ladder's Z.
    return puppet() ? fallDamageOf(fallHeightFactorInGrab_ * puppet()->position().z - bottomZ) : 0.0f;
}

bool PlayableActor::fatalFall() const {
    // 0x100E7BF0, then 0x100ED9B0: no ground contact, minimum drop, damage >= current health.
    if (!puppet() || puppet()->onGround()) return false;
    const f32 height = fallReference_ - object->posGet().z;
    return m_Fall_ToDeathMinHeight <= height && healthOf(false) <= fallDamageOf(height);
}

void PlayableActor::fallDamage() {
    // 0x100DB340, after the landing: on the ground (vt+0xCC: the puppet's vt+0x164), the damage of
    // the height fallen since the reference (+0x304), when above 0.0001, as a paf of type 0x400000
    // from no one, up (DAT_1035C0E8), at the actor's position, to the rank-0 modifier (0x10010780) of
    // the actor's puppet's kind 0 (vt+0x94(0): the puppet itself, the third person's while it's
    // swapped in)
    if (!puppet_ || !puppet()->onGround()) return;
    const f32 d = fallDamageOf(fallReference_ - object->posGet().z);
    if (!(0.0001f < d)) return;
    const Puppet* first = puppet()->puppetOfKind(0);
    MDF* target = first ? g_AIFunctionTable->OBJ_MdfByRankGet(first->object, 0) : nullptr;
    pafMessageSend(target, kFallType, {0.0f, 0.0f, 1.0f}, d, 0.0f, nullptr, object->posGet(), -1, 0, 0,
                   DamageInfoBodyPart{}, nullptr);
}

f32 PlayableActor::hitMoveTime() const {
    // 0x100DF5E0
    return m_Hit_MoveAnim ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(m_Hit_MoveAnim) : 0.0f;
}

f32 PlayableActor::hitMoveSpeed(f32 t) const {
    // 0x100DF610
    return m_Hit_MoveAnim ? g_AIFunctionTable->MTH_FloatCurve(m_Hit_MoveAnim, t) : 0.0f;
}

void PlayableActor::pafReceive(const DamageInfo& paf) {
    // 0x100E16D0. Immune (0x10273FC0): the actor's puppet's kind 0 (vt+0x94(0), either person's)
    if (paf.type == 0x101) return;
    if (const Puppet* first = puppet_ ? puppet()->puppetOfKind(0) : nullptr; first && first->pafImmune()) return;
    if (!(0.0f < m_Health)) return;

    // The spitter's puddle's paf (0x10002) while the spit's slime is on the view (+0xF74)
    if (paf.type == 0x10002 && g_AIFunctionTable->SCR_ObjRefResolve(spitScreenFx_)) return;
    if (!(paf.type & 0x200000)) {
        // With a third-person puppet (vt+0x94(2): an interaction's, the backpack's kneel), 7
        // (0x100D86A0), whose start ends a running interaction; without one, 8 (0x100D8740), or
        // 0x57 for 0x8020 / 0x1000, an explosion's knock-back (0x100D86F0; the table's factory
        // 0x1000DB40 makes the same class)
        std::unique_ptr<BehaviourHit> b;
        if (puppet_ && puppet()->puppetOfKind(2))
            b = std::make_unique<BehaviourPlayerHitThird>();
        else if (paf.type != 0x8020 && !(paf.type & 0x1000))
            b = std::make_unique<BehaviourPlayerHit>();
        else
            b = std::make_unique<BehaviourPlayerHitExplosion>();
        if (b) {
            // 0x100E26C0 -> 0x10262550 (damage, impulse, type, kill 0, animate 1, pos, dir, weapon type,
            // sender), then +0x78 = 0x100000
            b->init(paf.damage, paf.impulse, paf.type, false, true, paf.pos, paf.dir, paf.weaponType, paf.sender);
            BehaviourHandle h;
            startDirect(h, std::move(b));  // 0x10253F60
        }

        // The hit indicator, 0x100DF6C0(the paf's position, 2.0): the newest of 8 kept at +0xD58,
        // which 0x100DF7B0 shows. Type 0x10001: the spit's slime on the view (0x100E2DF0);
        // otherwise the paf's +0x2C clear: the hit screen's time (+0xD74) up to
        // m_HitScreen_Duration (2 s); set: the vomit screen's (+0xD78 up to m_VomitoScreen_Duration,
        // and +0x32C = 1)
        hitIndicatorAdd(paf.pos, kHitIndicatorTime);
        if (paf.type == 0x10001) {
            spitScreen();
        } else if (paf.f2C == 0) {
            if (hitScreenTimer_ < m_HitScreen_Duration) hitScreenTimer_ = m_HitScreen_Duration;
        } else {
            vomiting_ = true;
            if (vomitTimer_ < m_VomitoScreen_Duration) vomitTimer_ = m_VomitoScreen_Duration;
        }
    }

    {
        // 0x100E16D0: the hit's camera action, channel 1, no duplicate-channel suppression.
#pragma clang fp contract(off)
        i32 shake = 6;
        if (!(paf.type & 0x200000)) {
            shake = 10;
            if (!(paf.type & 0x1000)) {
                Entity* sender = paf.sender.get();
                if (sender && sender->type() == 0xC) {
                    shake = 7;
                } else {
                    const core::Vec3 sight = object->sightGet();
                    const f32 dot = sight.y * paf.dir.y + paf.dir.x * sight.x + sight.z * paf.dir.z;
                    if (dot <= -0.7f)
                        shake = 2;
                    else if (0.7f <= dot)
                        shake = 1;
                    else {
                        const core::Vec3 x = object->xAxisGet();
                        const f32 side = paf.dir.y * x.y + paf.dir.x * x.x + paf.dir.z * x.z;
                        shake = side <= 0.0f ? 4 : 3;
                    }
                }
            }
        }

        shakeAdd(shake, 1, -2.0f, false);
    }

    if (paf.type & 0x200) burnTime_ = 3.0f; // 0x100E19C1
}

std::unique_ptr<Behaviour> PlayableActor::deathBehaviour() {
    // 0x1019AF50 with the player's table: its slot 2's factory (0x1000D9D0)
    return behaviourCreate(2);
}

void PlayableActor::deathStart() {
    // 0x100DD790. The camera's
    // death flag (0x10191E10(1) on +0xBC4: the death's sound); the player manager's HUD flags and
    // the HUD's part (hudDeath); +0xCA0 cleared; the death action by what the puppet plays (+0xE8),
    // the camera to its mode 2 for the crunches, the falls into water and the crouch deaths
    // (0x10193630(0), before the action)
    // 0x100DD790 -> 0x1019F8B0: single-player death is posted before the death action.
    if (GameFlow* flow = GameFlow::instance(); flow && !(flow->flags() & GameFlow::kFlagMultiplayer)) flow->post(0x15);
    if (camera_) camera_->deadSet(true);
    hudDeath();
    HumanPuppet* p = puppet();
    if (!p) return;
    const i32 a = p->actions().action();
    i32 death = 2;
    bool attached = true;

    switch (a) {
        case 0xF2:
        case 0x13B:
            death = 4;
            break;
        case 10:
            death = p->inDeepWater() ? 0xC : 8;
            break;  // (0x10273F60 != 0) * 4 + 8
        case 0xEE:
        case 0xEF:
        case 0xF5:
        case 0xF6:
        case 0xF7:
        case 0xF8:
        case 0x1AC:
            death = 3;
            break;
        case 0xF3:
            death = 6;
            break;
        case 0xF4:
            death = 5;
            break;
        default:
            // (the game flow's +0xF4 off: +0xCA1 = 1.) +0xC94 ([I] its writer, 0x100DD700, isn't
            // traced: 0): 7; in water deeper than 0.1 (0x10273F90): 11, or 12 killed by a fall
            // (+0x358 & 0x400000); else 2, or 9 killed by a fall
            if (p->waterDepthOver(0.1f))
                death = (killedBy() & 0x400000) ? 0xC : 0xB;
            else if (killedBy() & 0x400000)
                death = 9;
            attached = false;

            break;
    }

    if (attached && camera_) camera_->thirdPersonRequest(0);
    p->playAction(death, false, false, 0);  // 0x1025BF60(a, 0, 0)

    // (The puppet's vt+0xE0(6, 0): [I] not traced.) View mode 2 over 0.2 s (vt+0x1C8).
    p->viewModeSet(2, 0.2f);

    // The held weapon's vt+0x15C is empty (0x101FFEF0). The authored action signal 1012
    // handles lowering in HumanPuppet::humanSignals. Last, the HUD's active text sent with
    // `visible` 2 (0x1012EEE0(0, 0); with the game flags' bit 6, 0x1012E530(0, "", −1) first)
    if (Hud* h = gameHud()) h->activeTextSend(0, false);
}

void PlayableActor::deadUpdate(f32 dt) {
    // 0x100DDCC0's first part
    if (!deathDialogPending_) return;
    deathDialogTimer_ -= dt;
    if (deathDialogTimer_ > 0.0f) return;
    deathDialogPending_ = false;

    // (Universe +0x10CC: the game flow, its +0xA8 the map; 0x68 the Nightmare's)
    if (const GameFlow* flow = GameFlow::instance(); flow && flow->mapId() == 0x68) return;
    if (AIManager* m = AIManager::instance())
        if (ScoreManager* score = m->score()) score->deathDialog();
}

}  // namespace rabbids
