#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"

#include <algorithm>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_helper.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

AimingHelpManager::AimingHelpManager(const reflx::View& values) {
    // 0x102B4770's fields (the constructor 0x102B4150 makes the list empty)
    const Tuning t(values, kClassName);
    rotationStickFactor_ = curveGet(t.key("m_RotationStickFactorCurve"));
    strafeShapeFactor_ = curveGet(t.key("m_StrafeShapeFactorCurve"));
    strafeSpeedFactor_ = curveGet(t.key("m_StrafeSpeedFactorCurve"));
    strafeDistanceFactor_ = curveGet(t.key("m_StrafeDistanceFactorCurve"));
}

AimingHelpManager::~AimingHelpManager() {
    // 0x102B41D0
    if (AIManager* m = AIManager::instance(); m && m->aimingHelp() == this) m->aimingHelpSet(nullptr);
}

void AimingHelpManager::init() {
    // vt+0x0C (0x102B4720)
    if (AIManager* m = AIManager::instance()) m->aimingHelpSet(this);
}

AimingHelpManager* AimingHelpManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->aimingHelp() : nullptr;
}

void AimingHelpManager::managerReset() {
    // 0x102B4660: the count back to 0 (the buffer's reallocation to one slot is the vector's capacity)
    helpers_.clear();
}

void AimingHelpManager::remove(const AimingHelper* helper) {
    // 0x102B46D0: the first entry of that helper, the ones after it shifted down
    const auto it = std::find(helpers_.begin(), helpers_.end(), helper);
    if (it != helpers_.end()) helpers_.erase(it);
}

f32 AimingHelpManager::aimingUpdate(core::Vec2 point, i32 view, const PlayableActor& actor) {
    // 0x102B4280
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    f32 bestScore = 0.0f;

    // The view's world matrix from its horizon, sight, banking and position (MTH_M44HorizonSet,
    // SightSet, BankingSet, TranslationSet on the identity at 0x1035C090): its rows X, Y, Z and T
    core::Vec3 horizon, sight, banking, position;
    ai.CAM_ViewHorizonGet(view, &horizon);
    ai.CAM_ViewSightGet(view, &sight);
    ai.CAM_ViewBankingGet(view, &banking);
    ai.CAM_ViewPosGet(view, &position);
    core::Mat4 frame = core::Mat4::identity();
    const core::Vec3* rows[4] = {&horizon, &sight, &banking, &position};
    for (int r = 0; r < 4; r++) {
        frame.m[r * 4 + 0] = rows[r]->x;
        frame.m[r * 4 + 1] = rows[r]->y;
        frame.m[r * 4 + 2] = rows[r]->z;
    }

    const bool aiming = actor.aiming();  // vt+0x1CC
    best_ = nullptr;
    snap_ = nullptr;
    f32 bestDistance = 3.4028235e+38f;
    f32 snapScore = 0.0f;

    // The list can't change while it's walked (a helper registers at its init, leaves at its destruction)
    for (AimingHelper* helper : helpers_) {
        if (!helper->record(point, frame, view, aiming)) continue;

        // A record with a score above 0 and a distance under the best's takes its place
        if (helper->distance() < bestDistance && 0.0f < helper->score()) {
            best_ = helper;
            bestDistance = helper->distance();
            bestScore = ai.MTH_FloatMax(helper->score(), bestScore);
        }

        if (snapScore < helper->snapScore()) {
            snap_ = helper;
            snapScore = helper->snapScore();
        }
    }

    AimingHelper* const firstBest = best_;
    AimingHelper* const firstSnap = snap_;

    // The best must pass the line of sight (else score 0, no best), then the snap target, unless it's the best
    if (firstBest && !firstBest->lineOfSight(view, actor)) {
        bestScore = 0.0f;
        best_ = nullptr;
    }

    if (firstBest != firstSnap) {
        if (snap_ && !snap_->lineOfSight(view, actor)) snap_ = nullptr;
        return bestScore;
    }

    snap_ = best_;
    return bestScore;
}

f32 AimingHelpManager::rotationStickFactor(f32 lengthSquared) const {
    // 0x102B4590
    return g_AIFunctionTable->MTH_FloatCurve(rotationStickFactor_, lengthSquared);
}

f32 AimingHelpManager::strafeFactor(f32 shape, f32 speed, f32 distance) const {
    // 0x102B45C0: the shape's curve, the speed's and the distance's, multiplied the last first
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 a = ai.MTH_FloatCurve(strafeShapeFactor_, shape);
    const f32 b = ai.MTH_FloatCurve(strafeSpeedFactor_, speed);
    const f32 c = ai.MTH_FloatCurve(strafeDistanceFactor_, distance);

    return c * b * a;
}

}  // namespace rabbids
