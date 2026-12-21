#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

// WeaponEntityHolder (source): the parts of rabbids::Weapon_Entity that deal with its holder: the HUD's crosshair it
// drives while a player holds it (crosshairCheck, crosshairUpdate and its steps, aimingSet, the state enters' parts)
// and the weapon puppets that follow the holder's puppets (puppetsSetup, puppetOfContext). Neither has a class of its
// own: they are Weapon_Entity's methods (Weapon_Entity.h).
// Was: weapon_entity_crosshair.cpp, weapon_entity_puppets.cpp.
// Specs: docs/formats/fire.md 7.5 (the crosshair); docs/player.md, The survivor's puppets, The swap (the puppets).

namespace Rabbids {

// rabbids::Weapon_Entity's crosshair: the HUD's current crosshair (Rabbids/UserInterface/Hud/HudElement.h) as a
// weapon with an owner drives it every update (0x100502C0 -> 0x10052220): shown at the weapon's
// m_Crosshair_RatioScreenPosition, its alpha by the holder's speed (fading as the player walks
// forward, 0 while running; 1 while aiming a melee weapon), its frame by the speed through
// m_Crosshair_Dispersion_SpeedBlendUp (a shot's kick to the top), and which one is current by the
// aim (0x10057320) and the states' enters. docs/formats/fire.md 7.5.
namespace {

// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84) bit 12 (the Wii Remote's pointer: the crosshair
// placed by the owner's vt+0x12C instead) is clear: there's no game flow
constexpr bool kFlag12 = false;

// The melee weapon types whose aim keeps the crosshair opaque (the bat, 0x15 and 0x16: [I] the other two's meaning
// isn't traced, they are named for their type id)
constexpr i32 kWeaponTypeBat = 6;
constexpr i32 kWeaponTypeMelee15 = 0x15;
constexpr i32 kWeaponTypeMelee16 = 0x16;

// The alpha by the owner's speed (crosshairAlphaUpdate)
constexpr f32 kAlphaRatioMin = 0.5f;           // the speed ratio below which the crosshair fades back in
constexpr f32 kAlphaStickLengthMin = 0.06f;    // the stick's length that counts as pushed
constexpr f32 kAlphaStickForwardBias = 1.025f;  // |y| must exceed |x| times this: pushed forward
constexpr f32 kAlphaFadeKnee = 0.4f;           // from this fade on, the fade is steeper
constexpr f32 kAlphaFadeSteepness = 1.6666666f;  // (fade − the knee) × this

// The aim's end (crosshairUpdate)
constexpr f32 kLoweringEase = 0.6f;  // the frame's step toward the minimum
constexpr i32 kLoweringMargin = 0x32;  // done once under the minimum frame + this (50)

// A shot's kick (crosshairFrameUpdate)
constexpr f32 kKickRiseEase = 0.75f;  // the frame's step toward the maximum
constexpr f32 kKickFallEase = 0.85f;  // the frame's step from the maximum toward the maximum + 25
constexpr f32 kKickFallReach = 25.0f;
constexpr i32 kKickFallEnd = 0x18;  // the kick ends once the frame passes the maximum + 24

// The resting frame's blend (crosshairFrameUpdate)
constexpr f32 kStillRatioDrop = -0.01f;   // the ratio fell by more than this per update ...
constexpr f32 kStillStickLength = 0.1f;   // ... with the stick under this length: toward the minimum

// The aim ray of the crosshair (crosshairTargetUpdate)
constexpr f32 kTargetRayLength = 100.0f;  // the aim matrix's view row × this (0x10319A1C)
constexpr i32 kTargetRayHits = 4;         // 0x1003CAA0(4, 0)
constexpr f32 kSolidCoefficient = 0.0f;  // a hit with a penetrating coefficient above it ends the search (0x10319680)
constexpr u64 kZombieShapeQueryFlag = 0x10000;  // the query flag of a zombie's hit shapes (group 6)
constexpr i32 kExcludedActionCategory = 6;  // a puppet in this category is no target (0x102720B0(6))

// The mask that puts the weapon puppet's views on every viewport (the vt+0x150's −1)
constexpr u32 kAllViewportsMask = 0xFFFFFFFFu;

// A row of the aim matrix (X, Y, Z, T)
Gear::Vec3 matrixRow(const Gear::Mat4& matrix, int row) {
    return {matrix.m[row * 4], matrix.m[row * 4 + 1], matrix.m[row * 4 + 2]};
}

// The owner's game player (its +0x328: rabbids::Actor's; the player's)
Player* gamePlayer(Entity* owner) {
    Entity* playable = owner ? owner->playableGet() : nullptr;

    // (a remote body's player is not the local one: no crosshair, no HUD)
    if (playable && static_cast<PlayableActor*>(playable)->remoteBody()) return nullptr;

    return playable ? static_cast<PlayableActor*>(playable)->player() : nullptr;
}

// The move stick through the game player's input map (+0x34): read when the pad's index (+4)
// isn't −1, the game manager reads it (0x10288D60), the stick's flag 0x10000 is enabled on the
// map's page 0 (+0x250, +8 + page × 8) and the map has the device (+0x6C, vt+0x18). [I] The
// player manager stands in for the input map (docs/deviations.md T10): its keys' stick, as the
// player's controller read it this frame
bool stickRead(Entity* owner, Gear::Vec3& stick) {
    const GameManager* gameManager = GameManager::instance();
    if (gameManager && !gameManager->stickRead()) return false;

    Entity* playable = owner ? owner->playableGet() : nullptr;
    if (!playable) return false;

    stick = static_cast<PlayableActor*>(playable)->input().stick;

    return true;
}

}  // namespace

void Weapon_Entity::crosshairCheck(f32 dt) {
    // 0x100502C0's HUD part: without the game manager or with the crosshairs not allowed
    // (0x10288BC0), the current crosshair hidden for an owner with a game player; else the update
    // (the DLL reads the owner's +0x328 without checking the owner: [I] here nothing without one)
    const GameManager* gameManager = GameManager::instance();
    if (!gameManager || !gameManager->crosshairShown()) {
        Hud* hud = gameHud();
        if (hud && gamePlayer(owner_)) {
            if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
        }

        return;
    }

    crosshairUpdate(dt);
}

void Weapon_Entity::crosshairUpdate(f32 dt) {
    // 0x10052220
    (void)dt;
    if (!owner_) return;

    Hud* hud = gameHud();
    if (!hud) return;  // (the DLL reads through a null HUD)

    if (!crosshairAlphaUpdate(*hud)) return;

    // The aim's end (+0x5FA): the frame eased toward its minimum (× 0.6); once under the minimum
    // + 50 (always, the first update), the current crosshair hidden, crosshair 0 current at its
    // minimum frame and hidden too
    // (inline here, not a step of its own: as a function it compiles to other float operations)
    if (crosshairLowering_) {
        const f32 frame = (f32(crosshairFrameMin_) - crosshairFrame_) * kLoweringEase + crosshairFrame_;
        crosshairFrame_ = frame;
        if (f32(crosshairFrameMin_ + kLoweringMargin) > frame) {
            crosshairLowering_ = false;
            if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);

            hud->crosshairIndexSet(0);
            crosshairFrame_ = f32(crosshairFrameMin_);
            if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
        }
    }

    // With a game player and a current crosshair: shown at m_Crosshair_RatioScreenPosition (vt+0x14,
    // vt+4); (the game flags' bit 12: the owner's vt+0x12C instead)
    if (!gamePlayer(owner_)) return;

    Crosshair* crosshair = hud->crosshair();
    if (!crosshair) return;

    if (!kFlag12) {
        crosshair->visibleSet(true);
        crosshair->positionSet(m_Crosshair_RatioScreenPosition_X, crosshairY_);
    }

    // 0x10052220 -> 0x102AABF0(7): while the sniper application is in its shown phase
    // (+0xD0 bit 4) and m_currentType (+0xD8) is 1, hide the ordinary crosshair. The
    // scope movie remains visible; the rest of the HUD is unaffected.
    if (const DRCManager* drc = DRCManager::instance()) {
        if (const auto* sniper = dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kSniper))) {
            if (sniper->hidesWeaponCrosshair()) crosshair->visibleSet(false);
        }
    }
    // Without the shown phase (bit 4), the aim ray for the entity under the crosshair (+0x604) and the crosshair's
    // frames for a hostile target (vt+0x140 -> 0x10052C60)
    if (const DRCManager* drc = DRCManager::instance()) {
        if (const auto* sniper = dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kSniper))) {
            if (!sniper->shownPhase()) crosshairTargetUpdate();
        }
    }

    crosshairFrameUpdate(*hud);
}

void Weapon_Entity::crosshairTargetUpdate() {
    // 0x10052220 (the part after the sniper application's test): the aim ray from the aim matrix's origin (+0x544)
    // along its view row (+0x524) × 100, ignoring the holder's puppet (+0x4D0), four hits at most, the default query
    // mask (0x52801)
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // 0x1003C1C0
    physics::Ray* ray = physics.rayNew();
    const Gear::Vec3 origin = matrixRow(aim_, 3);
    const Gear::Vec3 view = matrixRow(aim_, 1);
    const Gear::Vec3 delta{view.x * kTargetRayLength, view.y * kTargetRayLength, view.z * kTargetRayLength};

    ray->set(&origin, &delta);
    params->ignoreObject(holderObject_);
    ray->commit();
    params->commit();
    physics::Result* result = physics.castRayWorld(0, physics.worldGet(0), ray, kTargetRayHits, params);  // 0x1003CAA0
    physics.queriesRun(0);

    // The first hit whose game material is solid (its penetrating coefficient above 0: 0x102A9020), else the last
    const GMatManager* gameMaterials = GMatManager::instance();
    const physics::CastHit* hit = nullptr;
    const i32 count = result ? result->countGet() : 0;

    for (i32 index = 0; index < count; index++) {
        hit = result->hitGet(index);

        if (gameMaterials && gameMaterials->penetratingCoef(hit->gameMaterialGet()) > kSolidCoefficient) break;
    }

    bool hostile = false;  // (the DLL's local: 0 until the hit says otherwise)
    bool targetKept = false;

    if (hit) {
        if ((hit->shapeQueryFlagsGet() & kZombieShapeQueryFlag) == 0) {
            // Not a zombie's shape: only an animal (a GPE_Raven, 0x1004EA90) that is alive
            const GPE_Raven* animal = instanceOf<GPE_Raven>(hit->objectGet());

            hostile = animal && !animal->dead();
            targetKept = hostile;
        } else {
            // A zombie's shape: hostile unless the FIRST hit's puppet is in category 6 or its actor is dead
            hostile = true;
            targetKept = true;

            if (BunnyPuppet* puppet = instanceOf<BunnyPuppet>(result->hitGet(0)->objectGet())) {
                if (puppet->category(kExcludedActionCategory)) {
                    hostile = false;
                    targetKept = false;
                } else if (const Actor* actor = dynamic_cast<const Actor*>(puppet->entity())) {
                    if (actor->health() <= 0.0f || CoopLink::replicaDead(*actor)) {
                        hostile = false;
                        targetKept = false;
                    }
                }
            }
        }

        // 0x1000B810: the object under the crosshair kept (+0x604), the hit's own
        if (targetKept) crosshairTarget_ = g_AIFunctionTable->OBJ_ObjRefGet(hit->objectGet());
    }

    crosshairHostileSet(hostile);  // vt+0x140

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
}

OBJ* Weapon_Entity::crosshairTargetObject() const {
    return crosshairTarget_ ? g_AIFunctionTable->SCR_ObjRefResolve(crosshairTarget_) : nullptr;
}

void Weapon_Entity::crosshairHostileSet(bool hostile) {
    // 0x10052C60: for an owner with a game player, the HUD's current crosshair's second set of frames (vt+0x1C)
    if (!gamePlayer(owner_)) return;

    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->alternateSet(hostile);
    }
}

bool Weapon_Entity::crosshairAlphaUpdate(Hud& hud) {
    // The alpha (+0x60C). With crosshair 0 and not aiming: by the playable actor's (vt+0x12C)
    // speed over its maximum (vt+0x6C / vt+0x64): 0 while it runs (behaviour 0x2D), eased halfway
    // to 1 each update below half the maximum or unless the stick is pushed forward (its length at
    // least 0.06, y > 0 and |y| > |x| × 1.025), else 1 − f with f = (ratio − 0.5) × 2, past 0.4
    // (f − 0.4) × 1.6666666; kept to 0..1. Otherwise 1, sent while aiming a melee weapon (types 6,
    // 0x15, 0x16)
    if (hud.crosshairIndex() == 0 && !aiming_) {
        Entity* playable = owner_->playableGet();
        if (!playable) return false;  // (the DLL calls through a null playable actor)

        const f32 ratio = playable->speed() / playable->maxSpeed();
        Gear::Vec3 stick{};
        stickRead(owner_, stick);

        Crosshair* crosshair = hud.crosshair();
        if (static_cast<PlayableActor*>(playable)->behaviours().isRunning(kBehaviourRun)) {  // 0x1025DA10
            crosshairAlpha_ = 0.0f;
            if (crosshair) crosshair->alphaSet(0.0f);
        } else {
            const f32 stickLength = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);
            f32 alpha;
            if (!(ratio >= kAlphaRatioMin) || !(stickLength >= kAlphaStickLengthMin) || !(stick.y > 0.0f) ||
                !(std::fabs(stick.y) > std::fabs(stick.x) * kAlphaStickForwardBias)) {
                alpha = (1.0f - crosshairAlpha_) * 0.5f + crosshairAlpha_;
            } else {
                f32 fade = (ratio - 0.5f) * 2.0f;
                if (fade > kAlphaFadeKnee) fade = (fade - kAlphaFadeKnee) * kAlphaFadeSteepness;
                alpha = 1.0f - fade;
            }

            crosshairAlpha_ = alpha;
            if (alpha > 1.0f)
                crosshairAlpha_ = 1.0f;
            else if (0.0f > alpha)
                crosshairAlpha_ = 0.0f;

            if (crosshair) crosshair->alphaSet(crosshairAlpha_);  // vt+8
        }
    } else {
        crosshairAlpha_ = 1.0f;
        if (aiming_ && (m_WeaponType == kWeaponTypeBat || m_WeaponType == kWeaponTypeMelee16 ||
                        m_WeaponType == kWeaponTypeMelee15)) {
            if (Crosshair* crosshair = hud.crosshair()) crosshair->alphaSet(1.0f);
        }
    }

    return true;
}

void Weapon_Entity::crosshairFrameUpdate(Hud& hud) {
    // The frame (+0x5F0) by the owner's speed ratio (its vt+0x6C / vt+0x64)
    const f32 ratio = owner_->speed() / owner_->maxSpeed();
    if (crosshairKick_) {
        // A shot's kick (+0x5F9, from 0x10055620): from the minimum up to the maximum (× 0.75),
        // then halfway back when the ratio isn't negative; from above the maximum − 1, from the
        // maximum toward the maximum + 25 (× 0.85) until it passes the maximum + 24
        const i32 frameMax = crosshairFrameMax_;
        if (f32(frameMax - 1) >= crosshairFrame_) {
            if (!crosshairKickStarted_) {
                crosshairKickStarted_ = true;
                crosshairFrame_ = f32(crosshairFrameMin_);
            }

            const f32 frame = (f32(frameMax) - crosshairFrame_) * kKickRiseEase + crosshairFrame_;
            crosshairFrame_ = frame;
            if (!(frame < f32(frameMax - 1))) {
                crosshairKickStarted_ = crosshairKick_ = false;
                if (!(ratio < 0.0f))
                    crosshairFrame_ = (f32(frameMax) - f32(crosshairFrameMin_)) * 0.5f + f32(crosshairFrameMin_);
            }
        } else {
            if (!crosshairKickStarted_) {
                crosshairKickStarted_ = true;
                crosshairFrame_ = f32(frameMax);
            }

            const f32 frame = (f32(frameMax) + kKickFallReach - crosshairFrame_) * kKickFallEase + crosshairFrame_;
            crosshairFrame_ = frame;
            if (!(frame < f32(frameMax + kKickFallEnd))) crosshairKickStarted_ = crosshairKick_ = false;
        }
    } else if (!crosshairLowering_) {
        // Toward the maximum by m_Crosshair_Dispersion_SpeedBlendUp(ratio) a frame; toward the
        // minimum by m_Crosshair_Dispersion_SpeedBlendDown when that's 0, the ratio is 0, or the
        // ratio fell by more than 0.01 with the stick under 0.1
        // 0x10011490
        const f32 blendUp = g_AIFunctionTable->MTH_FloatCurve(m_Crosshair_Dispersion_SpeedBlendUp, ratio);
        const f32 ratioChange = ratio - crosshairRatio_;
        Gear::Vec3 stick{};
        const bool stickKnown = stickRead(owner_, stick);
        const bool still = kStillRatioDrop > ratioChange && stickKnown &&
                           kStillStickLength > std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);

        if (!(1e-07f < std::fabs(blendUp)) || !(1e-07f < std::fabs(ratio)) || still) {
            crosshairFrame_ =
                (f32(crosshairFrameMin_) - crosshairFrame_) * m_Crosshair_Dispersion_SpeedBlendDown + crosshairFrame_;
        } else {
            crosshairFrame_ = (f32(crosshairFrameMax_) - crosshairFrame_) * blendUp + crosshairFrame_;
        }
    }

    crosshairRatio_ = ratio;

    // vt+0x10 with the frame truncated (fistp, the rounding control's chop)
    if (Crosshair* current = hud.crosshair()) current->frameSet(i32(crosshairFrame_));
}

void Weapon_Entity::aimingSet(bool on) {
    // 0x10057320: with an owner, aiming (+0x608) and the current crosshair hidden (vt+0x14(0));
    // aiming: m_Crosshair_Id current, the frame at its minimum, that crosshair hidden too; not
    // aiming: the lowering (+0x5FA), which the next update finishes
    if (!owner_) return;

    aiming_ = on;
    Hud* hud = gameHud();
    if (!hud) return;  // (the DLL reads through a null HUD)

    if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    if (!on) {
        crosshairLowering_ = true;
        return;
    }

    hud->crosshairIndexSet(u32(m_Crosshair_Id));
    crosshairFrame_ = f32(crosshairFrameMin_);
    if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
}

void Weapon_Entity::holsteredUpdate(f32 dt) {
    // 0x10053B80 (state 6's update, the context's dt): an owner whose game player is a later local
    // player (+0x48 ≠ 0) and the crosshairs allowed (0x10288BC0): the update; otherwise, for an
    // owner with a game player, the current crosshair hidden
    const Player* player = gamePlayer(owner_);
    const GameManager* gameManager = GameManager::instance();
    if (player && player->localIndex != 0 && gameManager && gameManager->crosshairShown()) {
        crosshairUpdate(dt);
        return;
    }

    if (!player) return;

    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    }
}

void Weapon_Entity::crosshairHolstered() {
    // 0x10053C70's part: an owner whose game player is a later local player (+0x48 ≠ 0): the frame
    // at its minimum, crosshair 0 current and shown
    const Player* player = gamePlayer(owner_);
    if (!player || player->localIndex == 0) return;

    crosshairFrame_ = f32(crosshairFrameMin_);
    Hud* hud = gameHud();
    if (!hud) return;

    hud->crosshairIndexSet(0);
    if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(true);
}

void Weapon_Entity::crosshairArmed() {
    // 0x10052CC0's part: the frame at its minimum, an update with no time (0x10052220(0)); (the
    // reload's HUD state, 0x10053DB0, and the GamePad's 0x1024A7E0: not mirrored); with the owner's
    // game player, crosshair 0 current and hidden
    crosshairFrame_ = f32(crosshairFrameMin_);
    crosshairUpdate(0.0f);
    if (!gamePlayer(owner_)) return;

    Hud* hud = gameHud();
    if (!hud) return;

    hud->crosshairIndexSet(0);
    if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
}

void Weapon_Entity::crosshairDisarmed() {
    // 0x10059120's part: when it's the weapon its owner's playable actor uses (vt+0x12C's +0xDE0),
    // the current crosshair hidden
    Entity* playable = owner_ ? owner_->playableGet() : nullptr;
    if (!gamePlayer(owner_) || !playable || static_cast<PlayableActor*>(playable)->weaponInUse() != this) return;

    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    }
}

// A weapon's puppets following its holder's (0x10059200): the first-person one while the holder's
// puppet is the first person's, the third-person one while it's the third person's, and the other
// kind's as the other puppet. docs/player.md, The survivor's puppets, The swap.
OBJ* Weapon_Entity::puppetOfContext(int kind) {
    // 0x10053960: the context's entry of the kind (1 the first, 2 the second); a template is copied
    // (OBJ_Duplicate) and the copy kept in its place (0x10057440)
    // (a nested ternary: as an if chain it compiles to other instructions)
    const size_t slot = (kind & 1) ? 0 : (kind & 2) ? 1 : 2;
    if (slot > 1) return nullptr;

    OBJ*& object = puppetsContext_[slot];
    if (!object && puppetsContextKeys_[slot]) object = g_ai_EngineInterface->objectGet(puppetsContextKeys_[slot]);
    if (!object) return nullptr;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsDuplicated(object) == 0) object = ai.OBJ_Duplicate(object);

    return object;
}

void Weapon_Entity::puppetsSetup() {
    // 0x10059200
    if (!owner_ || !owner_->puppet()) return;

    Puppet* holderMain = owner_->puppet()->puppetOfKind(0);  // the holder's main puppet
    if (!holderMain) return;

    Puppet* oldMain = puppet_;
    const int kind = holderMain->kind();
    bool created = false;

    if (!puppet_ || kind != puppet_->kind()) {
        if (puppet_) puppet_->controlSet(false, false);  // vt+0x84(0, 0)
        if (OBJ* object = puppetOfContext(kind)) {
            if (Weapon_Puppet* weaponPuppet = instanceOf<Weapon_Puppet>(object)) {  // 0x1004EB30
                puppetSet(weaponPuppet);  // 0x1025C780
                weaponPuppet->kindSet(kind);
                weaponPuppet->otherSet(nullptr);  // vt+0x9C(0)
                created = true;
            }
        }
    }

    auto* mainPuppet = dynamic_cast<Weapon_Puppet*>(puppet_);
    if (!mainPuppet) return;

    // The holder's other puppet (vt+0x98), its kind the weapon's other one's
    const auto* holderHuman = dynamic_cast<const HumanPuppet*>(holderMain);
    const HumanPuppet* holderOther = holderHuman ? holderHuman->other() : nullptr;
    Weapon_Puppet* other = mainPuppet->other();
    bool changed = created;

    if (!holderOther) {
        if (other) {
            other->controlSet(false, false);
            mainPuppet->otherSet(nullptr);
            changed = true;
        }
    } else {
        const int otherKind = holderOther->kind();
        if (!other || other->kind() != otherKind) {
            mainPuppet->otherSet(nullptr);
            if (OBJ* object = puppetOfContext(otherKind)) {
                if (Weapon_Puppet* otherPuppet = instanceOf<Weapon_Puppet>(object)) {
                    otherPuppet->kindSet(otherKind);
                    mainPuppet->otherSet(otherPuppet);
                    changed = true;
                }
            }
        }
    }

    if (!changed) return;

    mainPuppet->setActor(this);  // 0x10274B00
    mainPuppet->controlSet(true, true);  // vt+0x84(1, 1)
    mainPuppet->viewportSet(holderMain->viewportMask(), kAllViewportsMask);  // vt+0x150(the holder's vt+0x154(), −1)
    if (mainPuppet != oldMain && oldMain) mainPuppet->stateFrom(*oldMain);  // vt+0xA0
}

}  // namespace Rabbids
