// rabbids::HumanPuppetFPS's recoil: the weapon's recoil curves taken at SetWeapon (vt+0x188,
// 0x1007B350) and the shot's kick the IK (0x10079530) adds to CamProp1's pitch and yaw, from a gauge
// each shot fills along the weapon's curves and its factors at the handling level. The view's look
// (+0x6A0) and the actor's pitch aren't touched: the view comes back, but the weapon's aim matrix
// is the camera's, so the next shot leaves along the kicked view. docs/gameplay/firearms.md 7.5.
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

#include <cmath>

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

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
