// rabbids::HumanPuppetFPS's footsteps (0x10075D60) and the Puppet base's footstep and surface
// sounds (0x102745D0, 0x10274760): docs/player.md, Footsteps.

#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/gmat_manager.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"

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
        if (spinDelayCurve_) {
            d = evalCurve(spinDelayCurve_, std::fabs(yawSpeed_), 0.0f);  // vt+0xD0, FUN_10011490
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
                scuffCount_ = scuffFrequency_;
            }
            footstepPlay(type);
        }
        stepTime_ = 0;
        return;
    }
    f32 d = -1.0f;
    if (!stepDelayCurve_) {
        stepTime_ = 0;
    } else {
        d = evalCurve(stepDelayCurve_, speed_, 0.0f);
        if (d <= 0.0f)
            stepTime_ = 0;
        else
            stepTime_ = dt + stepTime_;
    }
    if (0.0f <= d) {
        // The foley FolleyDelay (−0.05 s) before the step, once per step; then the step, the
        // other foot next
        if (foleyDelay_ + d <= stepTime_ && !foleyDone_) {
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

void HumanPuppetFPS::footstepPlay(i32 type) {
    // Puppet 0x102745D0, the player's branch (the actor's type, +0x54, is 0x15): the object's
    // position (not the feet's bones), and the type's PC_Gen_Sfx item
    core::Vec3 pos = object->zd_PosGet();  // vt+0x18
    i32 item;
    switch (type) {
        case 0: item = 0; break;        // Walk_L_SWITCH
        case 4:
        case 5: item = 4; break;        // Scuff_SWITCH
        case 6: item = 70; break;       // PC_Fol_Walk_L
        case 7: item = 71; break;       // PC_Fol_Walk_R
        case 8: item = 2; break;        // Run_L
        case 9: item = 3; break;        // Run_R
        case 10: item = 72; break;      // PC_Fol_Run_L
        case 11: item = 73; break;      // PC_Fol_Run_R
        default: item = 1; break;       // Walk_R_SWITCH (1 and the others)
    }
    surfaceSoundPlay(item, pos, 0);
}

void HumanPuppetFPS::surfaceSoundPlay(i32 item, core::Vec3& pos, i32 kitRank) {
    // Puppet 0x10274760
    i32 m;
    const f32 depth = waterDepth();  // +0x294 (+0x28C: in water)
    const bool inWater = false;      // (no water yet: +0x28C is 0)
    if (!inWater || depth <= 0.01f) {
        // The GMatManager's ray from 0.3 m up, straight down (it starts at 0.8 m and ends 0.7 m
        // below the feet), the puppet's own bodies ignored; no surface (0 Generique, or no hit)
        // keeps the last one
        const core::Vec3 dir{kUp.x * -1.0f, kUp.y * -1.0f, kUp.z * -1.0f};
        const core::Vec3 start{pos.x + kUp.x * 0.3f, pos.y + kUp.y * 0.3f, pos.z + kUp.z * 0.3f};
        zd_OBJ* hitObject = nullptr;
        const GMatManager* gmat = GMatManager::instance();
        m = gmat ? i32(gmat->groundRay(start, dir, object, &hitObject, &pos)) : 0;
        if (m < 1) m = lastMaterial_;
    } else {
        // (in water: 22, 18 or 17 by the depth for the water types 0x12 / 0x13, else 18; +0x29C)
        m = 18;
    }
    if (item != -1) {
        lastMaterial_ = m;
        playSound(item, stepSounds_, kMaterialSwitch, m, 0);  // 0x10274DE0 into +0x1A0
        // [I] The rain's wet add (item 14, PC_Fs_Male_Walk_WetAdd, into +0x18C with the rank) plays
        // while the game managers' (DAT_1038D7B4) +0x84 object's +0xDC counter is positive: there's
        // no such manager here, so it doesn't
    }
    // (the footstep's visual effect, m_Footstep_Normal_SFXTemplate / _Water_SFXTemplate with
    // m_Footstep_ProbabilityCurve: the player's are null, so none, and the random generator isn't
    // stepped)
    (void)kitRank;
}

}  // namespace rabbids
