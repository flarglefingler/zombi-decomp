#include <cmath>
#include <cstdlib>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/Random.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// HumanPuppetFPSMotion (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   HumanPuppetFPSMotion.cpp        (no class of its own)
//   HumanPuppetFPSMotion.cpp     (no class of its own)
//   HumanPuppetFPSMotion.cpp (no class of its own)
//   HumanPuppetFPSMotion.cpp        (no class of its own)

namespace Rabbids {

// rabbids::HumanPuppetFPS's crouch: the switch between standing and crouched, its headroom test,
// the DYN's head and torso spheres sliding down to the feet sphere, and the hips curves that lower
// the body (0x10077E10, from the IK 0x10079530), then the clock (0x10076760). docs/player.md,
// Crouch.
namespace {
constexpr i64 kSignalNoCrouch = 6009;  // 0x1779: an action with this signal list keeps the body up
constexpr i32 kGrabCrouchEscape = 0x10B;
constexpr Gear::Vec3 kX{1, 0, 0}, kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0D0 / C0DC / C0E8

f32 curveAt(MathCurve* c, f32 t) { return g_AIFunctionTable->MTH_FloatCurve(c, t); }
f32 curveMaxX(MathCurve* c) { return g_AIFunctionTable->MTH_FloatCurveMaxXGet(c); }
}  // namespace

bool HumanPuppetFPS::crouchAllowed() const {
    // FUN_10075D00
    if (signalNow(kSignalNoCrouch)) return false;
    return (actions_.customFlags() & 0x40u) == 0 && actions_.action() != kGrabCrouchEscape;
}

bool HumanPuppetFPS::headroomBlocked() {
    // 0x10077E10: from 0.4 m (the head sphere's radius + 0.05) over the feet to the head sphere's
    // standing centre, through the object's axes (OBJ_VecLocalToGlobal), a sphere of the head's
    // radius; blocked when it hits before 0.9 of that local length. The stable branch makes the
    // shape through 0x10062230 and runs it with 0x10064DA0 (world 0, one hit); the switch branch
    // makes the same calls itself.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 c = head_.radius + 0.05f;
    Gear::Vec3 a{0.0f, 0.0f, c};

    ai.OBJ_VecLocalToGlobal(object, &a, &a);
    const Gear::Vec3 p = position();
    a = {a.x + p.x, p.y + a.y, p.z + a.z};
    Gear::Vec3 b = head_.centre;
    ai.OBJ_VecLocalToGlobal(object, &b, &b);
    b = {b.x + p.x, p.y + b.y, p.z + b.z};
    if (std::fabs(b.x - a.x) <= 1e-07f && std::fabs(b.y - a.y) <= 1e-07f && std::fabs(b.z - a.z) <= 1e-07f)
        return false;
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();
    physics::SphereSweep* sweep = physics.sphereSweepNew();
    const Gear::Vec3 delta{b.x - a.x, b.y - a.y, b.z - a.z};

    sweep->set(head_.radius, &a, &delta);
    params->ignoreObject(object);
    params->queryMaskSet(2, 0);  // +0x10 = 2, +0x14 = 0
    physics::World* world = physics.worldGet(0);
    sweep->commit();
    params->commit();
    physics::Result* result = physics.castSphereSweepWorld(0, world, sweep, 1, params);
    physics.queriesRun(0);
    bool blocked = false;
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);

        // 0.9 of the local length: sqrt((−C.x)² + (−C.y)² + (c − C.z)²), 1.0 for the player
        const Gear::Vec3 cc = head_.centre;
        const f32 limit = std::sqrt(-cc.y * -cc.y + -cc.x * -cc.x + (c - cc.z) * (c - cc.z)) * 0.9f;
        if (hit && hit->distance < limit) blocked = true;
    }

    // 0x10062630
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);

    return blocked;
}

void HumanPuppetFPS::crouchUpdate(Gear::Vec3& hips) {
    // 0x10077E10's crouch part
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 c = head_.radius + 0.05f;  // 0.35f + 0.05f = 0.4f
    if (crouchRequested_ == crouchApplied_) {
        if (crouchRequested_ && standTest_) {
            // Crouched with a stand-up pending: the headroom, every frame (none with custom flag
            // 0x100)
            canStand_ = true;
            if ((actions_.customFlags() & 0x100u) == 0) {
                if (headroomBlocked()) canStand_ = false;
            } else {
                canStand_ = false;
            }
        }
    } else if (!crouchApplied_) {
        // Stand -> crouch: from the mirrored point of a stand-up that hadn't finished (Up_Z's end)
        bool remapped = false;
        if (m_IK_CrouchingUp_HipsCurve[2] && m_IK_CrouchingDown_HipsCurve[2]) {
            const f32 upMax = curveMaxX(m_IK_CrouchingUp_HipsCurve[2]);
            if (crouchT_ < upMax) {
                crouchT_ = (1.0f - crouchT_ / curveMaxX(m_IK_CrouchingUp_HipsCurve[2])) *
                           curveMaxX(m_IK_CrouchingDown_HipsCurve[2]);
                remapped = true;
            }
        }

        if (!remapped) crouchT_ = 0.0f;
        crouchApplied_ = crouchRequested_;
    } else {
        // Crouch -> stand, only with headroom (the custom flag 0x100 isn't tested here)
        canStand_ = true;
        if (headroomBlocked()) canStand_ = false;
        if (canStand_) {
            // The head and torso spheres back on
            ai.DYN_ZDMFlagsSet(dyn_, head_.index, 0, 2);
            ai.DYN_ZDMFlagsSet(dyn_, torso_.index, 0, 2);
            bool remapped = false;
            if (m_IK_CrouchingDown_HipsCurve[2] && m_IK_CrouchingUp_HipsCurve[2]) {
                const f32 downMax = curveMaxX(m_IK_CrouchingDown_HipsCurve[2]);
                if (crouchT_ < downMax) {
                    // (Down_Z's end, 0.7 s, though the curve settles at 0.5 s: docs/known-bugs.md)
                    crouchT_ = (1.0f - crouchT_ / curveMaxX(m_IK_CrouchingDown_HipsCurve[2])) *
                               curveMaxX(m_IK_CrouchingUp_HipsCurve[2]);
                    remapped = true;
                }
            }

            if (!remapped) crouchT_ = 0.0f;
            crouchApplied_ = crouchRequested_;
        }
        // (blocked: still crouched, the request pending, tested again next frame)
    }

    const f32 t = crouchT_;
    auto add = [&](MathCurve* curve, Gear::Vec3 axis) {
        if (!curve) return;
        const f32 v = curveAt(curve, t);
        hips = {v * axis.x + hips.x, v * axis.y + hips.y, v * axis.z + hips.z};
    };

    if (!crouchApplied_) {
        // Standing, or rising: the Up hips curves and the spheres sliding back up over 0.5 s, while
        // a stand-up's test is on and passed
        if (standTest_ && canStand_) {
            if (crouchAllowed()) {
                add(m_IK_CrouchingUp_HipsCurve[0], kX);
                add(m_IK_CrouchingUp_HipsCurve[1], kY);
                add(m_IK_CrouchingUp_HipsCurve[2], kZ);
            }

            f32 k = t * 2.0f;
            if (1.0f - k < 0.0f) k = 1.0f;
            f32 f = k < 0.0f ? 0.0f : k;
            if (1.0f - k < 0.0f) f = 1.0f;
            const Gear::Vec3 hc{head_.centre.x * f, head_.centre.y * f, (head_.centre.z - c) * f + c};
            ai.DYN_ZDMLocalPosSet(dyn_, head_.index, &hc);
            const Gear::Vec3 tc{torso_.centre.x * f, torso_.centre.y * f, (torso_.centre.z - c) * f + c};
            ai.DYN_ZDMLocalPosSet(dyn_, torso_.index, &tc);
            if (1.0f <= k) standTest_ = false;  // the rise is over
        }
    } else {
        // Crouched, or going down: the Down hips curves; the spheres slide to (0, 0, 0.4) over
        // 0.5 s and are off after it
        if (crouchAllowed()) {  // (inline here, the same tests)
            add(m_IK_CrouchingDown_HipsCurve[0], kX);
            add(m_IK_CrouchingDown_HipsCurve[1], kY);
            add(m_IK_CrouchingDown_HipsCurve[2], kZ);
        }

        if (1.0f < t * 2.0f) {
            ai.DYN_ZDMFlagsSet(dyn_, head_.index, 2, 0);
            ai.DYN_ZDMFlagsSet(dyn_, torso_.index, 2, 0);
        }

        auto lerpDown = [&](const Zdm& z) {
            f32 k = t * 2.0f;
            if (1.0f - k < 0.0f) k = 1.0f;
            f32 f = k < 0.0f ? 0.0f : k;
            if (1.0f - k < 0.0f) f = 1.0f;
            const Gear::Vec3 v{-z.centre.x * f + z.centre.x, -z.centre.y * f + z.centre.y,
                               (c - z.centre.z) * f + z.centre.z};
            ai.DYN_ZDMLocalPosSet(dyn_, z.index, &v);
        };

        lerpDown(head_);
        lerpDown(torso_);
    }
}

void HumanPuppetFPS::crouchClock(f32 dt, Gear::Vec3& armsOffset) {
    // 0x10076760's crouch part: the "_Camera" curves move the arms (Spine2) by −curve along the
    // object's axes, while standing only with can-stand (+0x6D2); then the clock advances, the only
    // place it does
    if (crouchT_ < 0.0f) return;
    if (!crouchApplied_ && !canStand_) return;  // frozen
    MathCurve* const* curves = crouchApplied_ ? m_IK_CrouchingDown_CameraCurve : m_IK_CrouchingUp_CameraCurve;
    if (crouchAllowed()) {
        const Gear::Vec3 x = right(), y = sight(), z = up();  // the object's vt+0x24 / +0x2C / +0x34
        for (int i = 0; i < 3; i++) {
            if (!curves[i]) continue;
            const f32 v = curveAt(curves[i], crouchT_);
            const Gear::Vec3 axis = i == 0 ? x : (i == 1 ? y : z);
            armsOffset = {armsOffset.x - v * axis.x, armsOffset.y - v * axis.y, armsOffset.z - v * axis.z};
        }
    }

    crouchT_ = crouchT_ + dt;
}

// rabbids::HumanPuppetFPS's footsteps (0x10075D60) and the Puppet base's footstep and surface
// sounds (0x102745D0, 0x10274760): docs/player.md, Footsteps.
namespace {
constexpr Gear::Vec3 kUp{0, 0, 1};  // DAT_1035C0E8
constexpr i32 kMaterialSwitch = 4;  // the Material switch variable (Variables_SWITCH.sva)
}  // namespace

void HumanPuppetFPS::footsteps(f32 dt) {
    // 0x10075D60. Off the ground (vt+0x164) or in an action whose item has custom flag 0x400
    // (vt+0x118), no steps and both clocks back to 0.
    if (!onGround() || (actions_.customFlags() & 0x400)) {
        stepTime_ = 0;
        spinTime_ = 0;
        return;
    }

    if (speed_ <= 1e-07f) {  // vt+0xAC: turning in place
        f32 d = -1.0f;
        if (m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed) {
            d = evalCurve(m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed, std::fabs(yawSpeed_),
                          0.0f);  // vt+0xD0, FUN_10011490
            if (0.0f < d) {
                f32 t = dt + spinTime_;
                if (3600.0f - t < 0.0f) t = 3600.0f;
                spinTime_ = t;
            } else {
                spinTime_ = 0;
            }
        } else {
            spinTime_ = 0;
        }

        if (0.0f <= d && d <= spinTime_) {
            // A scuff every ScuffFrequency-th step (a counter that starts at 0 never gives one)
            i32 type = 0;
            spinTime_ = 0;
            if (scuffCount_ != 0 && --scuffCount_ == 0) {
                type = 4;
                scuffCount_ = m_SpinningTopFootsteps_ScuffFrequency;
            }

            footstepPlay(type);
        }

        stepTime_ = 0;
        return;
    }

    f32 d = -1.0f;
    if (!m_Footsteps_DelayToPlayFSFromSpeed) {
        stepTime_ = 0;
    } else {
        d = evalCurve(m_Footsteps_DelayToPlayFSFromSpeed, speed_, 0.0f);
        if (d <= 0.0f)
            stepTime_ = 0;
        else
            stepTime_ = dt + stepTime_;
    }

    if (0.0f <= d) {
        // The foley FolleyDelay (−0.05 s) before the step, once per step; then the step, the
        // other foot next
        if (m_Footsteps_FolleyDelay + d <= stepTime_ && !foleyDone_) {
            footstepPlay(gait_ == 1 ? 10 + (stepRight_ ? 1 : 0) : 6 + (stepRight_ ? 1 : 0));  // vt+0x1A4
            foleyDone_ = true;
        }

        if (d <= stepTime_) {
            const i32 type = gait_ == 1 ? 8 + (stepRight_ ? 1 : 0) : (stepRight_ ? 1 : 0);
            stepTime_ = 0;
            footstepPlay(type);
            foleyDone_ = false;
            stepRight_ = !stepRight_;
            spinTime_ = 0;

            return;
        }
    }

    spinTime_ = 0;
}

void Puppet::footstepPlay(i32 type) {
    // Puppet 0x102745D0. The player's branch (its actor's type, +0x54, is 0x15): the object's
    // position (not the feet's bones), and the type's PC_Gen_Sfx item. Any other actor's (the
    // zombies'): the foot's bone in the world (SKL_GlobalTranslationGet on +0x1FC: 0 / 4 the left
    // foot's, 1 / 5 the right's, 2 and 3 the hands' for the crawl; the object's position for the
    // others) and the walk (5), crawl (0x13) or scuff (4) item of the kit of rank 0 (the merged
    // voice kit, whose bank holds them), nothing for the others
    const i32 actorType = actor_ ? actor_->type() : -1;
    Gear::Vec3 pos{};
    i32 item = -1;

    if (actorType == 0x15) {
        pos = object->posGet();  // vt+0x18
        switch (type) {
            case 0:
                item = 0;
                break;        // Walk_L_SWITCH
            case 4:
            case 5:
                item = 4;
                break;        // Scuff_SWITCH
            case 6:
                item = 70;
                break;       // PC_Fol_Walk_L
            case 7:
                item = 71;
                break;       // PC_Fol_Walk_R
            case 8:
                item = 2;
                break;        // Run_L
            case 9:
                item = 3;
                break;        // Run_R
            case 10:
                item = 72;
                break;      // PC_Fol_Run_L
            case 11:
                item = 73;
                break;      // PC_Fol_Run_R
            default:
                item = 1;
                break;       // Walk_R_SWITCH (1 and the others)
        }
    } else {
        u32 bone = 0xFFFFFFFFu;
        switch (type) {
            case 0:
            case 4:
                bone = 0x58988870u;
                break;
            case 1:
            case 5:
                bone = 0x9B14362Cu;
                break;
            case 2:
                bone = 0xB675F36Cu;
                break;
            case 3:
                bone = 0x75F94D30u;
                break;
            default:
                break;
        }

        g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, i64(i32(bone)), &pos);
        switch (type) {
            case 0:
            case 1:
                item = 5;
                break;     // Zmb_Bsc_Sfx_Fs_Wlk_SWITCH
            case 2:
            case 3:
                item = 0x13;
                break;  // Zmb_Bsc_Sfx_Fs_Prn_SWITCH
            case 4:
            case 5:
                item = 4;
                break;     // Zmb_Bsc_Sfx_Fs_Scf_Concrete
            default:
                break;
        }
    }

    surfaceSoundPlay(item, pos, 0);
}

void Puppet::surfaceSoundPlay(i32 item, Gear::Vec3& pos, i32 kitRank) {
    // Puppet 0x10274760
    i32 m;
    const f32 depth = waterDepth();  // +0x294 (+0x28C: in water)
    if (!inWater() || depth <= 0.01f) {
        // The GMatManager's ray from 0.3 m up, straight down (it starts at 0.8 m and ends 0.7 m
        // below the feet), the puppet's own bodies ignored; no surface (0 Generique, or no hit)
        // keeps the last one
        const Gear::Vec3 dir{kUp.x * -1.0f, kUp.y * -1.0f, kUp.z * -1.0f};
        const Gear::Vec3 start{pos.x + kUp.x * 0.3f, pos.y + kUp.y * 0.3f, pos.z + kUp.z * 0.3f};
        OBJ* hitObject = nullptr;
        const GMatManager* gmat = GMatManager::instance();

        m = gmat ? i32(gmat->groundRay(start, dir, object, &hitObject, &pos)) : 0;
        if (m < 1) m = lastMaterial_;
    } else if (u32(waterMaterial() - 0x12) < 2) {
        // In water (no ray: `pos` stays the foot's or the object's): for the water types 0x12 /
        // 0x13 (+0x29C) by the depth, Water_Shallow (22) to 0.36 m, Water_Medium (18) to 0.72,
        // Water_Deep (17) deeper
        if (depth <= 0.72f)
            m = depth <= 0.36f ? 0x16 : 0x12;
        else
            m = 0x11;
    } else {
        m = 0x12;  // another (the mud, 20): Water_Medium
    }

    if (item != -1) {
        lastMaterial_ = m;
        playSound(item, stepSounds_, kMaterialSwitch, m, 0);  // 0x10274DE0 into +0x1A0

        // The rain's wet add: for the player (the actor's m_type 0x15) while it rains (the AI
        // manager's +0x84, the weather, its +0xDC above 0: under cover too), item 14
        // (PC_Fs_Male_Walk_WetAdd) of the kit of that rank into +0x18C (0x10039F00), then the
        // follow (+0x1CC) on that list (0x10039CE0)
        const Entity* actor = entity();
        const WeatherManager* weather = WeatherManager::instance();
        if (actor && actor->type() == 0x15 && weather && weather->state() > 0) {
            sounds_.play(wetSounds_, 0xE, object, kitRank, false, i64(0xFFFFFFFFu), -1, -1, 0);
            if (followMode_ != 0)
                for (i32 instance : wetSounds_.instances)
                    g_slib_ai->instanceOwnerSet(instance, object, 1, 1, followMode_);
        }
    }

    // The footstep's visual effect: the normal template (+0x48) on a surface below 0x12 or above
    // 0x13 but 0x16, else the water's (+0x50) (the player's are null: nothing); when it resolves
    // (the reference's object, +4, loaded, +8 > 0: [I] the kit's model by its key), with a
    // probability curve (+0x60) the curve at the nearest player's distance from the puppet's object
    // (0x102DB110) against a draw of the generator, the effect made (0x102728D0) when the draw is
    // at most that: at `pos` (the ground ray's hit), the axes the identity's (DAT_1035C090), no
    // bone, can be destroyed
    const u32 fx = (m < 0x12 || (0x13 < m && m != 0x16)) ? m_Footstep_Normal_SFXTemplate : m_Footstep_Water_SFXTemplate;
    bool spawn = fx != 0 && g_ai_EngineInterface->objectGet(fx) != nullptr;
    if (spawn && m_Footstep_ProbabilityCurve) {
        f32 distance = 0.0f;
        if (PlayerManager* players = PlayerManager::instance()) players->nearestPlayer(object->posGet(), &distance);
        const f32 p = g_AIFunctionTable->MTH_FloatCurve(m_Footstep_ProbabilityCurve, distance);
        spawn = f32(i32(g_zd_Random.step())) * 7.629453e-06f <= p;
    }

    if (spawn) {
        Gear::Mat4 at = Gear::Mat4::identity();
        at.m[12] = pos.x;
        at.m[13] = pos.y;
        at.m[14] = pos.z;
        effectSpawn(fx, 0, &at, true);
    }
}

void Puppet::footstepEffectLoad(const reflx::View& puppet) {
    m_Footstep_Normal_SFXTemplate = puppet.keyField("m_Footstep_Normal_SFXTemplate").value_or(0);
    m_Footstep_Water_SFXTemplate = puppet.keyField("m_Footstep_Water_SFXTemplate").value_or(0);
    m_Footstep_ProbabilityCurve = curveGet(puppet.keyField("m_Footstep_ProbabilityCurve").value_or(0));
}

// rabbids::HumanPuppetFPS's idle variations: the first-person arms' fidgets (docs/formats/animation.md
// 5.2). m_GenericActionVariations lists, per action, the variations that may replace it after a
// delay (Weapon_Wait 39 -> Weapon_Variation_Wait_VR01 65). Every PlayAction arms one (0x100762D0's
// end); the animation update's timer (0x100765B0) plays the action again when it runs out, and the
// puppet's vt+0x148 (0x10076290) turns that into the variation (PuppetActions::pick).
namespace {
constexpr f32 kNoDelay = -1.0f;        // [0x103193E4]: no forced launch matched the action played before
constexpr f32 kShortestDelay = 0.001f; // [0x10320588]: a forced launch's delay is at least this

// A test-only switch (not the game's): ZD_NO_IDLE_VARIATIONS=1 leaves the variations unarmed, so
// the arming draws nothing from the gamecode's generator and its table. The checks whose outcome
// rides on a fixed run of draws (a shot's spread, which zombie spawns, a roamer's timings) set it,
// as they were recorded before the variations were mirrored (docs/engine.md, Debug variables).
bool idleVariationsDisabled() {
    static const bool off = Gear::switchGet("ZD_NO_IDLE_VARIATIONS") != nullptr;
    return off;
}
}  // namespace

void HumanPuppetFPS::idleVariationsRead(const reflx::View& puppet) {
    // rabbids::GenericActionVariation: AnimToReplace, AnimVariation (animVariation,
    // appearanceProbability, DelayToReplace_Min / _Max) and ForcedLaunchAnims (anim, delay)
    const size_t count = puppet.arraySize("m_GenericActionVariations");
    for (size_t i = 0; i < count; i++) {
        const reflx::View entry = puppet.element("m_GenericActionVariations", i);
        IdleVariations v;
        v.replaced = entry.i32Field("AnimToReplace").value_or(-1);
        const size_t variations = entry.arraySize("AnimVariation");
        for (size_t j = 0; j < variations; j++) {
            const reflx::View a = entry.element("AnimVariation", j);
            IdleVariation animation;
            animation.action = a.i32Field("animVariation").value_or(-1);
            animation.weight = a.i32Field("appearanceProbability").value_or(0);
            animation.delayMin = a.f32Field("DelayToReplace_Min").value_or(0.0f);
            animation.delayMax = a.f32Field("DelayToReplace_Max").value_or(0.0f);
            v.variations.push_back(animation);
        }

        const size_t forced = entry.arraySize("ForcedLaunchAnims");
        for (size_t j = 0; j < forced; j++) {
            const reflx::View f = entry.element("ForcedLaunchAnims", j);
            v.forced.push_back({f.i32Field("anim").value_or(-1), f.f32Field("delay").value_or(0.0f)});
        }

        idleVariations_.push_back(std::move(v));
    }
}

void HumanPuppetFPS::idleVariationsArm(i32 previousAction, i32 action) {
    // 0x100762D0, after the PlayAction: nothing armed, then every variation of the entries for
    // `action` that the kit has goes into the draw `appearanceProbability` times, each with the delay
    // of the entry's forced launch that comes from the action played before (at least 0.001 s), or
    // −1 when none does
    if (idleVariationsDisabled()) return;
    variationTimer_ = 0.0f;  // +0x828
    actions_.variationSet(-1, -1);  // +0x82C, +0x830
    std::vector<const IdleVariation*> draw;
    std::vector<f32> delays;
    for (const IdleVariations& entry : idleVariations_) {
        if (entry.replaced != action) continue;
        for (const IdleVariation& variation : entry.variations) {
            if (!hasAction(variation.action, false)) continue;  // 0x10272F90
            for (i32 n = 0; n < variation.weight; n++) {
                draw.push_back(&variation);
                f32 delay = kNoDelay;
                for (const IdleForcedLaunch& forced : entry.forced) {
                    if (previousAction == forced.from) {
                        delay = forced.delay;
                        if (delay - kShortestDelay < 0.0f) delay = kShortestDelay;
                    }

                    if (!(delay < 0.0f)) break;
                }

                delays.push_back(delay);
            }
        }
    }

    if (draw.empty()) return;

    // One of them by the gamecode's generator; its delay, or a draw between the variation's own
    // from the random table
    const i32 count = i32(draw.size());
    const i32 index = i32(g_zd_Random.step()) % count;
    const IdleVariation& chosen = *draw[size_t(index)];

    actions_.variationSet(-1, chosen.action);
    f32 delay = delays[size_t(index)];
    if (!(0.0f < delay)) {
        delay = chosen.delayMax - chosen.delayMin;
        delay = delay * g_zd_RandomTable.next();
        delay = delay + chosen.delayMin;
    }

    variationTimer_ = delay;
}

void HumanPuppetFPS::idleVariationsUpdate(f32 dt) {
    // 0x100765B0: with a variation armed (+0x82C): while the timer runs, counted down, and at 0 the
    // current action is the base (+0x830) and is played again, which the vt+0x148 turns into the
    // variation; with the timer at 0 or less and the base still the current action, played again
    // once it is no longer playing
    if (actions_.variationArmed() < 0) return;
    const bool b1 = actions_.b1();
    const bool b2 = actions_.b2();
    if (0.0f < variationTimer_) {
        variationTimer_ = variationTimer_ - dt;
        if (0.0f < variationTimer_) return;
        actions_.variationSet(actions_.action(), actions_.variationArmed());
        playAction(actions_.action(), b1, b2, actions_.flags());  // vt+0x128
    } else if (actions_.action() == actions_.variationBase()) {
        const i32 base = actions_.variationBase();
        if (actions_.notPlaying(base)) playAction(base, b1, b2, actions_.flags());
    }
}

// rabbids::HumanPuppetFPS's recoil: the weapon's recoil curves taken at SetWeapon (vt+0x188,
// 0x1007B350) and the shot's kick the IK (0x10079530) adds to CamProp1's pitch and yaw, from a gauge
// each shot fills along the weapon's curves and its factors at the handling level. The view's look
// (+0x6A0) and the actor's pitch aren't touched: the view comes back, but the weapon's aim matrix
// is the camera's, so the next shot leaves along the kicked view. docs/gameplay/firearms.md 7.5.
namespace {

// DAT_1035C010: the recoil's side LCG, 42 when the library loads (one for every first-person
// puppet, as the DLL's global)
u32 g_recoilLcg = 42;

// 0x100114C0: the x in [a, b] (the curve's whole range when both are 0) where the curve reaches y,
// by `n` refinements of a linear guess between the ends' values, each halving the interval toward it
f32 curveInverse(MathCurve* curve, f32 y, i32 n, f32 a, f32 b) {
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (a == 0.0f && b == 0.0f) {
        a = ai.MTH_FloatCurveMinXGet(curve);
        b = ai.MTH_FloatCurveMaxXGet(curve);
    }

    const f32 ya = ai.MTH_FloatCurve(curve, a);
    f32 x = a;
    const f32 yb = ai.MTH_FloatCurve(curve, b);
    f32 d = yb - ya;

    if (d != 0.0f) {
        d = (y - ya) / d;
        if (d < 0.0f) d = 0.0f;
        if (1.0f - d < 0.0f) d = 1.0f;
        x = (b - a) * d + a;
        if (0 < n) return curveInverse(curve, y, n - 1, (x + a) * 0.5f, (x + b) * 0.5f);
    }

    return x;
}

}  // namespace

void HumanPuppetFPS::recoilDefaultsRead(const reflx::View& values) {
    // The puppet's own recoil curves, which a weapon without one falls back to (+0x608 .. +0x63C)
    Tuning t(values, kClassName);
    m_IK_ShootRecoil_VerticalOffsetCurve_Default = curveGet(t.key("m_IK_ShootRecoil_VerticalOffsetCurve_Default"));
    m_IK_ShootRecoil_HorizontalOffsetCurve_Default = curveGet(t.key("m_IK_ShootRecoil_HorizontalOffsetCurve_Default"));
    m_IK_ShootRecoil_GaugeCurve_Default = curveGet(t.key("m_IK_ShootRecoil_GaugeCurve_Default"));
    m_IK_ShootRecoil_GaugeFactor_Default = curveGet(t.key("m_IK_ShootRecoil_GaugeFactor_Default"));
    m_IK_ShootRecoil_VerticalAnimCurve_Default = curveGet(t.key("m_IK_ShootRecoil_VerticalAnimCurve_Default"));
    m_IK_ShootRecoil_VerticalAnimGaugeFactor_Default =
        curveGet(t.key("m_IK_ShootRecoil_VerticalAnimGaugeFactor_Default"));
    m_IK_ShootRecoil_VerticalRestoreSpeedCurve_Default =
        curveGet(t.key("m_IK_ShootRecoil_VerticalRestoreSpeedCurve_Default"));
}

void HumanPuppetFPS::weaponSet(Weapon_Entity* w) {
    // vt+0x188 (0x1007B350): 0x10072C20 (HumanPuppet::weaponSet: Puppet::SetWeapon, 0x10275AF0,
    // and its other puppet's vt+0x188), then with a weapon (+0x27C) its recoil curves (+0x3AC .. +0x3CC) into
    // +0x778 .. +0x7A8, each null one the puppet's default; the gauge factor always the puppet's
    // (+0x620)
    HumanPuppet::weaponSet(w);  // 0x10072C20
    if (!weapon_) return;
    recoilVerticalOffset_ = weapon_->recoilVerticalOffset();
    recoilGauge_ = weapon_->recoilGauge();
    recoilVerticalAnim_ = weapon_->recoilVerticalAnim();
    recoilVerticalAnimGaugeFactor_ = weapon_->recoilVerticalAnimGaugeFactor();
    recoilVerticalRestoreSpeed_ = weapon_->recoilVerticalRestoreSpeed();
    if (!recoilVerticalOffset_) recoilVerticalOffset_ = m_IK_ShootRecoil_VerticalOffsetCurve_Default;
    if (!recoilGauge_) recoilGauge_ = m_IK_ShootRecoil_GaugeCurve_Default;
    if (!recoilVerticalAnim_) recoilVerticalAnim_ = m_IK_ShootRecoil_VerticalAnimCurve_Default;
    if (!recoilVerticalAnimGaugeFactor_)
        recoilVerticalAnimGaugeFactor_ = m_IK_ShootRecoil_VerticalAnimGaugeFactor_Default;
    if (!recoilVerticalRestoreSpeed_) recoilVerticalRestoreSpeed_ = m_IK_ShootRecoil_VerticalRestoreSpeedCurve_Default;
    recoilGaugeFactor_ = m_IK_ShootRecoil_GaugeFactor_Default;
}

void HumanPuppetFPS::recoil(f32 dt, f32& pitch, f32& yaw) {
    // 0x10079530's recoil, after the view's pitch (+0x6A0) is kept: the kick's pitch is added to
    // `pitch`, its yaw returned in `yaw` (0 without one)
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    yaw = 0.0f;
    bool falling = false;  // (the low byte of local_4c)
    if (weapon_) {
        // The handling level (the actor's vt+0xAC, its game player +0x328, 0x1019ABE0 with the
        // weapon's category) picks the weapon's factors (+0x35C + level × 0x10)
        const PlayableActor* pa = dynamic_cast<const PlayableActor*>(actor_);
        const Player* gp = pa ? pa->player() : nullptr;
        const u32 level = gp ? gp->weaponLevel(u32(weapon_->handlingCategory())) : 0;
        const WeaponHandlingUpgrade& h = weapon_->handlingUpgrade(level);

        if (shotFeedback_) {
            // A shot (vt+0x184's +0x75C): the kick's length (+0x76C) action 40's (0x102731E0), or
            // the primary attack's skip timer when positive (0x100539B0); the gauge's rate (+0x770)
            // the level's shoot gauge factor over it; the side (+0x74C) from the LCG and the
            // gamecode's random table, its jump from the last at most 1; after a pause of more than
            // 1.5 lengths the gauge (+0x760) re-synced from the current offset (the vertical offset
            // curve's inverse in [0, gauge], 5 refinements); the animation's gauge factor (+0x774),
            // the gauge at the shot (+0x768), the clock (+0x744) 0
            recoilEnded_ = false;
            recoilDuration_ = actionDuration(0x28);
            const f32 skip = weapon_->shootAnimTimerBeforeSkip();
            if (0.0f < skip) recoilDuration_ = skip;
            recoilRate_ = h.recoilShootGaugeFactor / recoilDuration_;
            g_recoilLcg = (g_recoilLcg * 0xF25 + 0x7385) & 0x1FFFF;
            if (((g_recoilLcg >> 8) ^ g_recoilLcg) % 3 == 0) {
                const f32 old = recoilSide_;
                recoilSide_ = g_zd_RandomTable.next() * 2.0f - 1.0f;
                const f32 jump = recoilSide_ - old;
                if (1.0f < std::fabs(jump)) recoilSide_ = (jump < 0.0f ? -1.0f : 1.0f) + old;
            } else {
                recoilSide_ = 0.0f;
            }

            if (recoilDuration_ * 1.5f < recoilTime_)
                recoilGaugeValue_ = curveInverse(recoilVerticalOffset_, recoilOffset_, 5, 0.0f, recoilGaugeValue_);
            recoilAnimFactor_ = ai.MTH_FloatCurve(recoilVerticalAnimGaugeFactor_, recoilGaugeValue_);
            recoilGaugeAtShot_ = recoilGaugeValue_;
            recoilTime_ = 0.0f;
        }

        // The gauge fills along the gauge curve during the kick's length, × the gauge factor at it
        f32 inc = 0.0f;
        const f32 t = recoilTime_;
        if (0.0f <= t && t < recoilDuration_) {
            inc = ai.MTH_FloatCurve(recoilGauge_, t / recoilDuration_) * recoilRate_ * dt;
            if (0.0f < inc) inc = ai.MTH_FloatCurve(recoilGaugeFactor_, recoilGaugeValue_) * inc;
        }

        f32 g = inc + recoilGaugeValue_;
        if (g < 0.0f) g = 0.0f;
        if (1.0f - g < 0.0f) g = 1.0f;
        recoilGaugeValue_ = g;
        recoilGaugeNow_ = g;  // +0x764
        if (0.0f <= recoilTime_) {
            // The offset (+0x750): the vertical offset curve at the gauge during the kick, then
            // brought back at the restore speed curve's (negative) rate, at least 0; × the level's
            // vertical factor into the pitch with the vertical animation's kick; the side eased in
            // (20 dt) times the level's horizontal factor and the horizontal curve at the gauge
            recoilTime_ = recoilTime_ + dt;
            if (recoilDuration_ <= recoilTime_) {
                f32 o =
                    ai.MTH_FloatCurve(recoilVerticalRestoreSpeed_, recoilTime_ - recoilDuration_) * dt + recoilOffset_;
                if (o < 0.0f) o = 0.0f;
                recoilOffset_ = o;
            } else {
                recoilOffset_ = ai.MTH_FloatCurve(recoilVerticalOffset_, g);
            }

            recoilOffsetKept_ = recoilOffset_;  // +0x758
            const f32 vert = recoilOffset_ * h.recoilVerticalOffsetFactor;
            if (1e-07f < std::fabs(recoilVertical_) && std::fabs(vert) <= 1e-07f) recoilEnded_ = true;
            falling = 0.01f < recoilVertical_ - vert;
            recoilVertical_ = vert;  // +0x7B0
            pitch = ai.MTH_FloatCurve(recoilVerticalAnim_, recoilTime_) * recoilAnimFactor_ *
                        h.recoilShootVerticalAnimFactor +
                    vert + pitch;
            f32 k = dt * 20.0f;
            if (1.0f - k < 0.0f) k = 1.0f;
            recoilSideEased_ = (recoilSide_ - recoilSideEased_) * k + recoilSideEased_;  // +0x754
            yaw = h.recoilHorizontalOffsetFactor *
                  ai.MTH_FloatCurve(m_IK_ShootRecoil_HorizontalOffsetCurve_Default, g) * recoilSideEased_;
        }

        shotFeedback_ = false;
    }

    // The gauge at the shot decays (8 dt) while the kick comes down; once it has, 0 with the gauge's
    // copy (+0x764)
    if (!recoilEnded_) {
        if (0.0f < recoilGaugeAtShot_ && falling)
            recoilGaugeAtShot_ = dt * 8.0f * -recoilGaugeAtShot_ + recoilGaugeAtShot_;
    } else {
        recoilGaugeAtShot_ = 0.0f;
        recoilGaugeNow_ = 0.0f;
    }
}

}  // namespace Rabbids
