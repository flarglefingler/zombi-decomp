// rabbids::HumanPuppetFPS's footsteps (0x10075D60) and the Puppet base's footstep and surface
// sounds (0x102745D0, 0x10274760): docs/player.md, Footsteps.

#include <cmath>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Entity/entity.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Managers/weather_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {
constexpr core::Vec3 kUp{0, 0, 1};  // DAT_1035C0E8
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
    core::Vec3 pos{};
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

void Puppet::surfaceSoundPlay(i32 item, core::Vec3& pos, i32 kitRank) {
    // Puppet 0x10274760
    i32 m;
    const f32 depth = waterDepth();  // +0x294 (+0x28C: in water)
    if (!inWater() || depth <= 0.01f) {
        // The GMatManager's ray from 0.3 m up, straight down (it starts at 0.8 m and ends 0.7 m
        // below the feet), the puppet's own bodies ignored; no surface (0 Generique, or no hit)
        // keeps the last one
        const core::Vec3 dir{kUp.x * -1.0f, kUp.y * -1.0f, kUp.z * -1.0f};
        const core::Vec3 start{pos.x + kUp.x * 0.3f, pos.y + kUp.y * 0.3f, pos.z + kUp.z * 0.3f};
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
        core::Mat4 at = core::Mat4::identity();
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

}  // namespace rabbids
