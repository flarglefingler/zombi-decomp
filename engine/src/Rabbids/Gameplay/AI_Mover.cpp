#include "Rabbids/Gameplay/AI_Mover.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Logging/Trace.h"

// rabbids::AI_Mover (class 0xDE59D95A, registration 0x1014A270): the GPE mover that slides, turns or reaches the
// objects of its list (the lifts, the sliding doors, the moving platforms). The constructor reads its reflected
// fields, init and update (0x10149A10, 0x101481B0 -> 0x10148E80) run the legs, each leg's end toggles the point
// (A or B), waits there and plays that point's sound, and the five script methods at the end of the file
// (Test_IsOver, Test_IsMoving, Test_IsAtHalfCycle, Exec_HideObjectMover, Exec_Move) are the triggers' hooks.
// Was: ai_mover.h / ai_mover.cpp (moved only).
// Specified by docs/gpe/mover.md; the data's seven combinations are in docs/formats/census.md.

namespace Rabbids {

namespace {

constexpr f32 kRadians = 0.017453292f;  // 0x101491B0, 0x10148560

// The translation row of a 4x4 matrix kept as 16 floats (Gear::Mat4::m): X at 12, Y at 13, Z at 14
constexpr int kMatrixTranslationX = 12;
constexpr int kMatrixTranslationY = 13;
constexpr int kMatrixTranslationZ = 14;
constexpr int kMatrixTranslationEnd = 15;

// The play flags of the point sounds (0x10148C80: the flags word of the sound kit's play, all bits)
constexpr u32 kSoundFlagsAll = 0xFFFFFFFFu;

// 1 / sqrtf(x²+y²+z²) as 0x101487F0 computes it (sqrtps, then 1.0 / the root)
f32 inverseLength(f32 x, f32 y, f32 z) { return 1.0f / std::sqrt(x * x + y * y + z * z); }

// m_Rotation_AxeAndDegre's degrees: 0x101491B0 tests Z, then Y, then X; the first one that isn't zero is the
// axis the mover turns about (0x10148560 takes the same one for the target)
f32 rotationDegrees(const Gear::Vec3& rotation) {
    if (rotation.z != 0.0f) return rotation.z;
    if (rotation.y != 0.0f) return rotation.y;

    return rotation.x;
}

}  // namespace

AI_Mover::AI_Mover(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    localDirection_ = tuning.readVec3("m_Translation_Direction");
    distance_ = tuning.readFloat("m_Translation_Distance");
    speed_ = tuning.readFloat("m_Translation_Speed");
    returnSpeed_ = tuning.readFloat("m_Translation_SpeedBack");
    waitA_ = tuning.readFloat("m_Timer_WaitingAtPointA");
    waitB_ = tuning.readFloat("m_Timer_WaitingAtPointB");
    cycleType_ = tuning.readInt("m_TranslationRotationObjToReach_Cycle");
    cycleCount_ = tuning.readInt("m_CountCycle");
    automatic_ = tuning.readBool("m_IsAutomaticStart");
    reach_ = tuning.readInt("m_ReachType") < 1;  // 0x10148E80: +0x1A8 < 1 runs the reach
    m_ObjectToReach_Obj = values.keyField("m_ObjectToReach_Obj").value_or(0);
    reachTime_ = tuning.readFloat("m_ObjectToReach_Time");
    for (int point = 0; point < 2; ++point) {
        const auto sound = values.structField(point == 0 ? "m_PointA" : "m_PointB").base("rabbids::SoundAtPoint");
        m_SoundIDPlay[point] = sound.i32Field("m_SoundIDPlay").value_or(-1);
    }

    rotation_ = tuning.readVec3("m_Rotation_AxeAndDegre");
    rotationSpeed_ = tuning.readFloat("m_Rotation_Speed");
    continuousRotation_ = tuning.readBool("m_Rotation_IsContinue");
    for (size_t i = 0; i < values.arraySize("m_ObjectsMover"); ++i) {
        MovingObject item;
        const auto entry = values.element("m_ObjectsMover", i);
        item.key = entry.keyField("m_Object").value_or(0);
        item.destination = entry.keyField("m_ObjectToReach").value_or(0);

        // The only state of an object that the prepare (0x10148B90) doesn't reset: the point it is at
        item.atPointA = entry.boolField("m_IsPointA").value_or(true);
        items_.push_back(item);
    }

    if (items_.empty()) items_.emplace_back();  // 0x10149A10: move the owner with an empty list.
}

OBJ* AI_Mover::resolve(const MovingObject& item) const {
    return item.key ? g_ai_EngineInterface->levelObjectGet(item.key) : object;
}

void AI_Mover::trace(const char* event, const MovingObject* item) const {
    // Tools: ZD_MOVER_TRACE=<text> prints, to stderr, the events of the movers whose object's key (8 hex digits)
    // contains <text> ("1" or "all": every mover): "mover KEY t=<clock> event [object N: ...]"
    const char* filter = Gear::traceText(Gear::Channel::Mover);
    if (!filter) return;

    char key[16];
    std::snprintf(key, sizeof(key), "%08X", object->saveKeyGet());
    if (std::strcmp(filter, "1") != 0 && std::strcmp(filter, "all") != 0 && !std::strstr(key, filter)) return;

    Gear::trace(Gear::Channel::Mover, "mover %s t=%.4f %s", key, f64(g_AIFunctionTable->TIME_Get()), event);
    if (item) {
        const size_t index = size_t(item - items_.data());
        Gear::trace(Gear::Channel::Mover, " object %zu legs %d reachLegs %d rotationLegs %d wait %.4f atA %d", index,
                    item->legs, item->reachLegs, item->rotationLegs, item->wait, int(item->atPointA));
    }

    Gear::trace(Gear::Channel::Mover, "\n");
}

void AI_Mover::init() {
    // 0x10149A10: copy automatic start, clear the updated flag, prepare the endpoints.
    sounds_.init(object);
    moving_ = automatic_;
    updated_ = false;
    trace(moving_ ? "init started" : "init stopped");
    prepare();
}

void AI_Mover::prepare() {
    // 0x10148B90: the point sounds' flags and lists cleared, the sound back at point A, the cycles to make
    // (m_CountCycle when the type is 2), then every object prepared, the first without an object ending it
    // with the mover's own object switched off (OBJ_ControlApplySet)
    soundPlayed_[0] = false;
    soundPlayed_[1] = false;
    pointSounds_[0] = {};
    pointSounds_[1] = {};
    soundAtA_ = true;
    cycles_ = cycleType_ == 2 ? cycleCount_ : cycleType_;
    for (MovingObject& item : items_) {
        item.wait = 0.0f;
        OBJ* target = resolve(item);
        if (reach_) {
            prepareReach(item, target);
            continue;
        }

        if (!target) {
            trace("prepare: an object is missing, the mover's object switched off", &item);
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            return;
        }

        prepareTranslation(item, *target);
        prepareRotation(item);
    }
}

void AI_Mover::prepareReach(MovingObject& item, OBJ* target) {
    // 0x10148470: the flags of the other motions cleared, the leg counter (0 for no cycle, else two legs a
    // cycle less one), the object's matrix and the waypoint's: the entry's own object first, then the mover's
    // m_ObjectToReach_Obj, else the object itself
    item.reached = false;
    hasRotation_ = false;
    hasTranslation_ = false;
    item.reachStopped = false;
    item.reachElapsed = 0.0f;
    item.reachLegs = cycles_ == 0 ? 0 : cycles_ * 2 - 1;
    if (!target) {
        trace("prepare: an object is missing, the mover's object switched off", &item);
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        return;
    }

    target->matrixGetM44(&item.from);
    OBJ* waypoint = item.destination ? g_ai_EngineInterface->levelObjectGet(item.destination) : nullptr;
    if (!waypoint && m_ObjectToReach_Obj) {
        waypoint = g_ai_EngineInterface->levelObjectGet(m_ObjectToReach_Obj);
    }

    (waypoint ? waypoint : target)->matrixGetM44(&item.to);
}

void AI_Mover::prepareTranslation(MovingObject& item, OBJ& target) {
    // 0x101487F0: the leg counter, the object's matrix twice (the leg's start and its end), the speed back
    // (the speed when it isn't set), and for a translation (a direction, a distance and a speed above 0)
    // the leg: the direction as a length of the distance, turned into the object's frame, kept as a unit
    // direction, the end that far from the start, and the length squared
    item.reached = false;
    hasTranslation_ = false;
    item.legs = cycles_ == 0 ? 0 : cycles_ * 2 - 1;

    Gear::Mat4 matrix;
    target.matrixGetM44(&matrix);
    item.start = {matrix.m[kMatrixTranslationX], matrix.m[kMatrixTranslationY], matrix.m[kMatrixTranslationZ]};
    item.end = item.start;
    item.returning = false;
    if (returnSpeed_ <= 0.0f) returnSpeed_ = speed_;

    const bool moves = Gear::dot(localDirection_, localDirection_) != 0.0f;
    if (!moves || !(speed_ > 0.0f) || !(distance_ > 0.0f)) return;

    const f32 inverseDirectionLength = inverseLength(localDirection_.x, localDirection_.y, localDirection_.z);
    const f32 x = inverseDirectionLength * localDirection_.x * distance_;
    const f32 y = inverseDirectionLength * localDirection_.y * distance_;
    const f32 z = inverseDirectionLength * localDirection_.z * distance_;

    // the object's X, sight and banking rows (m[0..2], m[4..6], m[8..10]) weighed by the components, then
    // brought to the length of the distance again
    const f32 weightedX = matrix.m[4] * y + matrix.m[0] * x + matrix.m[8] * z;
    const f32 weightedY = matrix.m[5] * y + matrix.m[1] * x + matrix.m[9] * z;
    const f32 weightedZ = matrix.m[6] * y + matrix.m[2] * x + matrix.m[10] * z;
    const f32 inverseWeightedLength = inverseLength(weightedX, weightedY, weightedZ);
    const f32 offsetX = distance_ * inverseWeightedLength * weightedX;
    const f32 offsetY = distance_ * inverseWeightedLength * weightedY;
    const f32 offsetZ = distance_ * inverseWeightedLength * weightedZ;

    item.end = {offsetX + item.start.x, item.start.y + offsetY, item.start.z + offsetZ};
    distanceSquared_ = distance_ * distance_;

    const f32 inverseOffsetLength = inverseLength(offsetX, offsetY, offsetZ);
    item.direction = {inverseOffsetLength * offsetX, inverseOffsetLength * offsetY, inverseOffsetLength * offsetZ};
    hasTranslation_ = true;
}

void AI_Mover::prepareRotation(MovingObject& item) {
    // 0x10148560: the rotation flag (m_Rotation_AxeAndDegre isn't zero), the leg counter, the first half,
    // the targets in radians (Z, Y and X: m_AngleZ_Max...) and their running angles back to 0
    item.reached = false;
    hasRotation_ = rotation_.x != 0.0f || rotation_.y != 0.0f || rotation_.z != 0.0f;
    item.rotationLegs = cycles_ == 0 ? 0 : cycles_ * 2 - 1;
    item.rotationReturning = false;

    // 0x101491B0 tests Z, then Y, then X; the first one that isn't zero is the axis the mover turns about
    // (a nested ternary kept: rotationDegrees' if chain, inlined here, compiles to other branches)
    const f32 degrees = rotation_.z != 0.0f ? rotation_.z : rotation_.y != 0.0f ? rotation_.y : rotation_.x;
    item.angleMax = degrees * kRadians;
    item.angle = 0.0f;
}

void AI_Mover::moveSet(bool move) {
    // 0x101482A0: stop leaves the objects where they are. Start captures them again.
    moving_ = move;
    if (!move) {
        trace("Exec_Move stop");
    } else if (object->controlAppliedGet()) {
        trace("Exec_Move start");
    } else {
        trace("Exec_Move start (the object isn't applied)");
    }

    if (move) prepare();
}

i32 AI_Mover::lastLegs() const {
    // 0x10148E00 / 0x10148D70: a mover with a rotation and no translation counts the last object's rotation
    // legs; a translation counts its legs; neither, the reach's (the flags 0x245 / 0x246 are 0 in a reach)
    const MovingObject& last = items_.back();
    if (hasTranslation_) return last.legs;

    return hasRotation_ ? last.rotationLegs : last.reachLegs;
}

bool AI_Mover::over() const {
    // 0x10148E00: a move has been made, cycles to count, and the last object's counter below 0
    if (!updated_ || cycles_ < 0) return false;

    return lastLegs() < 0;
}

bool AI_Mover::isMoving() const {
    // 0x10148D70: a move has been made and (endless, or the counter isn't below 0)
    if (!updated_) return false;

    return cycles_ < 0 || lastLegs() >= 0;
}

void AI_Mover::hideObjectMover(bool hide) {
    // 0x10148200: every object's OBJ_ControlRenderSet(object, parameter, 0)
    for (const MovingObject& item : items_) {
        if (OBJ* target = resolve(item)) {
            g_AIFunctionTable->OBJ_ControlRenderSet(target, hide ? 1 : 0);
        }
    }
}

void AI_Mover::playPointSound(bool atPointA, OBJ* target) {
    // 0x10148C80: one cue per point. The sound kit belongs to the mover,
    // but its position follows the object that is moving.
    const int point = atPointA ? 0 : 1;
    if (soundPlayed_[point]) return;

    if (m_SoundIDPlay[point] < 0) {
        soundPlayed_[0] = false;
        soundPlayed_[1] = false;
        return;
    }

    soundListStop(pointSounds_[1 - point]);
    soundPlayed_[1 - point] = false;
    soundPlayed_[point] = true;
    sounds_.play(pointSounds_[point], m_SoundIDPlay[point], target, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
}

void AI_Mover::updateTranslation(MovingObject& item, OBJ& target, f32 dt) {
    // 0x10149370: a leg to make (or endless cycles), a distance and a direction: the object advances along
    // the direction at the speed (the return speed on the leg back); past the leg's length it is put at the
    // end, the ends swap, the direction turns round, the leg counter falls and the end of the leg is flagged
    if (!((item.legs >= 0 || cycles_ < 0) && distance_ > 0.0f && Gear::dot(localDirection_, localDirection_) != 0.0f))
        return;

    const f32 speed = item.returning ? returnSpeed_ : speed_;
    const Gear::Vec3 position = target.posGet();
    Gear::Vec3 next{item.direction.x * speed * dt + position.x, position.y + speed * item.direction.y * dt,
                    position.z + speed * item.direction.z * dt};
    const f32 length = (next.y - item.start.y) * (next.y - item.start.y) +
                       (next.x - item.start.x) * (next.x - item.start.x) +
                       (next.z - item.start.z) * (next.z - item.start.z);

    if (distanceSquared_ <= length && length != distanceSquared_) {
        item.reached = true;
        item.returning = !item.returning;
        next = item.end;
        std::swap(item.start, item.end);
        item.direction = {item.direction.x * -1.0f, item.direction.y * -1.0f, item.direction.z * -1.0f};
        if (item.legs >= 0) --item.legs;
        trace("translation leg end", &item);
    }

    target.posSet(&next);
}

void AI_Mover::updateRotation(MovingObject& item, OBJ& target, f32 dt) {
    // 0x101491B0 -> 0x10149800 / 0x101496E0 / 0x101495C0 (the axis: Z, else Y, else X).
    // The angular speed: a translation (a distance and a direction) sets it so that the rotation takes
    // the translation's time, |angle| / (distance / speed); else m_Rotation_Speed (degrees a second)
    f32 speed;
    if (!(distance_ > 0.0f) || Gear::dot(localDirection_, localDirection_) == 0.0f) {
        speed = rotationSpeed_;
    } else {
        const f32 time = distance_ / (item.returning ? returnSpeed_ : speed_);
        const f32 degrees = rotationDegrees(rotation_);
        speed = std::abs(degrees) / time;
    }

    f32 step = 1.0f;
    if (item.rotationReturning && !continuousRotation_) step = -1.0f;
    step = step * speed * kRadians * dt;
    if (!(item.rotationLegs >= 0 || cycles_ < 0) || !hasRotation_) return;

    if (item.angleMax < 0.0f) step = step * -1.0f;

    // 0x10149800: the running angle grows by the step, or falls by it on the way back
    if (!continuousRotation_ && item.rotationReturning) {
        item.angle = item.angle - step;
    } else {
        item.angle = step + item.angle;
    }

    const Gear::Vec3 sight = target.sightGet();
    const Gear::Vec3 up = target.bankingGet();
    if (rotation_.z != 0.0f) {
        const Gear::Vec3 axis = rotateCW(sight, step, up);
        target.sightBankingSet(&axis, &up);
    } else {
        const Gear::Vec3 right = target.xAxisGet();
        if (rotation_.y != 0.0f) {
            const Gear::Vec3 axis = rotateCW(right, step, sight);
            target.xAxisBankingSet(&axis, &up);
        } else {
            const Gear::Vec3 axis = rotateCW(up, step, right);
            target.bankingSightSet(&axis, &sight);
        }
    }

    const f32 angleTarget = item.angleMax;
    if ((0.0f < angleTarget && angleTarget < item.angle) ||
        (angleTarget < 0.0f && item.angle <= angleTarget && item.angle != angleTarget)) {
        item.reached = true;
        --item.rotationLegs;
        item.angle = 0.0f;
        item.rotationReturning = !item.rotationReturning;
        trace("rotation leg end", &item);
    }
}

void AI_Mover::updateReach(MovingObject& item, OBJ& target, f32 dt) {
    // 0x10148FE0: the leg's fraction is the elapsed time over the leg's time before this frame's step; with no
    // leg left (cycles to count) the object is flagged at its end and stopped; else the clock advances and
    // the object is put at the fraction (the rotation by slerp, the position by lerp), or at the end past the
    // leg's time, where the leg ends (0x101482F0)
    if (item.reachStopped) return;

    const f32 fraction = item.reachElapsed / reachTime_;
    if (item.reachLegs < 0 && cycles_ >= 0) {
        item.reached = true;
        item.reachStopped = true;
        trace("reach stopped", &item);
        return;
    }

    item.reachElapsed = item.reachElapsed + dt;
    Gear::Mat4 matrix;
    if (item.reachElapsed <= reachTime_) {
        const f32 t = fraction < 0.0f ? 0.0f : (1.0f - fraction < 0.0f ? 1.0f : fraction);
        matrix = matrixSlerp(item.from, item.to, fraction);
        for (int axis = kMatrixTranslationX; axis < kMatrixTranslationEnd; ++axis) {
            matrix.m[axis] = (item.to.m[axis] - item.from.m[axis]) * t + item.from.m[axis];
        }

        target.matrixSetM44(&matrix);

        return;
    }

    matrix = matrixSlerp(item.from, item.to, 1.0f);
    for (int axis = kMatrixTranslationX; axis < kMatrixTranslationEnd; ++axis) {
        matrix.m[axis] = (item.to.m[axis] - item.from.m[axis]) + item.from.m[axis];
    }

    // 0x101482F0: the leg ends. The flag, the counter (a cycle count only), the clock back to 0, and the leg's
    // ends swap, so that the next leg goes back
    item.reached = true;
    if (cycles_ >= 0) --item.reachLegs;
    item.reachElapsed = 0.0f;
    std::swap(item.from, item.to);
    trace("reach leg end", &item);
    target.matrixSetM44(&matrix);
}

void AI_Mover::update(f32 dt) {
    // 0x101481B0 -> 0x10148E80: point sound, endpoint delay, then motion.
    if (!moving_) return;

    if (!updated_) {
        updated_ = true;
        trace("first update");
    }

    for (MovingObject& item : items_) {
        // 0x10148E80: an object waiting at a point does nothing else
        if (item.wait > 0.0f) {
            item.wait -= dt;
            continue;
        }

        OBJ* target = resolve(item);
        if (!target) continue;

        playPointSound(soundAtA_, target);
        if (item.reached) {
            soundAtA_ = !soundAtA_;
            item.atPointA = !item.atPointA;
            item.wait = item.atPointA ? waitA_ : waitB_;
            item.reached = false;
            trace("point", &item);
        }

        if (reach_) {
            updateReach(item, *target, dt);
        } else {
            updateTranslation(item, *target, dt);
            updateRotation(item, *target, dt);
        }
    }
}

namespace {
// The one-byte bool a mover method takes: the stock's first word (an SCR call, 0x6688B0) or the trigger's
// parameter struct (rabbids::MoveParam {m_Move}, rabbids::MoverHideParam {m_Hide}); false without either
// (the DLL's "no parameters" path returns 0 without calling)
bool boolParameter(const reflx::MethodParams* params, const char* field, bool& value) {
    if (const auto stock = methodStock(params); !stock.empty()) {
        value = stockWord(stock, 0) != 0;
        return true;
    }

    if (const reflx::View* values = methodParams(params)) {
        value = values->boolField(field).value_or(false);
        return true;
    }

    return false;
}

i32 move(ai::Model* model, const reflx::MethodParams* params) {
    auto* mover = dynamic_cast<AI_Mover*>(model);
    bool value = false;
    if (mover && boolParameter(params, "m_Move", value)) mover->moveSet(value);
    return 0;
}

i32 hideObjectMover(ai::Model* model, const reflx::MethodParams* params) {
    auto* mover = dynamic_cast<AI_Mover*>(model);
    bool value = false;
    if (mover && boolParameter(params, "m_Hide", value)) mover->hideObjectMover(value);
    return 0;
}

i32 isOver(ai::Model* model, const reflx::MethodParams*) {
    const auto* mover = dynamic_cast<const AI_Mover*>(model);
    return mover && mover->over();
}

i32 isMoving(ai::Model* model, const reflx::MethodParams*) {
    const auto* mover = dynamic_cast<const AI_Mover*>(model);
    return mover && mover->isMoving();
}

i32 isAtHalfCycle(ai::Model* model, const reflx::MethodParams*) {
    const auto* mover = dynamic_cast<const AI_Mover*>(model);
    return mover && mover->atHalfCycle();
}

reflx::Method methods[] = {
    {"Test_IsOver", 0, 0, &isOver},                    // 0x10147E00 -> 0x10148E00
    {"Test_IsMoving", 0, 0, &isMoving},                // 0x10147DD0 -> 0x10148D70
    {"Test_IsAtHalfCycle", 0, 0, &isAtHalfCycle},      // 0x10147DA0 -> 0x10148D50
    {"Exec_HideObjectMover", 0, 0, &hideObjectMover},  // 0x10147D40 -> 0x10148200
    {"Exec_Move", 0, 0, &move},                        // 0x10147D70 -> 0x101482A0
};
}  // namespace

void AI_Mover::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

}  // namespace Rabbids
