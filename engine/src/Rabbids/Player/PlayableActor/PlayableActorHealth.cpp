#include <algorithm>
#include <cmath>

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Behaviours/DeathBehaviours.h"
#include "Rabbids/Behaviours/Player/PlayerHit.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"

// PlayableActorHealth (source): everything that happens to rabbids::PlayableActor when it is hurt, and
// the screen and camera effects that show it. In file order, the members of PlayableActor that are:
//   - the health: the heartbeat, the refill, the fall's damage, the paf received (vt+0x160, 0x100E16D0)
//     and the death's start (vt+0x1A8, 0x100DD790) (docs/gameplay/melee.md 7, docs/player.md, Heartbeat);
//   - the blood of a close headshot, on the camera and on the arms and weapon (docs/gameplay/gore.md 8.1);
//   - the hit indicators and the vomit screen (docs/player.md, The hit indicators);
//   - the spit screen (docs/gameplay/zombie_types.md 5.3) and the water screen (docs/gameplay/water.md 4);
//   - the camera's shakes (0x100E31B0 / 0x100E34D0; docs/player.md, Shakes).
// Each part keeps its own comments, addresses and markers. The file has no class of its own, so no slot id.
// Was: playable_actor_health.cpp, playable_actor_blood.cpp, playable_actor_hit_indicators.cpp,
// playable_actor_spit_screen.cpp, playable_actor_water_screen.cpp, playable_actor_shakes.cpp

namespace Rabbids {

namespace {

// The health part: the heartbeat's sound, the heartbeat's threshold, the refill and the fall
constexpr i32 kHeartbeat = 0x22;         // 34 MC_Fol_HeartBeat_NoMoreLife (the effects kit)
constexpr i32 kEffectsKit = 0;
constexpr f32 kLowHealthRatio = 0.2f;    // 0x100DB340: at this health / max or more, no heartbeat
constexpr f32 kRefillBattery = 99.0f;    // 0x1001E290: +0xEC0
constexpr i32 kRefillTorches = 99;       // 0x100E2650 (99.0 truncated)
constexpr f32 kMinFallDamage = 0.0001f;  // 0x100DB340: the damage over which the fall sends its paf
constexpr u32 kFallType = 0x400000;      // the fall's paf type

// The paf types and type bits this file tests (0x100E16D0; docs/gameplay/melee.md 7)
constexpr u32 kPafTypeIgnored = 0x101;    // received by nobody (the pistol's impact: Effect_BaseMerged.h)
constexpr u32 kPafTypeSpitSlime = 0x10001;   // the spitter's spit: the slime on the view (0x100E2DF0)
constexpr u32 kPafTypeSpitPuddle = 0x10002;  // the spitter's puddle
constexpr u32 kPafTypeKick = 0x8020;      // a kick: the hit's explosion variant, as 0x1000
constexpr u32 kPafBitExplosion = 0x1000;  // an explosion's paf (its knock-back hit, the shake 10)
constexpr u32 kPafBitScream = 0x200000;   // the screamer's: no hit behaviour, indicator or hit screen
constexpr u32 kPafBitBurn = 0x200;        // 0x100E19C1: starts the burn timer
constexpr f32 kBurnTime = 3.0f;           // 0x100E19C1: +0xF80 as seconds

constexpr f32 kHitIndicatorTime = 2.0f;  // 0x100E187A: the seconds a hit's mark stays

// The death's start (0x100DD790): the puppet's actions it tells apart and the death action it plays for each.
// [I] The actions' names are not traced: named by the death they give.
constexpr i32 kFlowEventPlayerDeath = 0x15;  // [I] the game flow's event posted by the single-player death (0x1019F8B0)
constexpr i32 kActionToDeath4A = 0xF2;
constexpr i32 kActionToDeath4B = 0x13B;
constexpr i32 kActionToDeath8Or12 = 10;
constexpr i32 kActionToDeath3A = 0xEE;
constexpr i32 kActionToDeath3B = 0xEF;
constexpr i32 kActionToDeath3C = 0xF5;
constexpr i32 kActionToDeath3D = 0xF6;
constexpr i32 kActionToDeath3E = 0xF7;
constexpr i32 kActionToDeath3F = 0xF8;
constexpr i32 kActionToDeath3G = 0x1AC;
constexpr i32 kActionToDeath6 = 0xF3;
constexpr i32 kActionToDeath5 = 0xF4;
constexpr i32 kDeathAction2 = 2;  // [I] the death actions (the puppet's action ids), named by their number
constexpr i32 kDeathAction3 = 3;
constexpr i32 kDeathAction4 = 4;
constexpr i32 kDeathAction5 = 5;
constexpr i32 kDeathAction6 = 6;
constexpr i32 kDeathAction8 = 8;
constexpr i32 kDeathAction9 = 9;
constexpr i32 kDeathAction11 = 0xB;
constexpr i32 kDeathAction12 = 0xC;
constexpr f32 kDeathWaterDepth = 0.1f;  // 0x10273F90: the water deeper than this on the puppet
constexpr i32 kDeathViewMode = 2;  // the view mode the death asks of the puppet (vt+0x1C8)
constexpr f32 kDeathViewTime = 0.2f;  // over this many seconds
constexpr i32 kNightmareMap = 0x68;  // the game flow's map id of the Nightmare's

// The shakes (0x100E31B0): the camera's Cam_Shk.ack action ids and the rules that pick them
constexpr i32 kShakeHitChannel = 1;  // the channel of the hits' shakes
constexpr f32 kShakeActionLength = -2.0f;  // the duration asking for the action's own length
constexpr f32 kShakeIndefinite = -1.0f;  // a duration that never ends
constexpr i32 kShakeFront = 1;  // 0x100AAD90: in front of the player's sight
constexpr i32 kShakeBehind = 2;  // behind it
constexpr i32 kShakeRight = 3;  // on its right
constexpr i32 kShakeLeft = 4;  // on its left
constexpr i32 kShakeScream = 6;  // [I] the shake of a paf with kPafBitScream
constexpr i32 kShakeFromEntityType12 = 7;  // [I] the shake of a paf sent by an entity of type 0xC
constexpr i32 kShakeExplosion = 10;  // an explosion's paf (kPafBitExplosion)
constexpr i32 kShakeSenderEntityType = 0xC;  // [I] the sender's Entity::type() with its own shake
constexpr f32 kShakeFrontCosine = 0.7f;  // the paf's direction against the sight: 0.7 and over in front

// The screen effects' copies (the blood, the spit and the water on the view): the two masks of
// OBJ_SetViewportVisibility, and how far along the view's sight the copy is placed
constexpr i64 kScreenFxViewportV0 = 0x200020;
constexpr i64 kScreenFxViewportV1 = 0x300070;
constexpr f32 kScreenFxDistance = 0.15f;

// The material animations' parameters (MATANIM_GetInt / SetInt / SetFloat; MatAnimGroup.h)
constexpr i64 kMatAnimEnabled = 0x10000001;  // a layer's switch (SetInt)
constexpr i64 kMatAnimLevelCount = 0x10000002;  // GetInt: the layer count
constexpr i64 kMaterialAnimOpacity = 0x10006;  // the SplashRabbids layer's opacity (MATANIM_SetFloat)
constexpr i64 kClassVisual = 3;  // OBJ_MDFGet's class of the visual (K3D)

// The blood (docs/gameplay/gore.md 8.1)
constexpr i32 kBloodGroup = 0xE;  // the arms' and the weapons' libraries' Blood Light layer (group 14)
constexpr u32 kArmsRegion = 4;  // the first-person puppet's Shape_Manager region of the arms
constexpr u32 kArmsOtherRegion = 2;  // [I] the arms' other region, switched off with kArmsRegion by the last frame
constexpr i32 kBloodClockParam = 0x1C;  // 0x1027B490: the layer's clock (a float parameter)
constexpr i32 kBloodOpacityParam = 0x1E;  // 0x1027AB70: the layer's opacity (a float parameter)
constexpr i32 kBloodFrames = 4;  // +0xF84: the frames the arms' opacity has to read 0 before the blood is off

// The hit indicators (0x100DF6C0, 0x100DF7B0)
constexpr size_t kMaxIndicators = 8;  // 0x100DF6C0 drops the oldest while 8 or more are kept
constexpr f32 kScreenScale = 0.025f;  // [0x100DF9AB]: the offset on the view per unit of zoom
constexpr f32 kDistanceFromView = 0.1f;  // along the view's sight

}  // namespace

// rabbids::PlayableActor's health: what it receives (vt+0x160, 0x100E16D0), the heartbeat and the
// fall's damage of its frame (0x100DB340), its death's start (vt+0x1A8, 0x100DD790).
// docs/gameplay/melee.md 7; docs/player.md, Heartbeat.
void PlayableActor::heartbeat() {
    // 0x100DB340's start: dead, or health / max (0x10255200, 0x10255240) at 0.2 or more: the list
    // stopped when it holds an item (0x1025C080); otherwise, when it holds none, item 34 into it
    // (vt+0x98). The player's play time at slot +0x448 counts only while alive.
    if (player_ && 0.0f < healthOf(false)) {
        player_->playTime += g_AIFunctionTable->TIME_GetDT();
    }

    if (healthOf(false) <= 0.0f || kLowHealthRatio <= healthOf(false) * (1.0f / maxHealth())) {
        if (-1 < heartbeat_.item) soundListStop(heartbeat_);
        return;
    }

    if (heartbeat_.item < 0) playSound(kHeartbeat, heartbeat_, -1, -1, kEffectsKit);
}

void PlayableActor::refill() {
    // 0x1001E290 (the same body as the script method 0x10021F30's on the local player)
    healthSet(maxHealth(), false, false);  // vt+0xE0(0x10255240(0), 0, 0)
    battery_ = kRefillBattery;  // +0xEC0
    torchCountSet(kRefillTorches);  // 0x100E2650 (99.0 truncated)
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

// This part was an unflagged file: the product and the subtraction stay fused
#pragma clang fp contract(on)
f32 PlayableActor::ladderGrabFallDamage(f32 bottomZ) const {
    // 0x100A4800: multiply the puppet's world Z before subtracting the ladder's Z.
    return puppet() ? fallDamageOf(fallHeightFactorInGrab_ * puppet()->position().z - bottomZ) : 0.0f;
}
#pragma clang fp contract(off)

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

    const f32 damage = fallDamageOf(fallReference_ - object->posGet().z);
    if (!(kMinFallDamage < damage)) return;

    const Puppet* first = puppet()->puppetOfKind(0);
    MDF* target = first ? g_AIFunctionTable->OBJ_MdfByRankGet(first->object, 0) : nullptr;
    pafMessageSend(target, kFallType, {0.0f, 0.0f, 1.0f}, damage, 0.0f, nullptr, object->posGet(), -1, 0, 0,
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
    if (paf.type == kPafTypeIgnored) return;

    // (`first` stays in the if's scope: at function scope the compiler inlined a unique_ptr destructor differently)
    if (const Puppet* first = puppet_ ? puppet()->puppetOfKind(0) : nullptr; first && first->pafImmune()) return;

    if (!(0.0f < m_Health)) return;

    // The spitter's puddle's paf (0x10002) while the spit's slime is on the view (+0xF74)
    if (paf.type == kPafTypeSpitPuddle && g_AIFunctionTable->SCR_ObjRefResolve(spitScreenFx_)) return;

    if (!(paf.type & kPafBitScream)) {
        // With a third-person puppet (vt+0x94(2): an interaction's, the backpack's kneel), 7
        // (0x100D86A0), whose start ends a running interaction; without one, 8 (0x100D8740), or
        // 0x57 for 0x8020 / 0x1000, an explosion's knock-back (0x100D86F0; the table's factory
        // 0x1000DB40 makes the same class)
        std::unique_ptr<BehaviourHit> hit;
        if (puppet_ && puppet()->puppetOfKind(2)) {
            hit = std::make_unique<BehaviourPlayerHitThird>();
        } else if (paf.type != kPafTypeKick && !(paf.type & kPafBitExplosion)) {
            hit = std::make_unique<BehaviourPlayerHit>();
        } else {
            hit = std::make_unique<BehaviourPlayerHitExplosion>();
        }

        if (hit) {
            // 0x100E26C0 -> 0x10262550 (damage, impulse, type, kill 0, animate 1, pos, dir, weapon type,
            // sender), then +0x78 = 0x100000
            hit->init(paf.damage, paf.impulse, paf.type, false, true, paf.pos, paf.dir, paf.weaponType, paf.sender);

            BehaviourHandle handle;
            startDirect(handle, std::move(hit));  // 0x10253F60
        }

        // The hit indicator, 0x100DF6C0(the paf's position, 2.0): the newest of 8 kept at +0xD58,
        // which 0x100DF7B0 shows. Type 0x10001: the spit's slime on the view (0x100E2DF0);
        // otherwise the paf's +0x2C clear: the hit screen's time (+0xD74) up to
        // m_HitScreen_Duration (2 s); set: the vomit screen's (+0xD78 up to m_VomitoScreen_Duration,
        // and +0x32C = 1)
        hitIndicatorAdd(paf.pos, kHitIndicatorTime);

        if (paf.type == kPafTypeSpitSlime) {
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
        i32 shake = kShakeScream;
        if (!(paf.type & kPafBitScream)) {
            shake = kShakeExplosion;
            if (!(paf.type & kPafBitExplosion)) {
                Entity* sender = paf.sender.get();
                if (sender && sender->type() == kShakeSenderEntityType) {
                    shake = kShakeFromEntityType12;
                } else {
                    const Gear::Vec3 sight = object->sightGet();
                    const f32 dot = sight.y * paf.dir.y + paf.dir.x * sight.x + sight.z * paf.dir.z;
                    if (dot <= -kShakeFrontCosine) {
                        shake = kShakeBehind;
                    } else if (kShakeFrontCosine <= dot) {
                        shake = kShakeFront;
                    } else {
                        const Gear::Vec3 xAxis = object->xAxisGet();
                        const f32 side = paf.dir.y * xAxis.y + paf.dir.x * xAxis.x + paf.dir.z * xAxis.z;
                        shake = side <= 0.0f ? kShakeLeft : kShakeRight;
                    }
                }
            }
        }

        shakeAdd(shake, kShakeHitChannel, kShakeActionLength, false);
    }

    if (paf.type & kPafBitBurn) burnTime_ = kBurnTime;  // 0x100E19C1
}

std::unique_ptr<Behaviour> PlayableActor::deathBehaviour() {
    if (CoopLink::churchRespawn(*this)) {
        healthSet(maxHealth(), false, false);
        return nullptr;
    }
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
    if (GameFlow* flow = GameFlow::instance(); flow && !(flow->flags() & GameFlow::kFlagMultiplayer)) {
        flow->post(kFlowEventPlayerDeath);
    }

    if (camera_) camera_->deadSet(true);
    hudDeath();

    HumanPuppet* humanPuppet = puppet();
    if (!humanPuppet) return;

    const i32 puppetAction = humanPuppet->actions().action();
    i32 death = kDeathAction2;
    bool attached = true;

    switch (puppetAction) {
        case kActionToDeath4A:
        case kActionToDeath4B:
            death = kDeathAction4;
            break;
        case kActionToDeath8Or12:
            death = humanPuppet->inDeepWater() ? kDeathAction12 : kDeathAction8;
            break;  // (0x10273F60 != 0) * 4 + 8
        case kActionToDeath3A:
        case kActionToDeath3B:
        case kActionToDeath3C:
        case kActionToDeath3D:
        case kActionToDeath3E:
        case kActionToDeath3F:
        case kActionToDeath3G:
            death = kDeathAction3;
            break;
        case kActionToDeath6:
            death = kDeathAction6;
            break;
        case kActionToDeath5:
            death = kDeathAction5;
            break;
        default:
            // (the game flow's +0xF4 off: +0xCA1 = 1.) +0xC94 ([I] its writer, 0x100DD700, isn't
            // traced: 0): 7; in water deeper than 0.1 (0x10273F90): 11, or 12 killed by a fall
            // (+0x358 & 0x400000); else 2, or 9 killed by a fall
            if (humanPuppet->waterDepthOver(kDeathWaterDepth)) {
                death = (killedBy() & kFallType) ? kDeathAction12 : kDeathAction11;
            } else if (killedBy() & kFallType) {
                death = kDeathAction9;
            }

            attached = false;

            break;
    }

    if (attached && camera_) camera_->thirdPersonRequest(0);
    humanPuppet->playAction(death, false, false, 0);  // 0x1025BF60(a, 0, 0)

    // (The puppet's vt+0xE0(6, 0): [I] not traced.) View mode 2 over 0.2 s (vt+0x1C8).
    humanPuppet->viewModeSet(kDeathViewMode, kDeathViewTime);

    // The held weapon's vt+0x15C is empty (0x101FFEF0). The authored action signal 1012
    // handles lowering in HumanPuppet::humanSignals. Last, the HUD's active text sent with
    // `visible` 2 (0x1012EEE0(0, 0); with the game flags' bit 6, 0x1012E530(0, "", −1) first)
    if (Hud* hud = gameHud()) hud->activeTextSend(0, false);
}

void PlayableActor::deadUpdate(f32 dt) {
    // 0x100DDCC0's first part
    if (!deathDialogPending_) return;

    deathDialogTimer_ -= dt;
    if (deathDialogTimer_ > 0.0f) return;

    deathDialogPending_ = false;

    // (Universe +0x10CC: the game flow, its +0xA8 the map; 0x68 the Nightmare's)
    if (const GameFlow* flow = GameFlow::instance(); flow && flow->mapId() == kNightmareMap) return;

    if (AIManager* aiManager = AIManager::instance()) {
        if (ScoreManager* score = aiManager->score()) score->deathDialog();
    }
}

// rabbids::PlayableActor's blood from a close headshot (docs/gameplay/gore.md 8.1): the blood on
// the camera (VFX_Zombies_Generic_BloodOnCam) and the blood layers of the first-person arms and of
// the weapon in hand, which dry by their own opacity curve. The [I]s: docs/deviations.md T56.
namespace {

// The object of an entity's puppet of kind 0 (its +0xBC's vt+0x94(0), then +0x1C), null without
OBJ* puppetObject(const Entity* entity) {
    Puppet* puppet = entity ? entity->puppet() : nullptr;
    puppet = puppet ? puppet->puppetOfKind(0) : nullptr;
    return puppet ? puppet->object : nullptr;
}

}  // namespace

void PlayableActor::headshotBlood() {
    // Ours (co-op, docs/after-finishing/coop.md 12.55): another machine's player's body (a guest's hit on the host) is not painted
    // here (its update, which takes the blood off, never runs: it stayed on its upper body); its owner's machine is told to run its
    // own, which its own player's arms show and the others' copies of its body show whole (RemoteBodyEvent::Blood)
    if (remoteBody()) {
        CoopLink::playerBloodTell(*this);
        return;
    }

    // 0x100DC660
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    GoreEvent event;
    event.kind = GoreEvent::kBlood;
    event.owner = object;
    event.count = -1;

    // m_Headshot_BloodScreen (+0xB60, a loaded reference) copied, in the viewports 0x200020 / 0x300070,
    // its reference (the copy's vt+0x14, 0x10006150) listed (+0xF68, 0x10042350)
    if (OBJ* model = m_Headshot_BloodScreen ? g_ai_EngineInterface->objectGet(m_Headshot_BloodScreen) : nullptr) {
        if (OBJ* copy = ai.OBJ_Duplicate(model)) {
            ai.OBJ_SetViewportVisibility(copy, kScreenFxViewportV0, kScreenFxViewportV1);
            bloodOnCam_.push_back(ai.OBJ_ObjRefGet(copy));
            event.object = copy;
            event.templateKey = m_Headshot_BloodScreen;
        }
    }

    // The arms: the first-person puppet's object's Shape_Manager (vt+0x12C's +0xBC, its vt+0x94(0),
    // 0x100717C0): the blood channel off first when it's on (0x1027B550(0xE, 0, 4)), then on in the
    // arms' region and its clock at 0 (0x1027B490(0xE, 0x1C, 0))
    if (Shape_Manager* arms = instanceOf<Shape_Manager>(puppetObject(this))) {
        if (bloodOn_) arms->channelSet(kBloodGroup, false, kArmsRegion);
        arms->channelSet(kBloodGroup, true, kArmsRegion);
        arms->channelFloatSet(kBloodGroup, kBloodClockParam, 0.0f);
        event.count = arms->channelEntries(kBloodGroup, kArmsRegion);
    }

    // The weapon in hand (vt+0x1D4): its weapon puppet's first visual's levels of group 0xE off first
    // when the blood is on (0x10010E20), then on with their clock at 0 (0x1005C470 with the functors
    // SetInt 0x10000001 = 1 and SetFloat 0x1C = 0); the channel (+0xF90) set here only
    if (OBJ* weaponObject = puppetObject(weaponInHand())) {
        if (bloodOn_) matAnimGroupEnable(weaponObject, 0, kBloodGroup, false, false);
        bloodChannel_ = kBloodGroup;
        event.material = matAnimGroupApply(
            weaponObject, 0, kBloodGroup,
            {matAnimSetIntCall(kMatAnimEnabled, 1), matAnimSetFloatCall(kBloodClockParam, 0.0f)}, false);
    }

    bloodOn_ = true;  // +0xF88
    bloodCount_ = kBloodFrames;  // +0xF84
    CoopLink::bodyEventSend(u8(RemoteBodyEvent::Blood), 0,
                            1);  // ours (co-op, coop.md 12.55): the others' copies of this body
    event.to = bloodCount_;
    goreLogAdd(event);  // (tools: ZOMBI --headless --gore)
}

void PlayableActor::headshotBloodUpdate() {
    // 0x100DC8B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0; i < bloodOnCam_.size();) {
        OBJ* fx = ai.SCR_ObjRefResolve(bloodOnCam_[i]);
        if (!fx) {
            // Gone: out of the list, the later ones moved down (0x100D8C80)
            bloodOnCam_.erase(bloodOnCam_.begin() + std::ptrdiff_t(i));
            continue;
        }

        // The player's cameras (+0x328's +0x38 and +0x3C), the first there is; its view object
        // (vt+0x54: the player camera's 0x10192140, m_EmptyObject's copy, which it hasn't, else its
        // own object). Without any the DLL asks the camera manager something and calls through a
        // null pointer: unreachable once spawned
        const CAM_BaseCamera* cam = nullptr;
        if (player_) cam = player_->cameras[0] ? player_->cameras[0] : player_->cameras[1];

        OBJ* view = cam ? cam->viewObject() : nullptr;
        if (view && ai.OBJ_HieGetFather(fx) != view) {
            // Placed 0.15 m along the view's sight, turned as the view, then its child
            const Gear::Vec3 sight = view->sightGet();
            const Gear::Vec3 banking = view->bankingGet();
            const Gear::Vec3 placed = view->posGet() + sight * kScreenFxDistance;

            fx->posSet(&placed);
            fx->sightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(fx, view);

            GoreEvent event;  // (tools)
            event.kind = GoreEvent::kBloodCamera;
            event.object = fx;
            event.owner = view;
            event.position = placed;
            goreLogAdd(event);
        }

        if (ai.OBJ_IsApply(fx) == 0) {
            ai.OBJ_ControlApplySet(fx, 1);
            if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
        }

        i++;
    }

    const Shape_Manager* arms = instanceOf<Shape_Manager>(puppetObject(this));  // 0x100717C0
    if (!bloodOn_) {
        // Off: on again when the arms' channel (+0xF90) reads an opacity (param 0x1E, 0x1027AB70)
        if (arms && bloodChannel_ != 0) bloodOn_ = arms->channelFloatGet(bloodChannel_, kBloodOpacityParam) != 0.0f;
        return;
    }

    // On: each frame the arms' opacity reads 0 counts one of the four (+0xF84); the fourth switches
    // the arms' channel off in regions 4 and 2
    f32 opacity = 1.0f;
    GoreEvent event;  // (tools)
    event.kind = GoreEvent::kBloodState;
    event.from = bloodCount_;
    event.count = -1;

    if (arms) {
        Shape_Manager* mutableArms = const_cast<Shape_Manager*>(arms);
        opacity = mutableArms->channelFloatGet(bloodChannel_, kBloodOpacityParam);
        if (opacity == 0.0f && bloodChannel_ != 0) {
            if (0 < bloodCount_) bloodCount_ = bloodCount_ - 1;

            if (bloodCount_ == 0) {
                // (the second call finds the channel off already: 0x1027B550 switches on a change only)
                event.count = mutableArms->channelEntries(bloodChannel_, kArmsRegion);
                mutableArms->channelSet(bloodChannel_, false, kArmsRegion);
                mutableArms->channelSet(bloodChannel_, false, kArmsOtherRegion);
                CoopLink::bodyEventSend(u8(RemoteBodyEvent::Blood), 0,
                                        0);  // ours (co-op, coop.md 12.55): off there too
            }
        }
    }

    event.to = bloodCount_;
    event.alpha = opacity;

    // The weapon in hand's group off too (0x100D8A40: 0x1005C470's walk with one functor, SetInt
    // 0x10000001 = 0), unless the arms still read an opacity
    if (OBJ* weaponObject = puppetObject(weaponInHand())) {
        if (opacity != 0.0f) return;

        if (bloodChannel_ != 0 && bloodCount_ == 0) {
            event.material =
                matAnimGroupApply(weaponObject, 0, bloodChannel_, {matAnimSetIntCall(kMatAnimEnabled, 0)}, false);
        }
    }

    if (opacity == 0.0f && bloodCount_ == 0) {
        bloodOn_ = false;
        bloodChannel_ = 0;
    }

    if (event.from != event.to) goreLogAdd(event);
}

// rabbids::PlayableActor's hit indicators and vomit screen: the part of vt+0x48 (0x100DB340) that
// shows the direction of the last hits on the view (docs/player.md, The hit indicators). Each hit
// (0x100E16D0) adds a mark with two seconds to live (0x100DF6C0); the frame's update (0x100DF7B0)
// ages them, keeps one copy of HIT_DIR.obj (m_HitIndicators_TemplateObject) per mark on the view
// and fades each by its time left through its material animation.
void PlayableActor::hitIndicatorAdd(Gear::Vec3 where, f32 time) {
    // 0x100DF6C0: while 8 are kept the oldest goes (the rest shift down), then the new one is the last
    while (kMaxIndicators - 1 < hitIndicators_.size()) {
        hitIndicators_.erase(hitIndicators_.begin());
    }

    hitIndicators_.push_back({where, time});
}

#pragma clang fp contract(off)
void PlayableActor::hitIndicatorsUpdate(f32 dt) {
    // 0x100DF7B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // Every mark ages; the ones that ran out are dropped
    for (size_t i = 0; i < hitIndicators_.size();) {
        hitIndicators_[i].time = hitIndicators_[i].time - dt;
        if (0.0f < hitIndicators_[i].time) {
            i++;
        } else {
            hitIndicators_.erase(hitIndicators_.begin() + i);
        }
    }

    // A copy for each mark that has none (with the template loaded: +0x388, a loaded reference)
    OBJ* model =
        m_HitIndicators_TemplateObject ? g_ai_EngineInterface->objectGet(m_HitIndicators_TemplateObject) : nullptr;
    const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
    OBJ* view = cam ? cam->object : nullptr;  // [I] 0x100DF330(4)'s vt+0x54, as the spit screen's
    while (model && hitIndicatorCopies_.size() < hitIndicators_.size()) {
        OBJ* copy = ai.OBJ_Duplicate(model);
        ai.OBJ_ControlRenderSet(copy, 1);

        MDF* visual = ai.OBJ_MDFGet(copy, kClassVisual, 0);
        hitIndicatorCopies_.push_back({copy, ai.MATANIM_CreateInstanceAnim(visual, 0)});

        // Placed on the view at 0.1 m along its sight, offset in its right and up by where the hit
        // came from: the flat direction from the actor to the mark (the actor's sight when it is on
        // the actor), in the actor's axes, scaled by the view's zoom and focal
        const HitIndicator& mark = hitIndicators_[hitIndicatorCopies_.size() - 1];
        const Gear::Vec3 at = object->posGet();
        Gear::Vec3 flat{mark.where.x - at.x, mark.where.y - at.y, 0.0f};

        if (ai.MTH_VecNullEpsilon(&flat) == 0) {
            const f32 inverse = 1.0f / std::sqrt(flat.x * flat.x + flat.y * flat.y + flat.z * flat.z);
            flat = {inverse * flat.x, inverse * flat.y, inverse * flat.z};
        } else {
            flat = object->sightGet();  // vt+0x2C
        }

        Gear::Vec3 local;
        ai.OBJ_VecGlobalToLocal(object, &flat, &local);

        const f32 scale = cam ? cam->zoom * cam->focaleCurrent * kScreenScale : 0.0f;  // +0x34 · +0x28 · 0.025
        local = {scale * local.x, scale * local.y, local.z * scale};
        if (!view) continue;

        const Gear::Vec3 viewPos = view->posGet();
        const Gear::Vec3 sight = view->sightGet();  // vt+0x2C
        const Gear::Vec3 up = view->bankingGet();  // vt+0x34
        const Gear::Vec3 right = view->xAxisGet();  // vt+0x24
        const Gear::Vec3 base{viewPos.x + sight.x * kDistanceFromView, viewPos.y + sight.y * kDistanceFromView,
                              viewPos.z + sight.z * kDistanceFromView};
        const Gear::Vec3 upOffset{up.x * local.y, up.y * local.y, up.z * local.y};
        const Gear::Vec3 placed{right.x * local.x + base.x + upOffset.x, right.y * local.x + base.y + upOffset.y,
                                right.z * local.x + base.z + upOffset.z};

        copy->posSet(&placed);  // vt+0x1C

        // Its sight against the view's, its up along the offset on the view (vt+0x30)
        const Gear::Vec3 facing{sight.x * -1.0f, sight.y * -1.0f, sight.z * -1.0f};
        const Gear::Vec3 along{placed.x - base.x, placed.y - base.y, placed.z - base.z};
        copy->sightBankingSet(&facing, &along);
        ai.OBJ_HieSetFather(copy, view);
    }

    // The copies of marks that are gone: the first one each time
    while (hitIndicators_.size() < hitIndicatorCopies_.size()) {
        OBJ* gone = hitIndicatorCopies_.front().object;
        ai.OBJ_ControlRenderSet(gone, 0);
        ai.OBJ_DestroyRequest(gone);
        hitIndicatorCopies_.erase(hitIndicatorCopies_.begin());
    }

    // Each copy's opacity: its mark's seconds left, at most 1
    for (size_t i = 0; i < hitIndicatorCopies_.size(); i++) {
        const f32 time = hitIndicators_[i].time;
        const f32 opacity = time < 1.0f ? time : 1.0f;
        ai.MATANIM_SetFloat(hitIndicatorCopies_[i].matanim, 0, kMaterialAnimOpacity, opacity);
    }
}
#pragma clang fp contract(on)

void PlayableActor::vomitUpdate(f32 dt) {
    // 0x100DB7F7: the vomit screen's time counted down; with the game manager's HUD, the flag
    // (+0x32C) follows whether any is left
    if (0.0f < vomitTimer_) vomitTimer_ = vomitTimer_ - dt;
    if (gameHud()) vomiting_ = 0.0f < vomitTimer_;
}

// rabbids::PlayableActor's spit screen: the spitter's slime on the view (docs/gameplay/
// zombie_types.md 5.3; the blood screen's pattern, PlayableActorHealth.cpp).
void PlayableActor::spitScreen() {
    // 0x100E2DF0: with m_SpitterScreen loaded (+0xB44)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_SpitterScreen ? g_ai_EngineInterface->objectGet(m_SpitterScreen) : nullptr;
    if (!model) return;

    if (OBJ* old = ai.SCR_ObjRefResolve(spitScreenFx_)) ai.OBJ_DestroyRequest(old);
    spitScreenFx_ = nullptr;

    OBJ* copy = ai.OBJ_Duplicate(model);
    spitScreenFx_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;  // (0x1000B810)
    if (copy) ai.OBJ_SetViewportVisibility(copy, kScreenFxViewportV0, kScreenFxViewportV1);
}

void PlayableActor::spitScreenUpdate() {
    // 0x100E2EE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* fx = ai.SCR_ObjRefResolve(spitScreenFx_);
    if (!fx) return;

    // The view object (0x100DF330(4)'s vt+0x54; [I] as the blood's: the player's camera's object)
    const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
    OBJ* view = cam ? cam->object : nullptr;
    if (view && ai.OBJ_HieGetFather(fx) != view) {
        const Gear::Vec3 sight = view->sightGet();
        const Gear::Vec3 viewPos = view->posGet();
        const Gear::Vec3 at{viewPos.x + sight.x * kScreenFxDistance, viewPos.y + sight.y * kScreenFxDistance,
                            viewPos.z + sight.z * kScreenFxDistance};

        fx->posSet(&at);  // vt+0x1C

        const Gear::Vec3 banking = view->bankingGet();
        fx->sightBankingSet(&sight, &banking);  // vt+0x30
        ai.OBJ_HieSetFather(fx, view);
    }

    if (ai.OBJ_IsApply(fx) == 0) {
        ai.OBJ_ControlApplySet(fx, 1);
        if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
    }
}

// rabbids::PlayableActor's water screen: the water on the lens when the view goes under the water or
// under a water curtain (docs/gameplay/water.md 4; the spit screen's pattern,
// PlayableActorHealth.cpp), and 0x100E5300's end, the third-person puppet's water curtain.
void PlayableActor::waterScreenStart(bool immediate) {
    // 0x100E5130: with m_Water_OnScreen loaded (+0xB4C): without a copy, one made (OBJ_Duplicate)
    // and kept (+0xF78) from the clock's start (+0xF7C 0), in the viewports 0x200020 / 0x300070;
    // with one, its clock brought back into its full part (the fade out's place mapped onto the
    // fade in, the hold's to the fade in's end); `immediate`, the clock at the fade in's end
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_Water_OnScreen ? g_ai_EngineInterface->objectGet(m_Water_OnScreen) : nullptr;
    if (!model) return;

    if (!ai.SCR_ObjRefResolve(waterScreenFx_)) {
        waterScreenTime_ = 0.0f;

        OBJ* copy = ai.OBJ_Duplicate(model);
        waterScreenFx_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;  // (0x1000B810)
        if (copy) ai.OBJ_SetViewportVisibility(copy, kScreenFxViewportV0, kScreenFxViewportV1);
    } else {
        const f32 t = waterScreenTime_;
        if (m_Water_FadeInTime < t) {
            const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
            if (held < t) {
                if (t <= m_Water_FadeOutTime + held) {
                    waterScreenTime_ = (1.0f - (t - held) / m_Water_FadeOutTime) * m_Water_FadeInTime;
                }
            } else {
                waterScreenTime_ = m_Water_FadeInTime;
            }
        }
    }

    if (immediate) waterScreenTime_ = m_Water_FadeInTime;
}

bool PlayableActor::waterScreenOn() const { return g_AIFunctionTable->SCR_ObjRefResolve(waterScreenFx_) != nullptr; }

void PlayableActor::waterScreenStop(bool now) {
    // 0x100E5270: with a copy: `now`, destroyed and let go; else its clock at least at the hold's
    // end (the fade out then plays)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* fx = ai.SCR_ObjRefResolve(waterScreenFx_);
    if (!fx) return;

    if (now) {
        ai.OBJ_DestroyRequest(fx);
        waterScreenFx_ = nullptr;
        return;
    }

    const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
    if (waterScreenTime_ <= held) waterScreenTime_ = held;
}

void PlayableActor::waterScreenUpdate(f32 dt) {
    // 0x100E5300 (vt+0x50's)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (OBJ* fx = ai.SCR_ObjRefResolve(waterScreenFx_)) {
        // The copy fathered to the view object (0x100DF330(4)'s vt+0x54; [I] as the spit screen's:
        // the player's camera's object), 0.15 m along its sight, turned as it (vt+0x1C, vt+0x30);
        // applied and rendered
        const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
        OBJ* view = cam ? cam->object : nullptr;
        if (view && ai.OBJ_HieGetFather(fx) != view) {
            const Gear::Vec3 sight = view->sightGet();
            const Gear::Vec3 viewPos = view->posGet();
            const Gear::Vec3 at{viewPos.x + sight.x * kScreenFxDistance, viewPos.y + sight.y * kScreenFxDistance,
                                viewPos.z + sight.z * kScreenFxDistance};

            fx->posSet(&at);

            const Gear::Vec3 banking = view->bankingGet();
            fx->sightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(fx, view);
        }

        if (ai.OBJ_IsApply(fx) == 0) {
            ai.OBJ_ControlApplySet(fx, 1);
            if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
        }

        // Its clock (+0xF7C) on: the opacity from 0 to 1 over the fade in (+0xB54), 1 held
        // (+0xB58), down to 0 over the fade out (+0xB5C); past it the copy destroyed and let go, and
        // nothing more this update (the curtain's part below skipped)
        const f32 t = waterScreenTime_ + dt;
        waterScreenTime_ = t;

        f32 alpha;
        if (m_Water_FadeInTime < t) {
            const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
            if (held < t) {
                if (m_Water_FadeOutTime + held < t) {
                    ai.OBJ_DestroyRequest(fx);
                    waterScreenFx_ = nullptr;
                    return;
                }

                alpha = 1.0f - (t - held) / m_Water_FadeOutTime;
            } else {
                alpha = 1.0f;
            }
        } else {
            alpha = t / m_Water_FadeInTime;
        }

        // On each sub-material of its visual (class 3), each level of the material animation
        // instance: the opacity (MATANIM_SetFloat 0x10006)
        if (MDF* visual = ai.OBJ_MDFGet(fx, kClassVisual, 0)) {
            const i64 subMaterialCount = ai.MAT_SubCountGet(ai.VIS_MaterialGet(visual));
            for (i64 i = 0; i < subMaterialCount; i++) {
                const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, i);
                if (instance == 0) continue;

                const i64 levels = ai.MATANIM_GetInt(instance, 0, kMatAnimLevelCount);
                for (i64 level = 0; level < levels; level++) {
                    ai.MATANIM_SetFloat(instance, level, kMaterialAnimOpacity, alpha);
                }
            }
        }
    }

    waterCurtainUpdate();
}

void PlayableActor::waterCurtainUpdate() {
    // 0x100E5300's end: the third-person puppet (the puppet's vt+0x94(2)) whose water curtain
    // item (FX item 2, +0x664) differs from the actor's +0x310: started (0x1007E9E0(2)) or
    // stopped (0x1007EAB0(2))
    HumanPuppet* humanPuppet = puppet();
    auto* third = humanPuppet ? dynamic_cast<HumanPuppetThird*>(humanPuppet->puppetOfKind(2)) : nullptr;
    if (!third || underWaterCurtain() == third->fxItemRunning(2)) return;

    if (underWaterCurtain()) {
        third->fxItemStart(2);
    } else {
        third->fxItemStop(2);
    }
}

void PlayableActor::shakeAdd(i32 action, i32 channel, f32 duration, bool unique) {
    // 0x100E31B0: duplicate channels refused; -2 takes item 0's action duration.
    if (unique) {
        for (const Shake& shake : shakes_) {
            if (shake.channel == channel) return;
        }
    }

    if (duration == kShakeActionLength) duration = camera_ ? camera_->shakeDuration(action) : 0.0f;
    shakes_.insert(shakes_.begin(), {action, channel, g_AIFunctionTable->TIME_Get(), duration});
}

#pragma clang fp contract(off)
void PlayableActor::grabNearlyShake(Gear::Vec3 zombiePosition) {
    // 0x100AAD90: from the player to the zombie, normalised; against the player's sight (vt+0x2C)
    // >= 0.7 is in front (1), <= -0.7 behind (2), else against its right (vt+0x24) <= 0 is the
    // left (4), the right (3); queued with -2 (the action's length) on channel 1 (0x100E31B0)
    const Gear::Vec3 at = object->posGet();
    const f32 dx = zombiePosition.x - at.x;
    const f32 dy = zombiePosition.y - at.y;
    const f32 dz = zombiePosition.z - at.z;
    const f32 inverse = 1.0f / std::sqrt(dy * dy + dx * dx + dz * dz);

    const Gear::Vec3 sight = object->sightGet();
    const f32 front = sight.y * inverse * dy + sight.x * inverse * dx + sight.z * inverse * dz;
    i32 action;

    if (-kShakeFrontCosine < front) {
        if (front < kShakeFrontCosine) {
            const Gear::Vec3 right = object->xAxisGet();
            const f32 side = right.y * inverse * dy + right.x * inverse * dx + right.z * inverse * dz;
            action = (side <= 0.0f ? 1 : 0) + kShakeRight;  // 4 (left) when side <= 0, else 3 (right)
        } else {
            action = kShakeFront;
        }
    } else {
        action = kShakeBehind;
    }

    shakeAdd(action, kShakeHitChannel, kShakeActionLength, false);
}
#pragma clang fp contract(on)

void PlayableActor::shakeUpdate() {
    // 0x100E34D0: expire before choosing the first entry; -1 is indefinite.
    std::erase_if(shakes_, [](const Shake& shake) {
        return shake.duration != kShakeIndefinite && g_AIFunctionTable->TIME_Elapsed(shake.start, shake.duration);
    });

    if (camera_) camera_->shakeAction(shakes_.empty() ? 0 : shakes_.front().action);
}

}  // namespace Rabbids
