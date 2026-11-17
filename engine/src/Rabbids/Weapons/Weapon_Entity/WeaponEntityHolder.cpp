#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudCrosshair.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

// WeaponEntityHolder (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   weapon_entity_crosshair.cpp                   (no class of its own)
//   weapon_entity_puppets.cpp                     (no class of its own)

namespace Rabbids {

// rabbids::Weapon_Entity's crosshair: the HUD's current crosshair (Rabbids/UserInterface/Hud/HudCrosshair.h) as a
// weapon with an owner drives it every update (0x100502C0 -> 0x10052220): shown at the weapon's
// m_Crosshair_RatioScreenPosition, its alpha by the holder's speed (fading as the player walks
// forward, 0 while running; 1 while aiming a melee weapon), its frame by the speed through
// m_Crosshair_Dispersion_SpeedBlendUp (a shot's kick to the top), and which one is current by the
// aim (0x10057320) and the states' enters. docs/formats/fire.md 7.5.
namespace {

// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84) bit 12 (the Wii Remote's pointer: the crosshair
// placed by the owner's vt+0x12C instead) is clear: there's no game flow
constexpr bool kFlag12 = false;

// The owner's game player (its +0x328: rabbids::Actor's; the player's)
Player* gamePlayer(Entity* owner) {
    Entity* p = owner ? owner->playableGet() : nullptr;
    return p ? static_cast<PlayableActor*>(p)->player() : nullptr;
}

// The move stick through the game player's input map (+0x34): read when the pad's index (+4)
// isn't −1, the game manager reads it (0x10288D60), the stick's flag 0x10000 is enabled on the
// map's page 0 (+0x250, +8 + page × 8) and the map has the device (+0x6C, vt+0x18). [I] The
// player manager stands in for the input map (docs/deviations.md T10): its keys' stick, as the
// player's controller read it this frame
bool stickRead(Entity* owner, Gear::Vec3& stick) {
    const GameManager* gm = GameManager::instance();
    if (gm && !gm->stickRead()) return false;
    Entity* p = owner ? owner->playableGet() : nullptr;
    if (!p) return false;
    stick = static_cast<PlayableActor*>(p)->input().stick;

    return true;
}

}  // namespace

void Weapon_Entity::crosshairCheck(f32 dt) {
    // 0x100502C0's HUD part: without the game manager or with the crosshairs not allowed
    // (0x10288BC0), the current crosshair hidden for an owner with a game player; else the update
    // (the DLL reads the owner's +0x328 without checking the owner: [I] here nothing without one)
    const GameManager* gm = GameManager::instance();
    if (!gm || !gm->crosshairShown()) {
        Hud* hud = gameHud();
        if (hud && gamePlayer(owner_))
            if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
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

    // The alpha (+0x60C). With crosshair 0 and not aiming: by the playable actor's (vt+0x12C)
    // speed over its maximum (vt+0x6C / vt+0x64): 0 while it runs (behaviour 0x2D), eased halfway
    // to 1 each update below half the maximum or unless the stick is pushed forward (its length at
    // least 0.06, y > 0 and |y| > |x| × 1.025), else 1 − f with f = (ratio − 0.5) × 2, past 0.4
    // (f − 0.4) × 1.6666666; kept to 0..1. Otherwise 1, sent while aiming a melee weapon (types 6,
    // 0x15, 0x16)
    if (hud->crosshairIndex() == 0 && !aiming_) {
        Entity* pa = owner_->playableGet();
        if (!pa) return;  // (the DLL calls through a null playable actor)
        const f32 ratio = pa->speed() / pa->maxSpeed();
        Gear::Vec3 stick{};
        stickRead(owner_, stick);
        Crosshair* c = hud->crosshair();
        if (static_cast<PlayableActor*>(pa)->behaviours().isRunning(0x2D)) {  // 0x1025DA10
            crosshairAlpha_ = 0.0f;
            if (c) c->alphaSet(0.0f);
        } else {
            const f32 len = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);
            f32 a;
            if (!(ratio >= 0.5f) || !(len >= 0.06f) || !(stick.y > 0.0f) ||
                !(std::fabs(stick.y) > std::fabs(stick.x) * 1.025f)) {
                a = (1.0f - crosshairAlpha_) * 0.5f + crosshairAlpha_;
            } else {
                f32 f = (ratio - 0.5f) * 2.0f;
                if (f > 0.4f) f = (f - 0.4f) * 1.6666666f;
                a = 1.0f - f;
            }

            crosshairAlpha_ = a;
            if (a > 1.0f)
                crosshairAlpha_ = 1.0f;
            else if (0.0f > a)
                crosshairAlpha_ = 0.0f;
            if (c) c->alphaSet(crosshairAlpha_);  // vt+8
        }
    } else {
        crosshairAlpha_ = 1.0f;
        if (aiming_ && (m_WeaponType == 6 || m_WeaponType == 0x16 || m_WeaponType == 0x15))
            if (Crosshair* c = hud->crosshair()) c->alphaSet(1.0f);
    }

    // The aim's end (+0x5FA): the frame eased toward its minimum (× 0.6); once under the minimum
    // + 50 (always, the first update), the current crosshair hidden, crosshair 0 current at its
    // minimum frame and hidden too
    if (crosshairLowering_) {
        const f32 f = (f32(crosshairFrameMin_) - crosshairFrame_) * 0.6f + crosshairFrame_;
        crosshairFrame_ = f;
        if (f32(crosshairFrameMin_ + 0x32) > f) {
            crosshairLowering_ = false;
            if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
            hud->crosshairIndexSet(0);
            crosshairFrame_ = f32(crosshairFrameMin_);
            if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
        }
    }

    // With a game player and a current crosshair: shown at m_Crosshair_RatioScreenPosition (vt+0x14,
    // vt+4); (the game flags' bit 12: the owner's vt+0x12C instead)
    if (!gamePlayer(owner_)) return;
    Crosshair* c = hud->crosshair();
    if (!c) return;
    if (!kFlag12) {
        c->visibleSet(true);
        c->positionSet(m_Crosshair_RatioScreenPosition_X, crosshairY_);
    }

    // 0x10052220 -> 0x102AABF0(7): while the sniper application is in its shown phase
    // (+0xD0 bit 4) and m_currentType (+0xD8) is 1, hide the ordinary crosshair. The
    // scope movie remains visible; the rest of the HUD is unaffected.
    if (const DRCManager* drc = DRCManager::instance())
        if (const auto* sniper = dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kSniper)))
            if (sniper->hidesWeaponCrosshair()) c->visibleSet(false);
    // Without bit 4, the original rays along aim for the entity under the crosshair (+0x604)
    // and changes the frames for a hostile target (vt+0x140 -> 0x10052C60); still unmirrored.

    // The frame (+0x5F0) by the owner's speed ratio (its vt+0x6C / vt+0x64)
    const f32 ratio = owner_->speed() / owner_->maxSpeed();
    if (crosshairKick_) {
        // A shot's kick (+0x5F9, from 0x10055620): from the minimum up to the maximum (× 0.75),
        // then halfway back when the ratio isn't negative; from above the maximum − 1, from the
        // maximum toward the maximum + 25 (× 0.85) until it passes the maximum + 24
        const i32 top = crosshairFrameMax_;
        if (f32(top - 1) >= crosshairFrame_) {
            if (!crosshairKickStarted_) {
                crosshairKickStarted_ = true;
                crosshairFrame_ = f32(crosshairFrameMin_);
            }

            const f32 f = (f32(top) - crosshairFrame_) * 0.75f + crosshairFrame_;
            crosshairFrame_ = f;
            if (!(f < f32(top - 1))) {
                crosshairKickStarted_ = crosshairKick_ = false;
                if (!(ratio < 0.0f))
                    crosshairFrame_ = (f32(top) - f32(crosshairFrameMin_)) * 0.5f + f32(crosshairFrameMin_);
            }
        } else {
            if (!crosshairKickStarted_) {
                crosshairKickStarted_ = true;
                crosshairFrame_ = f32(top);
            }

            const f32 f = (f32(top) + 25.0f - crosshairFrame_) * 0.85f + crosshairFrame_;
            crosshairFrame_ = f;
            if (!(f < f32(top + 0x18))) crosshairKickStarted_ = crosshairKick_ = false;
        }
    } else if (!crosshairLowering_) {
        // Toward the maximum by m_Crosshair_Dispersion_SpeedBlendUp(ratio) a frame; toward the
        // minimum by m_Crosshair_Dispersion_SpeedBlendDown when that's 0, the ratio is 0, or the
        // ratio fell by more than 0.01 with the stick under 0.1
        const f32 k = g_AIFunctionTable->MTH_FloatCurve(m_Crosshair_Dispersion_SpeedBlendUp, ratio);  // 0x10011490
        const f32 d = ratio - crosshairRatio_;
        Gear::Vec3 stick{};
        const bool read = stickRead(owner_, stick);
        const bool still =
            -0.01f > d && read && 0.1f > std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);

        if (!(1e-07f < std::fabs(k)) || !(1e-07f < std::fabs(ratio)) || still)
            crosshairFrame_ =
                (f32(crosshairFrameMin_) - crosshairFrame_) * m_Crosshair_Dispersion_SpeedBlendDown + crosshairFrame_;
        else
            crosshairFrame_ = (f32(crosshairFrameMax_) - crosshairFrame_) * k + crosshairFrame_;
    }

    crosshairRatio_ = ratio;

    // vt+0x10 with the frame truncated (fistp, the rounding control's chop)
    if (Crosshair* cur = hud->crosshair()) cur->frameSet(i32(crosshairFrame_));
}

void Weapon_Entity::aimingSet(bool on) {
    // 0x10057320: with an owner, aiming (+0x608) and the current crosshair hidden (vt+0x14(0));
    // aiming: m_Crosshair_Id current, the frame at its minimum, that crosshair hidden too; not
    // aiming: the lowering (+0x5FA), which the next update finishes
    if (!owner_) return;
    aiming_ = on;
    Hud* hud = gameHud();
    if (!hud) return;  // (the DLL reads through a null HUD)
    if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
    if (!on) {
        crosshairLowering_ = true;
        return;
    }

    hud->crosshairIndexSet(u32(m_Crosshair_Id));
    crosshairFrame_ = f32(crosshairFrameMin_);
    if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
}

void Weapon_Entity::holsteredUpdate(f32 dt) {
    // 0x10053B80 (state 6's update, the context's dt): an owner whose game player is a later local
    // player (+0x48 ≠ 0) and the crosshairs allowed (0x10288BC0): the update; otherwise, for an
    // owner with a game player, the current crosshair hidden
    const Player* gp = gamePlayer(owner_);
    const GameManager* gm = GameManager::instance();
    if (gp && gp->localIndex != 0 && gm && gm->crosshairShown()) {
        crosshairUpdate(dt);
        return;
    }

    if (!gp) return;
    if (Hud* hud = gameHud())
        if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
}

void Weapon_Entity::crosshairHolstered() {
    // 0x10053C70's part: an owner whose game player is a later local player (+0x48 ≠ 0): the frame
    // at its minimum, crosshair 0 current and shown
    const Player* gp = gamePlayer(owner_);
    if (!gp || gp->localIndex == 0) return;
    crosshairFrame_ = f32(crosshairFrameMin_);
    Hud* hud = gameHud();
    if (!hud) return;
    hud->crosshairIndexSet(0);
    if (Crosshair* c = hud->crosshair()) c->visibleSet(true);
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
    if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
}

void Weapon_Entity::crosshairDisarmed() {
    // 0x10059120's part: when it's the weapon its owner's playable actor uses (vt+0x12C's +0xDE0),
    // the current crosshair hidden
    Entity* p = owner_ ? owner_->playableGet() : nullptr;
    if (!gamePlayer(owner_) || !p || static_cast<PlayableActor*>(p)->weaponInUse() != this) return;
    if (Hud* hud = gameHud())
        if (Crosshair* c = hud->crosshair()) c->visibleSet(false);
}

// A weapon's puppets following its holder's (0x10059200): the first-person one while the holder's
// puppet is the first person's, the third-person one while it's the third person's, and the other
// kind's as the other puppet. docs/player.md, The survivor's puppets, The swap.
OBJ* Weapon_Entity::puppetOfContext(int kind) {
    // 0x10053960: the context's entry of the kind (1 the first, 2 the second); a template is copied
    // (OBJ_Duplicate) and the copy kept in its place (0x10057440)
    const size_t i = (kind & 1) ? 0 : (kind & 2) ? 1 : 2;
    if (i > 1) return nullptr;
    OBJ*& o = puppetsContext_[i];
    if (!o && puppetsContextKeys_[i]) o = g_ai_EngineInterface->objectGet(puppetsContextKeys_[i]);
    if (!o) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsDuplicated(o) == 0) o = ai.OBJ_Duplicate(o);

    return o;
}

void Weapon_Entity::puppetsSetup() {
    // 0x10059200
    if (!owner_ || !owner_->puppet()) return;
    Puppet* hp = owner_->puppet()->puppetOfKind(0);  // the holder's main puppet
    if (!hp) return;
    Puppet* oldMain = puppet_;
    const int kind = hp->kind();
    bool created = false;

    if (!puppet_ || kind != puppet_->kind()) {
        if (puppet_) puppet_->controlSet(false, false);  // vt+0x84(0, 0)
        if (OBJ* o = puppetOfContext(kind))
            if (Weapon_Puppet* p = instanceOf<Weapon_Puppet>(o)) {  // 0x1004EB30
                puppetSet(p);                                      // 0x1025C780
                p->kindSet(kind);
                p->otherSet(nullptr);  // vt+0x9C(0)
                created = true;
            }
    }

    auto* main = dynamic_cast<Weapon_Puppet*>(puppet_);
    if (!main) return;

    // The holder's other puppet (vt+0x98), its kind the weapon's other one's
    const auto* hh = dynamic_cast<const HumanPuppet*>(hp);
    const HumanPuppet* holderOther = hh ? hh->other() : nullptr;
    Weapon_Puppet* other = main->other();
    bool changed = created;

    if (!holderOther) {
        if (other) {
            other->controlSet(false, false);
            main->otherSet(nullptr);
            changed = true;
        }
    } else {
        const int otherKind = holderOther->kind();
        if (!other || other->kind() != otherKind) {
            main->otherSet(nullptr);
            if (OBJ* o = puppetOfContext(otherKind))
                if (Weapon_Puppet* q = instanceOf<Weapon_Puppet>(o)) {
                    q->kindSet(otherKind);
                    main->otherSet(q);
                    changed = true;
                }
        }
    }

    if (!changed) return;
    main->setActor(this);                             // 0x10274B00
    main->controlSet(true, true);                     // vt+0x84(1, 1)
    main->viewportSet(hp->viewportMask(), 0xFFFFFFFFu);  // vt+0x150(the holder's vt+0x154(), −1)
    if (main != oldMain && oldMain) main->stateFrom(*oldMain);  // vt+0xA0
}

}  // namespace Rabbids
