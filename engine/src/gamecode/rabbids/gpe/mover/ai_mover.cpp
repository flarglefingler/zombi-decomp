#include "rabbids/gpe/mover/ai_mover.h"

#include <algorithm>

#include "rabbids/interfaces.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {

AI_Mover::AI_Mover(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    localDirection_ = tuning.v("m_Translation_Direction");
    distance_ = tuning.f("m_Translation_Distance");
    speed_ = tuning.f("m_Translation_Speed");
    returnSpeed_ = tuning.f("m_Translation_SpeedBack");
    waitA_ = tuning.f("m_Timer_WaitingAtPointA");
    waitB_ = tuning.f("m_Timer_WaitingAtPointB");
    const i32 cycle = tuning.i("m_TranslationRotationObjToReach_Cycle");
    cycles_ = cycle == 2 ? tuning.i("m_CountCycle") : cycle;
    automatic_ = tuning.b("m_IsAutomaticStart");
    const core::Vec3 rotation = tuning.v("m_Rotation_AxeAndDegre");
    // [I] T278: only the translation leg of reach type >= 1 is mirrored.
    translation_ = tuning.i("m_ReachType") >= 1 && core::dot(rotation, rotation) == 0.0f &&
                   core::dot(localDirection_, localDirection_) != 0.0f && distance_ > 0.0f && speed_ > 0.0f;
    for (size_t i = 0; i < values.arraySize("m_ObjectsMover"); ++i) {
        MovingObject item;
        item.key = values.element("m_ObjectsMover", i).keyField("m_Object").value_or(0);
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
    moving_ = automatic_;
    prepare();
}

void AI_Mover::prepare() {
    // 0x10148B90 -> 0x101487F0: capture the current object frame and resolve the
    // authored translation in that frame each time Exec_Move starts the mover.
    if (!translation_) return;
    for (MovingObject& item : items_) {
        item.legs = cycles_ == 0 ? 0 : cycles_ * 2 - 1;
        item.wait = 0.0f;
        item.returning = item.reached = false;
        const zd_OBJ* target = resolve(item);
        if (!target) {
            moving_ = false;
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            return;
        }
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
    // 0x10148E00: last mover entry, only after its first update, never for infinite cycles.
    return translation_ && updated_ && cycles_ >= 0 && items_.back().legs < 0;
}

void AI_Mover::zd_Update(f32 dt) {
    // 0x101481B0 -> 0x10148E80 -> 0x10149370.
    if (!moving_ || !translation_) return;
    updated_ = true;
    for (MovingObject& item : items_) {
        if (item.wait > 0.0f) {
            item.wait -= dt;
            continue;
        }
        if (item.reached) {
            item.wait = item.returning ? waitB_ : waitA_;
            item.reached = false;
        }
        if (item.legs < 0 && cycles_ >= 0) continue;
        zd_OBJ* target = resolve(item);
        if (!target) continue;

        const f32 speed = item.returning && returnSpeed_ > 0.0f ? returnSpeed_ : speed_;
        core::Vec3 next = target->zd_PosGet() + item.direction * (speed * dt);
        const core::Vec3 travelled = next - item.start;
        if (core::dot(travelled, travelled) > distance_ * distance_) {
            next = item.end;
            std::swap(item.start, item.end);
            item.direction = item.direction * -1.0f;
            item.returning = !item.returning;
            item.reached = true;
            if (item.legs >= 0) --item.legs;
        }
        target->zd_PosSet(&next);  // OBJ vt+0x1C propagates to its children.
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

reflx::zd_Method methods[] = {
    {"Exec_Move", 0, 0, &move},  // 0x10147D70 -> 0x101482A0
    {"Test_IsOver", 0, 0, &isOver},  // 0x10147E00 -> 0x10148E00
};
}  // namespace

void AI_Mover::methodsRegister() { rabbids::methodsRegister(kClassName, methods); }

}  // namespace rabbids
