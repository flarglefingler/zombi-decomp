#include "rabbids/gpe/mover/ai_mover.h"

#include <algorithm>
#include <cmath>

#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/vector.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {

AI_Mover::AI_Mover(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    localDirection_ = tuning.v("m_Translation_Direction");
    distance_ = tuning.f("m_Translation_Distance");
    speed_ = tuning.f("m_Translation_Speed");
    returnSpeed_ = tuning.f("m_Translation_SpeedBack");
    if (returnSpeed_ <= 0.0f) returnSpeed_ = speed_;  // 0x101487F0
    waitA_ = tuning.f("m_Timer_WaitingAtPointA");
    waitB_ = tuning.f("m_Timer_WaitingAtPointB");
    const i32 cycle = tuning.i("m_TranslationRotationObjToReach_Cycle");
    cycles_ = cycle == 2 ? tuning.i("m_CountCycle") : cycle;
    automatic_ = tuning.b("m_IsAutomaticStart");
    reach_ = tuning.i("m_ReachType") < 1;
    reachObject_ = values.keyField("m_ObjectToReach_Obj").value_or(0);
    reachTime_ = tuning.f("m_ObjectToReach_Time");
    for (int point = 0; point < 2; ++point) {
        const auto sound = values.structField(point == 0 ? "m_PointA" : "m_PointB").base("rabbids::SoundAtPoint");
        soundItems_[point] = sound.i32Field("m_SoundIDPlay").value_or(-1);
    }
    const core::Vec3 rotation = tuning.v("m_Rotation_AxeAndDegre");
    rotationSpeed_ = tuning.f("m_Rotation_Speed");
    continuousRotation_ = tuning.b("m_Rotation_IsContinue");
    // 0x101491B0 chooses Z, then Y, then X.
    rotationAxis_ = rotation.z != 0.0f ? 2 : rotation.y != 0.0f ? 1 : 0;
    constexpr f32 radians = 0.017453292f;
    angle_ = (rotationAxis_ == 2 ? rotation.z : rotationAxis_ == 1 ? rotation.y : rotation.x) * radians;
    translation_ = !reach_ && core::dot(localDirection_, localDirection_) != 0.0f &&
                   distance_ > 0.0f && speed_ > 0.0f;
    for (size_t i = 0; i < values.arraySize("m_ObjectsMover"); ++i) {
        MovingObject item;
        const auto entry = values.element("m_ObjectsMover", i);
        item.key = entry.keyField("m_Object").value_or(0);
        item.destination = entry.keyField("m_ObjectToReach").value_or(0);
        items_.push_back(item);
    }
    if (items_.empty()) items_.emplace_back();  // 0x10149A10: move the owner with an empty list.
}

zd_OBJ* AI_Mover::resolve(const MovingObject& item) const {
    return item.key ? g_ai_EngineInterface->zd_LevelObjectGet(item.key) : object;
}

void AI_Mover::zd_Init() {
    // 0x10149A10: copy automatic start, clear the updated flag, prepare the endpoints.
    updated_ = false;
    sounds_.init(object);
    moving_ = automatic_;
    prepare();
}

void AI_Mover::prepare() {
    // 0x10148B90 -> 0x101487F0: capture the current object frame and resolve the
    // authored translation in that frame each time Exec_Move starts the mover.
    soundAtA_ = true;
    for (int point = 0; point < 2; ++point) {
        soundPlayed_[point] = false;
        pointSounds_[point] = {};
    }
    for (MovingObject& item : items_) {
        item.legs = cycles_ == 0 ? 0 : cycles_ * 2 - 1;
        item.rotationLegs = item.legs;
        item.angle = item.elapsed = item.wait = 0.0f;
        item.returning = item.reached = item.rotationReturning = item.reachStopped = false;
        item.atPointA = true;
        const zd_OBJ* target = resolve(item);
        if (!target) {
            moving_ = false;
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            return;
        }
        if (reach_) {
            // 0x10148470: entry waypoint, then the shared waypoint, then the moving object.
            target->zd_MatrixGetM44(&item.from);
            const u32 destination = item.destination ? item.destination : reachObject_;
            const zd_OBJ* waypoint = destination ? g_ai_EngineInterface->zd_LevelObjectGet(destination) : nullptr;
            if (!waypoint && item.destination && reachObject_)
                waypoint = g_ai_EngineInterface->zd_LevelObjectGet(reachObject_);
            (waypoint ? waypoint : target)->zd_MatrixGetM44(&item.to);
            continue;
        }
        if (!translation_) continue;
        core::Mat4 matrix;
        target->zd_MatrixGetM44(&matrix);
        item.start = target->zd_PosGet();
        const core::Vec3 worldDirection = matrix.transformPoint(localDirection_) - matrix.transformPoint({});
        item.direction = core::normalize(worldDirection);
        item.end = item.start + item.direction * distance_;
    }
}

void AI_Mover::moveSet(bool move) {
    // 0x101482A0: stop leaves the objects where they are. Start captures them again.
    moving_ = move;
    if (move) prepare();
}

bool AI_Mover::over() const {
    // 0x10148E00: the last entry's active path and no completion for infinite cycles.
    if (!updated_ || cycles_ < 0) return false;
    const MovingObject& last = items_.back();
    if (translation_) return last.legs < 0;
    if (!reach_ && angle_ != 0.0f) return last.rotationLegs < 0;
    return last.legs < 0;
}

void AI_Mover::playPointSound(bool atPointA, zd_OBJ* target) {
    // 0x10148C80: one cue per point. The sound kit belongs to the mover,
    // but its position follows the object that is moving.
    const int point = atPointA ? 0 : 1;
    if (soundPlayed_[point]) return;
    if (soundItems_[point] < 0) {
        soundPlayed_[0] = soundPlayed_[1] = false;
        return;
    }
    soundListStop(pointSounds_[1 - point]);
    soundPlayed_[1 - point] = false;
    soundPlayed_[point] = true;
    sounds_.play(pointSounds_[point], soundItems_[point], target, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
}

void AI_Mover::updateTranslation(MovingObject& item, zd_OBJ& target, f32 dt) {
    // 0x10149370: apply the distance leg, then swap endpoints.
    if (item.legs < 0 && cycles_ >= 0) return;
    const f32 speed = item.returning ? returnSpeed_ : speed_;
    core::Vec3 next = target.zd_PosGet() + item.direction * (speed * dt);
    const core::Vec3 travelled = next - item.start;
    if (core::dot(travelled, travelled) > distance_ * distance_) {
        next = item.end;
        std::swap(item.start, item.end);
        item.direction = item.direction * -1.0f;
        item.returning = !item.returning;
        item.reached = true;
        if (item.legs >= 0) --item.legs;
    }
    target.zd_PosSet(&next);
}

void AI_Mover::updateRotation(MovingObject& item, zd_OBJ& target, f32 dt) {
    // 0x101491B0 -> 0x10149800 / 0x101496E0 / 0x101495C0.
    if (angle_ == 0.0f || (cycles_ >= 0 && item.rotationLegs < 0)) return;
    constexpr f32 radians = 0.017453292f;
    const f32 translationSpeed = item.returning ? returnSpeed_ : speed_;
    const f32 speed = translation_ ? std::abs(angle_) * translationSpeed / distance_ : rotationSpeed_ * radians;
    const f32 step = std::copysign(1.0f, angle_) * speed * dt;
    const f32 turn = !continuousRotation_ && item.rotationReturning ? -step : step;
    item.angle += step;  // The return leg counts toward the same authored angle.
    const core::Vec3 sight = target.zd_SightGet();
    const core::Vec3 up = target.zd_BankingGet();
    if (rotationAxis_ == 2) {
        const core::Vec3 axis = rotateCW(sight, turn, up);
        target.zd_SightBankingSet(&axis, &up);
    } else {
        const core::Vec3 right = target.zd_XAxisGet();
        if (rotationAxis_ == 1) {
            const core::Vec3 axis = rotateCW(right, turn, sight);
            target.zd_XAxisBankingSet(&axis, &up);
        } else {
            const core::Vec3 axis = rotateCW(up, turn, right);
            target.zd_BankingSightSet(&axis, &sight);
        }
    }
    if ((angle_ > 0.0f && item.angle > angle_) || (angle_ < 0.0f && item.angle < angle_)) {
        item.reached = true;
        --item.rotationLegs;
        item.angle = 0.0f;
        item.rotationReturning = !item.rotationReturning;
    }
}

void AI_Mover::updateReach(MovingObject& item, zd_OBJ& target, f32 dt) {
    // 0x10148FE0: use the old elapsed fraction, then snap when the new time passes the end.
    if (item.reachStopped || reachTime_ <= 0.0f) return;
    const f32 fraction = std::clamp(item.elapsed / reachTime_, 0.0f, 1.0f);
    item.elapsed += dt;
    const bool end = item.elapsed > reachTime_;
    const f32 t = end ? 1.0f : fraction;
    core::Mat4 matrix = matrixSlerp(item.from, item.to, t);
    for (int axis = 12; axis < 15; ++axis)
        matrix.m[axis] = item.from.m[axis] + (item.to.m[axis] - item.from.m[axis]) * t;
    target.zd_MatrixSetM44(&matrix);
    if (end) {
        item.reached = true;
        item.reachStopped = true;
        if (cycles_ >= 0) --item.legs;
    }
}

void AI_Mover::zd_Update(f32 dt) {
    // 0x101481B0 -> 0x10148E80: point sound, endpoint delay, then motion.
    if (!moving_) return;
    updated_ = true;
    for (MovingObject& item : items_) {
        if (item.wait > 0.0f) {
            item.wait -= dt;
            continue;
        }
        zd_OBJ* target = resolve(item);
        if (!target) continue;
        playPointSound(soundAtA_, target);
        if (item.reached) {
            soundAtA_ = !soundAtA_;
            item.atPointA = !item.atPointA;
            item.wait = item.atPointA ? waitA_ : waitB_;
            item.reached = false;
        }
        if (reach_) {
            updateReach(item, *target, dt);
        } else {
            if (translation_) updateTranslation(item, *target, dt);
            updateRotation(item, *target, dt);
        }
    }
}

namespace {
i32 move(ai::Model* model, const reflx::zd_MethodParams* p) {
    auto* mover = dynamic_cast<AI_Mover*>(model);
    if (!mover) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        mover->moveSet(stockWord(stock, 0) != 0);
    } else if (const reflx::View* values = methodParams(p)) {
        mover->moveSet(values->boolField("m_Move").value_or(false));
    }
    return 0;
}

i32 isOver(ai::Model* model, const reflx::zd_MethodParams*) {
    const auto* mover = dynamic_cast<const AI_Mover*>(model);
    return mover && mover->over();
}

i32 isMoving(ai::Model* model, const reflx::zd_MethodParams*) {
    const auto* mover = dynamic_cast<const AI_Mover*>(model);
    return mover && mover->isMoving();
}

reflx::zd_Method methods[] = {
    {"Exec_Move", 0, 0, &move},  // 0x10147D70 -> 0x101482A0
    {"Test_IsOver", 0, 0, &isOver},  // 0x10147E00 -> 0x10148E00
    {"Test_IsMoving", 0, 0, &isMoving},  // 0x10147DD0 -> 0x10148D70
};
}  // namespace

void AI_Mover::methodsRegister() { rabbids::methodsRegister(kClassName, methods); }

}  // namespace rabbids
